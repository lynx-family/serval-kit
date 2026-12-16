// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "platform/iOS/SrSVGView.h"

#import <Foundation/Foundation.h>
#import <QuartzCore/QuartzCore.h>
#include <cmath>
#include <memory>
#include <optional>
#include <sstream>
#include <vector>

#include "element/SrSVGTypes.h"
#include "platform/iOS/SrIOSCanvas.h"
#include "platform/iOS/SrSVGPreparedImage.h"
#include "renderer/SrSVGAnimatedRenderer.h"

using serval::svg::ios::SrIOSCanvas;
using serval::svg::parser::SrSVGDiagnostic;
using serval::svg::renderer::SrSVGAnimatedRenderer;

@implementation SrSVGRenderResult {
  BOOL _error;
  NSString* _errorMessage;
}

@synthesize error = _error;
@synthesize errorMessage = _errorMessage;

- (instancetype)initWithError:(BOOL)error errorMessage:(NSString*)errorMessage {
  self = [super init];
  if (self) {
    _error = error;
    _errorMessage = [errorMessage copy];
  }
  return self;
}

@end

static SrSVGRenderResult* SrSVGMakeRenderResult(
    const std::vector<SrSVGDiagnostic>& diagnostics) {
  NSString* errorMessage =
      diagnostics.empty()
          ? nil
          : [NSString stringWithUTF8String:diagnostics.front().message.c_str()];
  return [[SrSVGRenderResult alloc] initWithError:!diagnostics.empty()
                                     errorMessage:errorMessage];
}

static bool SrSVGSetRendererContent(SrSVGAnimatedRenderer& renderer,
                                    NSString* svgDoc,
                                    std::vector<SrSVGDiagnostic>* diagnostics) {
  if (svgDoc.length == 0) {
    renderer.SetDOM(nullptr);
    return false;
  }
  std::string svgCppString([svgDoc UTF8String]);
  return renderer.SetContent(svgCppString.c_str(), svgCppString.length(),
                             diagnostics);
}

static bool SrSVGSetRendererData(SrSVGAnimatedRenderer& renderer,
                                 NSData* svgDoc,
                                 std::vector<SrSVGDiagnostic>* diagnostics) {
  NSString* svgString = [[NSString alloc] initWithData:svgDoc
                                              encoding:NSUTF8StringEncoding];
  return SrSVGSetRendererContent(renderer, svgString, diagnostics);
}

// Access the dictionary directly to avoid calling host overrides under the
// animation lock. A background bitmap render can share the same cache.
static UIImage* SrSVGCachedImage(NSMutableDictionary* images, NSString* href) {
  @synchronized(images) {
    return images[href];
  }
}

static void SrSVGCacheImage(NSMutableDictionary* images, NSString* href,
                            UIImage* image) {
  @synchronized(images) {
    images[href] = image;
  }
}

@interface SrSVGImageCache ()
@property(nonatomic, strong, readonly)
    NSMutableDictionary<NSString*, UIImage*>* images;
@end

@implementation SrSVGImageCache
- (instancetype)init {
  self = [super init];
  if (self) {
    _images = [NSMutableDictionary dictionary];
  }
  return self;
}

- (UIImage*)imageForHref:(NSString*)href {
  return SrSVGCachedImage(_images, href);
}

- (void)setImage:(UIImage*)image forHref:(NSString*)href {
  SrSVGCacheImage(_images, href, image);
}
@end

@interface SrSVGImageResources : NSObject
@property(nonatomic, weak) SrSVGView* view;
@property(nonatomic, copy) SrSvgImageCallback provider;
- (instancetype)initWithCache:(SrSVGImageCache*)cache;
- (UIImage*)imageForHref:(NSString*)href;
- (void)retryMissing;
@end

@implementation SrSVGImageResources {
  NSMutableDictionary<NSString*, UIImage*>* _cache;
  NSMutableOrderedSet<NSString*>* _missing;
  NSMutableOrderedSet<NSString*>* _pending;
  BOOL _posted;
}

- (instancetype)initWithCache:(SrSVGImageCache*)cache {
  self = [super init];
  if (self) {
    _cache = cache.images ?: [NSMutableDictionary dictionary];
    _missing = [NSMutableOrderedSet orderedSet];
    _pending = [NSMutableOrderedSet orderedSet];
  }
  return self;
}

// Only the SDK-owned dictionary is queried while the renderer holds its lock.
- (UIImage*)imageForHref:(NSString*)href {
  if (!href.length) {
    return nil;
  }
  UIImage* image = SrSVGCachedImage(_cache, href);
  if (!image && ![_missing containsObject:href]) {
    [_missing addObject:href];
    [_pending addObject:href];
    [self schedule];
  }
  return image;
}

- (void)retryMissing {
  [_pending unionOrderedSet:_missing];
  [self schedule];
}

- (void)schedule {
  if (_posted || !_pending.count) {
    return;
  }
  _posted = YES;
  __weak SrSVGImageResources* weakSelf = self;
  dispatch_async(dispatch_get_main_queue(),
                 ^{ [weakSelf resolveMissingImages]; });
}

- (void)resolveMissingImages {
  _posted = NO;
  SrSvgImageCallback provider = self.provider;
  NSArray* batch = [_pending.array copy];
  [_pending removeAllObjects];
  BOOL changed = NO;
  for (NSString* href in batch) {
    if (!SrSVGCachedImage(_cache, href)) {
      if (!provider) {
        continue;
      }
      UIImage* image = provider(href);
      // A callback may have replaced the document or provider.
      if (!_view) {
        return;
      }
      if (image) {
        SrSVGCacheImage(_cache, href, image);
      }
      if (!SrSVGCachedImage(_cache, href)) {
        continue;
      }
    }
    [_missing removeObject:href];
    [_pending removeObject:href];
    changed = YES;
  }
  if (changed) {
    [_view setNeedsDisplay];
  }
}

@end

// Each update has its own cache, pending loads and lifetime. Late completions
// cannot update a replacement document, even when it references the same URL.
@interface SrSVGPlayback : NSObject
@property(nonatomic, copy) NSData* data;
@property(nonatomic) CGSize size;
@property(nonatomic, copy) SrSVGImageLoader loader;
@property(nonatomic, strong) dispatch_queue_t renderQueue;
@property(nonatomic, strong) SrSVGImageCache* cache;
@property(nonatomic, strong) NSMutableSet<NSString*>* requested;
@property(nonatomic, strong) UIImage* image;
@property(nonatomic) BOOL rendering;
@end

@implementation SrSVGPlayback
@end

static dispatch_queue_t SrSVGRenderQueue() {
  static dispatch_once_t once;
  static dispatch_queue_t queue;
  dispatch_once(&once, ^{
    queue = dispatch_queue_create("org.lynx.serval.svg.render",
                                  DISPATCH_QUEUE_SERIAL);
    dispatch_set_target_queue(
        queue, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0));
  });
  return queue;
}

@implementation SrSVGView {
  NSData* _svgDoc;
  SrSVGAnimatedRenderer _svgRenderer;
  CADisplayLink* _displayLink;
  SrSVGImageResources* _images;
  SrSVGPlayback* _playback;
}

- (void)updateWithData:(NSData*)data
                  size:(CGSize)size
                 color:(NSString*)color
           imageLoader:(SrSVGImageLoader)imageLoader
           renderQueue:(dispatch_queue_t)renderQueue {
  const bool valid = data.length && std::isfinite(size.width) &&
                     std::isfinite(size.height) && size.width >= 1 &&
                     size.height >= 1;
  BOOL reuseAnimation = valid && _svgRenderer.HasAnimations() &&
                        [_playback.data isEqualToData:data];
  _playback = nil;
  _svgDoc = nil;
  self.color = color;
  if (!reuseAnimation) {
    [self stopDisplayLink];
    _svgRenderer.SetDOM(nullptr);
  }
  if (!valid) {
    [self resetImageResources];
    [self setNeedsDisplay];
    return;
  }
  _playback = [[SrSVGPlayback alloc] init];
  _playback.data = data;
  _playback.size = size;
  _playback.loader = imageLoader;
  _playback.renderQueue =
      !renderQueue || renderQueue == dispatch_get_main_queue()
          ? SrSVGRenderQueue()
          : renderQueue;
  _playback.cache = self.imageCache ?: [[SrSVGImageCache alloc] init];
  _playback.requested = [NSMutableSet set];
  [self resetImageResources];
  [self setNeedsDisplay];
  if (!reuseAnimation) {
    [self preparePlayback];
  }
}

- (void)preparePlayback {
  if (!_playback || _playback.rendering || _svgRenderer.HasAnimations()) {
    return;
  }
  _playback.rendering = YES;
  NSData* data = _playback.data;
  CGSize size = _playback.size;
  SrSVGImageCache* cache = _playback.cache;
  NSString* color = self.color;
  __weak SrSVGView* weakView = self;
  __weak SrSVGPlayback* owner = _playback;
  dispatch_async(_playback.renderQueue, ^{
    if (!owner)
      return;
    SrSVGPreparedImage* prepared = [SrSVGPreparedImage prepareWithData:data
                                                                  size:size
                                                                 color:color
                                                            imageCache:cache];
    dispatch_async(dispatch_get_main_queue(), ^{
      SrSVGView* view = weakView;
      SrSVGPlayback* playback = owner;
      if (!playback || view == nil || view->_playback != playback)
        return;
      playback.rendering = NO;
      if (prepared.hasAnimations) {
        view->_svgRenderer.SetDOM([prepared takeAnimation]);
        [view resetAnimationClock];
        [view updateAnimationState];
      } else {
        if (view.color != color && ![view.color isEqualToString:color]) {
          [view preparePlayback];
          return;
        }
        playback.image = prepared.image;
      }
      [view setNeedsDisplay];
      for (NSString* href in prepared.missingImageURLs) {
        if (view->_playback != playback)
          break;
        // A second load may have finished while this bitmap was being drawn.
        if ([cache imageForHref:href]) {
          [view preparePlayback];
        } else {
          [view requestImage:href];
        }
      }
    });
  });
}

- (void)requestImage:(NSString*)href {
  if (!_playback.loader || [_playback.requested containsObject:href])
    return;
  [_playback.requested addObject:href];
  __weak SrSVGView* weakView = self;
  __weak SrSVGPlayback* owner = _playback;
  __block BOOL completed = NO;
  _playback.loader(href, ^(UIImage* image) {
    dispatch_async(dispatch_get_main_queue(), ^{
      SrSVGView* view = weakView;
      SrSVGPlayback* playback = owner;
      if (completed || !playback || !view || view->_playback != playback)
        return;
      completed = YES;
      if (!image)
        return;
      [playback.cache setImage:image forHref:href];
      if (view->_svgRenderer.HasAnimations()) {
        [view invalidateResources];
      } else {
        [view preparePlayback];
      }
    });
  });
}

- (SrIOSCanvas::ImageCallback)canvasImageCallback {
  if (!_images) {
    return {};
  }
  return [images = _images](NSString* href) {
    return [images imageForHref:href];
  };
}

- (void)drawRect:(CGRect)rect {
  if (_playback.image) {
    [_playback.image drawInRect:self.bounds];
    return;
  }
  if (_svgRenderer.HasContent()) {
    CGContextRef context = UIGraphicsGetCurrentContext();
    if (_playback) {
      CGSize size = _playback.size;
      CGContextSaveGState(context);
      CGContextScaleCTM(context, self.bounds.size.width / size.width,
                        self.bounds.size.height / size.height);
      rect = (CGRect){CGPointZero, size};
    }
    SrIOSCanvas canvas(context, [self canvasImageCallback]);
    SrSVGBox viewPort{static_cast<float>(rect.origin.x),
                      static_cast<float>(rect.origin.y),
                      static_cast<float>(rect.size.width),
                      static_cast<float>(rect.size.height)};
    std::optional<uint32_t> default_color;
    if (self.color.length > 0) {
      uint32_t parsed_color = 0;
      if (parse_svg_color(self.color.UTF8String, &parsed_color)) {
        default_color = parsed_color;
      }
    }
    _svgRenderer.Render(&canvas, viewPort, default_color);
    if (_playback)
      CGContextRestoreGState(context);
  }
}

- (SrSVGRenderResult*)parseContentWithResult:(NSString*)content {
  std::vector<SrSVGDiagnostic> diagnostics;
  _playback = nil;
  [self resetImageResources];
  SrSVGSetRendererContent(self->_svgRenderer, content, &diagnostics);
  [self resetAnimationClock];
  [self updateAnimationState];
  [self setNeedsDisplay];
  return SrSVGMakeRenderResult(diagnostics);
}

- (void)setImageCallback:(SrSvgImageCallback)imageCallback {
  _imageCallback = [imageCallback copy];
  [self resetImageResources];
  [self setNeedsDisplay];
}

- (void)setImageCache:(SrSVGImageCache*)cache {
  if (_imageCache == cache) {
    return;
  }
  _imageCache = cache;
  SrSVGPlayback* playback = _playback;
  if (playback) {
    [self updateWithData:playback.data
                    size:playback.size
                   color:self.color
             imageLoader:playback.loader
             renderQueue:playback.renderQueue];
    return;
  }
  [self resetImageResources];
  [self setNeedsDisplay];
}

- (void)resetImageResources {
  _images.view = nil;
  SrSvgImageCallback provider = _imageCallback;
  if (_playback) {
    __weak SrSVGView* weakView = self;
    provider = ^UIImage*(NSString* href) {
      [weakView requestImage:href];
      return nil;
    };
  }
  SrSVGImageCache* cache = _playback.cache ?: _imageCache;
  _images = (provider || cache)
                ? [[SrSVGImageResources alloc] initWithCache:cache]
                : nil;
  _images.view = self;
  _images.provider = provider;
}

- (void)invalidateResources {
  [_images retryMissing];
}

- (void)setColor:(NSString*)color {
  NSString* normalized = nil;
  if (color.length > 0) {
    normalized = [color
        stringByTrimmingCharactersInSet:[NSCharacterSet
                                            whitespaceAndNewlineCharacterSet]];
  }
  if ((_color == nil && normalized == nil) ||
      [_color isEqualToString:normalized]) {
    return;
  }
  _color = [normalized copy];
  [self preparePlayback];
  [self setNeedsDisplay];
}

- (void)didMoveToWindow {
  [super didMoveToWindow];
  [self updateAnimationState];
}

- (void)setHidden:(BOOL)hidden {
  [super setHidden:hidden];
  [self updateAnimationState];
}

- (instancetype)initWithData:(NSData*)data {
  self = [super init];
  if (self) {
    self->_svgDoc = data;
    std::vector<SrSVGDiagnostic> diagnostics;
    SrSVGSetRendererData(self->_svgRenderer, data, &diagnostics);
    [self resetAnimationClock];
    [self updateAnimationState];
  }
  return self;
}

- (instancetype)initWithString:(NSString*)svgDoc {
  self = [super init];
  if (self) {
    std::vector<SrSVGDiagnostic> diagnostics;
    SrSVGSetRendererContent(self->_svgRenderer, svgDoc, &diagnostics);
    [self resetAnimationClock];
    [self updateAnimationState];
  }
  return self;
}

- (void)dealloc {
  [self stopDisplayLink];
}

- (void)displayLinkDidTick:(CADisplayLink*)displayLink {
  const bool needsNextFrame =
      _svgRenderer.OnFrameTimeSeconds(displayLink.timestamp);
  [self setNeedsDisplay];
  if (!needsNextFrame) {
    [self stopDisplayLink];
  }
}

- (void)updateAnimationState {
  BOOL shouldAnimate =
      _svgRenderer.HasAnimations() && self.window != nil && !self.hidden;
  if (shouldAnimate) {
    [self startDisplayLink];
  } else {
    [self stopDisplayLink];
  }
}

- (void)startDisplayLink {
  if (_displayLink != nil) {
    return;
  }
  _svgRenderer.StartAnimationAtTimeSeconds(CACurrentMediaTime());
  if (!_svgRenderer.NeedsAnimationFrame()) {
    _svgRenderer.StopAnimation();
    return;
  }
  _displayLink =
      [CADisplayLink displayLinkWithTarget:self
                                  selector:@selector(displayLinkDidTick:)];
  [_displayLink addToRunLoop:[NSRunLoop mainRunLoop]
                     forMode:NSRunLoopCommonModes];
}

- (void)stopDisplayLink {
  [_displayLink invalidate];
  _displayLink = nil;
  _svgRenderer.StopAnimation();
}

- (void)resetAnimationClock {
  _svgRenderer.ResetAnimationClock();
}

@end
