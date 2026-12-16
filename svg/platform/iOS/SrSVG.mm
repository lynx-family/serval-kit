// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "platform/iOS/SrSVG.h"
#include "parser/SrSVGTraversalState.h"
#include "platform/iOS/SrSVGPreparedImage.h"

#import <Foundation/Foundation.h>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "element/SrSVGTypes.h"
#include "parser/SrSVGDOM.h"
#include "platform/iOS/SrIOSCanvas.h"

using serval::svg::ios::SrIOSCanvas;
using serval::svg::parser::SrSVGDiagnostic;
using serval::svg::parser::SrSVGDOM;

static std::unique_ptr<SrSVGDOM> SrSVGParseSVGStringDoc(
    NSString* svgDoc, std::vector<SrSVGDiagnostic>* diagnostics) {
  const char* contents = [svgDoc UTF8String];
  if (!contents) {
    return nullptr;
  }
  return SrSVGDOM::make(contents, strlen(contents), diagnostics);
}

static SrSVGRenderResult* SrSVGMakeRenderResult(
    const std::vector<SrSVGDiagnostic>& diagnostics, NSString* failure = nil) {
  NSString* errorMessage =
      diagnostics.empty()
          ? failure
          : [NSString stringWithUTF8String:diagnostics.front().message.c_str()];
  return [[SrSVGRenderResult alloc]
      initWithError:!diagnostics.empty() || failure != nil
       errorMessage:errorMessage];
}

static void SrSVGApplyDefaultColor(SrSVGDOM& svgDom, NSString* color) {
  NSString* normalized = nil;
  if (color.length > 0) {
    normalized = [color
        stringByTrimmingCharactersInSet:[NSCharacterSet
                                            whitespaceAndNewlineCharacterSet]];
  }
  if (normalized.length > 0) {
    uint32_t default_color = 0;
    if (parse_svg_color(normalized.UTF8String, &default_color)) {
      svgDom.SetDefaultColor(default_color);
      return;
    }
  }
  svgDom.ResetDefaultColor();
}

static bool SrSVGValidImageSize(CGSize size) {
  return size.width >= 1 && size.height >= 1 &&
         serval::svg::parser::SrSVGTraversalState::OffscreenPixels(size.width,
                                                                   size.height);
}

// Legacy snapshot callers receive a transparent bitmap for a missing DOM.
static UIImage* SrSVGDrawImage(
    SrSVGDOM* svgDom, CGSize size, NSString* color, SrSvgImageCallback imageCb,
    std::optional<NSTimeInterval> seconds = std::nullopt) {
  CGColorSpaceRef cgColorSpace = CGColorSpaceCreateDeviceRGB();
  if (!cgColorSpace)
    return nil;
  CGContextRef cgContext =
      CGBitmapContextCreate(NULL, size.width, size.height, 8, 0, cgColorSpace,
                            kCGImageAlphaPremultipliedLast);
  if (!cgContext) {
    CGColorSpaceRelease(cgColorSpace);
    return nil;
  }
  CGContextSetInterpolationQuality(cgContext, kCGInterpolationMedium);
  CGContextSetAllowsAntialiasing(cgContext, YES);
  CGContextSetShouldAntialias(cgContext, YES);
  // Use the top-left origin expected by the SVG canvas.
  CGContextTranslateCTM(cgContext, 0, size.height);
  CGContextScaleCTM(cgContext, 1, -1);
  if (svgDom) {
    SrSVGApplyDefaultColor(*svgDom, color);
    SrIOSCanvas canvas(cgContext, imageCb);
    SrSVGBox viewPort{0.f, 0.f, static_cast<float>(size.width),
                      static_cast<float>(size.height)};
    if (seconds) {
      svgDom->RenderAtTime(&canvas, viewPort, *seconds);
    } else {
      svgDom->Render(&canvas, viewPort);
    }
  }
  CGImageRef cgImage = CGBitmapContextCreateImage(cgContext);
  UIImage* renderImage =
      cgImage ? [[UIImage alloc] initWithCGImage:cgImage] : nil;
  if (cgImage)
    CGImageRelease(cgImage);
  CGContextRelease(cgContext);
  CGColorSpaceRelease(cgColorSpace);
  return renderImage;
}

@interface SrSVG ()
@property(atomic, assign) BOOL parsedDocumentHasAnimations;
@end

@implementation SrSVG {
  NSData* _svgDoc;
}

- (instancetype)initWithData:(NSData*)data {
  self = [super init];
  if (self) {
    self->_svgDoc = data;
    NSString* svgDoc = [[NSString alloc] initWithData:data
                                             encoding:NSUTF8StringEncoding];
    auto svgDom = SrSVGParseSVGStringDoc(svgDoc, nullptr);
    self.parsedDocumentHasAnimations = svgDom && svgDom->HasAnimations();
  }
  return self;
}

- (instancetype)initWithString:(NSString*)svgDoc {
  self = [super init];
  if (self) {
    auto svgDom = SrSVGParseSVGStringDoc(svgDoc, nullptr);
    self.parsedDocumentHasAnimations = svgDom && svgDom->HasAnimations();
  }
  return self;
}

- (UIImage*)getSrSvgDrawImageWithData:(NSData*)data
                              andSize:(CGSize)size
                          andCallback:(SrSvgImageCallback)imageCb {
  return [self getSrSvgDrawImageWithData:data
                                 andSize:size
                                andColor:nil
                             andCallback:imageCb
                                  result:nil];
}

- (UIImage*)getSrSvgDrawImageWithData:(NSData*)data
                              andSize:(CGSize)size
                             andColor:(NSString*)color
                          andCallback:(SrSvgImageCallback)imageCb {
  return [self getSrSvgDrawImageWithData:data
                                 andSize:size
                                andColor:color
                             andCallback:imageCb
                                  result:nil];
}

- (UIImage*)getSrSvgDrawImageWithData:(NSData*)data
                              andSize:(CGSize)size
                             andColor:(NSString*)color
                          andCallback:(SrSvgImageCallback)imageCb
                               result:(SrSVGRenderResult* _Nullable* _Nullable)
                                          result {
  return [self snapshotWithData:data
                           size:size
                          color:color
                           time:std::nullopt
                  imageCallback:imageCb
                         result:result];
}

- (UIImage*)getSrSvgDrawImageWithData:(NSData*)data
                              andSize:(CGSize)size
                             andColor:(NSString*)color
                               atTime:(NSTimeInterval)seconds
                          andCallback:(SrSvgImageCallback)imageCb
                               result:(SrSVGRenderResult* _Nullable* _Nullable)
                                          result {
  return [self snapshotWithData:data
                           size:size
                          color:color
                           time:seconds
                  imageCallback:imageCb
                         result:result];
}

- (UIImage*)snapshotWithData:(NSData*)data
                        size:(CGSize)size
                       color:(NSString*)color
                        time:(std::optional<NSTimeInterval>)seconds
               imageCallback:(SrSvgImageCallback)imageCb
                      result:(SrSVGRenderResult* _Nullable* _Nullable)result {
  NSString* dataString = [[NSString alloc] initWithData:data
                                               encoding:NSUTF8StringEncoding];
  if (!dataString) {
    if (result) {
      *result = [[SrSVGRenderResult alloc] initWithError:NO errorMessage:nil];
    }
    return nil;
  }
  if (!SrSVGValidImageSize(size))
    return nil;
  std::vector<SrSVGDiagnostic> diagnostics;
  // Keep this draw's DOM alive across concurrent or reentrant draws.
  auto dom = SrSVGParseSVGStringDoc(dataString, &diagnostics);
  self.parsedDocumentHasAnimations = dom && dom->HasAnimations();
  UIImage* image = SrSVGDrawImage(dom.get(), size, color, imageCb, seconds);
  if (result) {
    *result = SrSVGMakeRenderResult(diagnostics);
  }
  return image;
}

- (BOOL)hasAnimations {
  return self.parsedDocumentHasAnimations;
}

@end

@implementation SrSVGPreparedImage {
  std::unique_ptr<SrSVGDOM> _animation;
}

+ (instancetype)prepareWithData:(NSData*)data
                           size:(CGSize)size
                          color:(NSString*)color
                     imageCache:(SrSVGImageCache*)imageCache {
  std::vector<SrSVGDiagnostic> diagnostics;
  NSString* source = [[NSString alloc] initWithData:data
                                           encoding:NSUTF8StringEncoding];
  auto dom = SrSVGParseSVGStringDoc(source, &diagnostics);
  BOOL animated = dom && dom->HasAnimations();
  UIImage* image = nil;
  NSString* failure = nil;
  NSMutableSet<NSString*>* missing = [NSMutableSet set];
  if (!dom) {
    failure = source ? @"Invalid SVG document." : @"Invalid UTF-8 SVG data.";
  } else if (!animated && !SrSVGValidImageSize(size)) {
    failure = @"Invalid SVG bitmap size.";
  } else if (!animated) {
    image = SrSVGDrawImage(dom.get(), size, color, ^UIImage*(NSString* href) {
      if (!href.length)
        return nil;
      UIImage* cached = [imageCache imageForHref:href];
      if (!cached)
        [missing addObject:href];
      return cached;
    });
    if (!image)
      failure = @"Could not create SVG bitmap.";
  }
  SrSVGPreparedImage* result = [[self alloc] init];
  result->_image = image;
  result->_missingImageURLs = [missing copy];
  result->_diagnostics =
      SrSVGMakeRenderResult(dom ? dom->diagnostics() : diagnostics, failure);
  if (animated)
    result->_animation = std::move(dom);
  return result;
}

- (BOOL)hasAnimations {
  return _animation != nullptr;
}

- (std::unique_ptr<SrSVGDOM>)takeAnimation {
  return std::move(_animation);
}

@end
