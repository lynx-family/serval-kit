// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#import <UIKit/UIKit.h>
#import <XCTest/XCTest.h>

#import <ServalSVG/SrSVGView.h>
#import "SvgImageLoader.h"
#import "platform/iOS/SrSVGPreparedImage.h"

// Exercise the demo-local view through its existing initializer.
@interface SvgImagePreviewView : SrSVGView
- (instancetype)initWithFrame:(CGRect)frame
                      content:(NSString*)content
                        color:(NSString*)color
                  imageLoader:(SvgImageLoader*)imageLoader
                     fileName:(NSString*)fileName;
@end

static NSMutableDictionary<NSString*, NSNumber*>* requestCounts;
static NSData* responseData;

@interface ImageLoaderProtocol : NSURLProtocol
@end

@implementation ImageLoaderProtocol
+ (BOOL)canInitWithRequest:(NSURLRequest*)request {
  return [request.URL.host isEqualToString:@"image-regression.test"];
}
+ (NSURLRequest*)canonicalRequestForRequest:(NSURLRequest*)request {
  return request;
}
- (void)startLoading {
  @synchronized(ImageLoaderProtocol.class) {
    NSString* key = self.request.URL.absoluteString;
    requestCounts[key] = @([requestCounts[key] unsignedIntegerValue] + 1);
  }
  NSHTTPURLResponse* response =
      [[NSHTTPURLResponse alloc] initWithURL:self.request.URL
                                  statusCode:200
                                 HTTPVersion:@"HTTP/1.1"
                                headerFields:@{@"Content-Type": @"image/png"}];
  [self.client URLProtocol:self
        didReceiveResponse:response
        cacheStoragePolicy:NSURLCacheStorageNotAllowed];
  [self.client URLProtocol:self didLoadData:responseData];
  [self.client URLProtocolDidFinishLoading:self];
}
- (void)stopLoading {
}
@end

static NSUInteger RequestCount(NSString* url) {
  @synchronized(ImageLoaderProtocol.class) {
    return [requestCounts[url] unsignedIntegerValue];
  }
}

@interface ImageLoaderTrackingView : UIView
@property(nonatomic, copy) void (^onDisplay)(void);
@end

@implementation ImageLoaderTrackingView
- (void)setNeedsDisplay {
  [super setNeedsDisplay];
  if (self.onDisplay) {
    self.onDisplay();
  }
}
@end

@interface ImageLoaderTrackingPreview : SvgImagePreviewView
@property(nonatomic, copy) void (^onDisplay)(void);
@end

@implementation ImageLoaderTrackingPreview
- (void)setNeedsDisplay {
  [super setNeedsDisplay];
  if (self.onDisplay) {
    self.onDisplay();
  }
}
@end

@interface PlaybackTestView : SrSVGView
@property(nonatomic, copy) void (^onDisplay)(void);
@end

@implementation PlaybackTestView
- (void)setNeedsDisplay {
  [super setNeedsDisplay];
  if (self.onDisplay)
    self.onDisplay();
}
@end

static char renderQueueKey;

@interface PlaybackTestCache : SrSVGImageCache
@property(atomic) BOOL readOnWorker;
@property(atomic) NSUInteger queueReads;
@end

@implementation PlaybackTestCache
- (UIImage*)imageForHref:(NSString*)href {
  if (!NSThread.isMainThread)
    self.readOnWorker = YES;
  if (dispatch_get_specific(&renderQueueKey) == &renderQueueKey)
    self.queueReads++;
  return [super imageForHref:href];
}
@end

static NSUInteger RedPixelsInImage(UIImage* image) {
  if (!image.CGImage)
    return NSNotFound;
  size_t width = CGImageGetWidth(image.CGImage);
  size_t height = CGImageGetHeight(image.CGImage);
  NSMutableData* data = [NSMutableData dataWithLength:width * height * 4];
  CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
  CGContextRef context = CGBitmapContextCreate(
      data.mutableBytes, width, height, 8, width * 4, space,
      (CGBitmapInfo)kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
  CGContextDrawImage(context, CGRectMake(0, 0, width, height), image.CGImage);
  const uint8_t* bytes = data.bytes;
  NSUInteger count = 0;
  for (NSUInteger i = 0; i < width * height; ++i) {
    if (bytes[4 * i] > 180 && bytes[4 * i + 1] < 40 && bytes[4 * i + 2] < 40 &&
        bytes[4 * i + 3] > 180) {
      ++count;
    }
  }
  CGContextRelease(context);
  CGColorSpaceRelease(space);
  return count;
}

static NSUInteger RedPixelCount(UIView* view) {
  UIGraphicsBeginImageContextWithOptions(view.bounds.size, NO, 1);
  [view drawRect:view.bounds];
  UIImage* image = UIGraphicsGetImageFromCurrentImageContext();
  UIGraphicsEndImageContext();
  return RedPixelsInImage(image);
}

@interface ImageLoaderTests : XCTestCase
@end

@implementation ImageLoaderTests

- (void)setUp {
  [super setUp];
  requestCounts = [NSMutableDictionary dictionary];
  UIGraphicsBeginImageContextWithOptions(CGSizeMake(16, 16), NO, 1);
  [[UIColor redColor] setFill];
  UIRectFill(CGRectMake(0, 0, 16, 16));
  responseData =
      UIImagePNGRepresentation(UIGraphicsGetImageFromCurrentImageContext());
  UIGraphicsEndImageContext();
}

- (SvgImageLoader*)loader {
  SvgImageLoader* loader = [[SvgImageLoader alloc] init];
  [[loader valueForKey:@"session"] invalidateAndCancel];
  NSURLSessionConfiguration* configuration =
      [NSURLSessionConfiguration ephemeralSessionConfiguration];
  configuration.protocolClasses = @[ImageLoaderProtocol.class];
  [loader setValue:[NSURLSession sessionWithConfiguration:configuration]
            forKey:@"session"];
  return loader;
}

- (void)testStaticBitmapUsesCachedImagesOnTheRenderingThread {
  SrSVGImageCache* cache = [[SrSVGImageCache alloc] init];
  UIImage* tile = [UIImage imageWithData:responseData];
  [cache setImage:tile forHref:@"warm.png"];
  NSData* data = [@"<svg viewBox='0 0 16 16'><image href='warm.png' "
                   "width='16' height='16'/></svg>"
      dataUsingEncoding:NSUTF8StringEncoding];
  XCTestExpectation* rendered = [self expectationWithDescription:@"Bitmap"];
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    SrSVGPreparedImage* result =
        [SrSVGPreparedImage prepareWithData:data
                                       size:CGSizeMake(16, 16)
                                      color:nil
                                 imageCache:cache];
    XCTAssertFalse(result.hasAnimations);
    XCTAssertFalse(result.diagnostics.hasError);
    XCTAssertEqual(result.missingImageURLs.count, 0u);
    XCTAssertNotNil(result.image);
    XCTAssertEqual(RedPixelsInImage(result.image), 256u);
    [rendered fulfill];
  });
  [self waitForExpectations:@[rendered] timeout:3];
}

- (void)testUpdateRendersOnWorkerAndRefreshesPartialImages {
  NSData* data = [@"<svg viewBox='0 0 48 16'>"
                   "<image href='a' width='16' height='16'/>"
                   "<image href='a' x='16' width='16' height='16'/>"
                   "<image href='b' x='32' width='16' height='16'/></svg>"
      dataUsingEncoding:NSUTF8StringEncoding];
  PlaybackTestView* view =
      [[PlaybackTestView alloc] initWithFrame:CGRectMake(0, 0, 48, 16)];
  PlaybackTestCache* cache = [[PlaybackTestCache alloc] init];
  view.imageCache = cache;
  XCTestExpectation* requests =
      [self expectationWithDescription:@"Two distinct requests"];
  requests.expectedFulfillmentCount = 2;
  NSMutableDictionary* loads = [NSMutableDictionary dictionary];
  [view updateWithData:data
                  size:view.bounds.size
                 color:nil
           imageLoader:^(NSString* href, void (^complete)(UIImage*)) {
             XCTAssertTrue(NSThread.isMainThread);
             XCTAssertNil(loads[href]);
             loads[href] = [complete copy];
             [requests fulfill];
           }
           renderQueue:nil];
  XCTAssertEqual(loads.count, 0u);
  [self waitForExpectations:@[requests] timeout:3];
  XCTAssertTrue(cache.readOnWorker);
  XCTAssertEqual(RedPixelCount(view), 0u);
  UIImage* tile = [UIImage imageWithData:responseData];
  for (NSString* key in @[@"a", @"b"]) {
    XCTestExpectation* display = [self expectationWithDescription:key];
    view.onDisplay = ^{
      XCTAssertTrue(NSThread.isMainThread);
      [display fulfill];
    };
    void (^complete)(UIImage*) = loads[key];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0), ^{
      complete(tile);
      complete(nil);
    });
    [self waitForExpectations:@[display] timeout:3];
    view.onDisplay = nil;
    XCTAssertEqual(RedPixelCount(view),
                   [key isEqualToString:@"a"] ? 512u : 768u);
  }
  XCTAssertEqual(loads.count, 2u);
}

- (void)testCustomQueueHandlesInitialRenderAndResourceRefresh {
  dispatch_queue_t queue =
      dispatch_queue_create("svg.test.host", DISPATCH_QUEUE_SERIAL);
  dispatch_queue_set_specific(queue, &renderQueueKey, &renderQueueKey, NULL);
  PlaybackTestView* view =
      [[PlaybackTestView alloc] initWithFrame:CGRectMake(0, 0, 16, 16)];
  PlaybackTestCache* cache = [[PlaybackTestCache alloc] init];
  view.imageCache = cache;
  XCTestExpectation* rendered =
      [self expectationWithDescription:@"Redraw on host queue"];
  NSData* data = [@"<svg><image href='a' width='16' height='16'/></svg>"
      dataUsingEncoding:NSUTF8StringEncoding];
  __weak PlaybackTestView* weakView = view;
  [view updateWithData:data
                  size:view.bounds.size
                 color:nil
           imageLoader:^(NSString* href, void (^complete)(UIImage*)) {
             XCTAssertTrue(NSThread.isMainThread);
             XCTAssertEqual(cache.queueReads, 1u);
             weakView.onDisplay = ^{
               XCTAssertTrue(NSThread.isMainThread);
               [rendered fulfill];
             };
             complete([UIImage imageWithData:responseData]);
           }
           renderQueue:queue];
  [self waitForExpectations:@[rendered] timeout:3];
  view.onDisplay = nil;
  XCTAssertEqual(cache.queueReads, 2u);
  XCTAssertEqual(RedPixelCount(view), 256u);
}

- (void)testMainQueueFallsBackToBackgroundRendering {
  SrSVGView* view = [[SrSVGView alloc] initWithFrame:CGRectMake(0, 0, 16, 16)];
  PlaybackTestCache* cache = [[PlaybackTestCache alloc] init];
  view.imageCache = cache;
  XCTestExpectation* requested =
      [self expectationWithDescription:@"Main queue loader"];
  NSData* data = [@"<svg><image href='tile' width='16' height='16'/></svg>"
      dataUsingEncoding:NSUTF8StringEncoding];
  [view updateWithData:data
                  size:view.bounds.size
                 color:nil
           imageLoader:^(NSString* href, void (^complete)(UIImage*)) {
             XCTAssertTrue(NSThread.isMainThread);
             XCTAssertTrue(cache.readOnWorker);
             complete(nil);
             [requested fulfill];
           }
           renderQueue:dispatch_get_main_queue()];
  [self waitForExpectations:@[requested] timeout:3];
}

- (void)testUpdateDropsSupersededWorkAndLateImages {
  NSData* first = [@"<svg><image href='tile' width='16' height='16'/></svg>"
      dataUsingEncoding:NSUTF8StringEncoding];
  NSData* second =
      [@"<svg><rect fill='currentColor' width='16' height='32'/></svg>"
          dataUsingEncoding:NSUTF8StringEncoding];
  PlaybackTestView* view =
      [[PlaybackTestView alloc] initWithFrame:CGRectMake(0, 0, 16, 16)];
  view.imageCache = [[SrSVGImageCache alloc] init];
  __block void (^late)(UIImage*);
  XCTestExpectation* request =
      [self expectationWithDescription:@"First document"];
  [view updateWithData:first
                  size:view.bounds.size
                 color:nil
           imageLoader:^(NSString* href, void (^complete)(UIImage*)) {
             late = [complete copy];
             [request fulfill];
           }
           renderQueue:nil];
  [self waitForExpectations:@[request] timeout:3];
  [view updateWithData:first
                  size:view.bounds.size
                 color:nil
           imageLoader:^(NSString* href, void (^complete)(UIImage*)) {
             XCTFail(@"Superseded render started a request");
           }
           renderQueue:nil];
  [view updateWithData:second
                  size:CGSizeMake(32, 32)
                 color:@"red"
           imageLoader:nil
           renderQueue:nil];
  XCTestExpectation* display =
      [self expectationWithDescription:@"New document"];
  view.onDisplay = ^{ [display fulfill]; };
  late([UIImage imageWithData:responseData]);
  [self waitForExpectations:@[display] timeout:3];
  view.onDisplay = nil;
  XCTAssertNil([view.imageCache imageForHref:@"tile"]);
  XCTAssertEqual(RedPixelCount(view), 128u);
  [view updateWithData:[NSData data]
                  size:CGSizeZero
                 color:nil
           imageLoader:nil
           renderQueue:nil];
  XCTAssertEqual(RedPixelCount(view), 0u);
}

- (void)testUpdateKeepsAnimationPositionWhenImageArrives {
  NSData* data = [@"<svg viewBox='0 0 32 32'>"
                   "<image href='tile' y='16' width='16' height='16'/>"
                   "<rect width='32' height='16' fill='red'>"
                   "<animate attributeName='x' from='0' to='32' dur='2s' "
                   "repeatCount='indefinite'/>"
                   "</rect></svg>" dataUsingEncoding:NSUTF8StringEncoding];
  UIWindow* window = [[UIWindow alloc] initWithFrame:CGRectMake(0, 0, 32, 32)];
  PlaybackTestView* view =
      [[PlaybackTestView alloc] initWithFrame:window.bounds];
  [window addSubview:view];
  window.hidden = NO;
  XCTestExpectation* moved =
      [self expectationWithDescription:@"Animation advanced"];
  __block void (^finish)(UIImage*);
  __block NSUInteger calls = 0;
  [view updateWithData:data
                  size:CGSizeMake(64, 64)
                 color:nil
           imageLoader:^(NSString* href, void (^complete)(UIImage*)) {
             ++calls;
             finish = [complete copy];
           }
           renderQueue:nil];
  __weak PlaybackTestView* weakView = view;
  view.onDisplay = ^{
    NSUInteger red = RedPixelCount(weakView);
    if (finish && red > 0 && red < 480) {
      weakView.onDisplay = nil;
      weakView.hidden = YES;
      [moved fulfill];
    }
  };
  [self waitForExpectations:@[moved] timeout:4];
  NSUInteger paused = RedPixelCount(view);
  XCTestExpectation* ready =
      [self expectationWithDescription:@"Image displayed"];
  view.onDisplay = ^{ [ready fulfill]; };
  if (finish)
    finish([UIImage imageWithData:responseData]);
  [self waitForExpectations:@[ready] timeout:3];
  view.onDisplay = nil;
  XCTAssertEqual(RedPixelCount(view), paused + 256u);
  XCTAssertEqual(calls, 1u);
  [view removeFromSuperview];
  window.hidden = YES;
}

- (void)testStaticBitmapReportsDistinctMissesAndReusesTheViewCache {
  NSData* data = [@"<svg viewBox='0 0 48 16'>"
                   "<defs><pattern id='p' patternUnits='userSpaceOnUse' "
                   "width='8' height='8'>"
                   "<image href='b.png' width='8' height='8'/>"
                   "</pattern></defs>"
                   "<image href='a.png' width='16' height='16'/>"
                   "<rect fill='url(#p)' x='16' width='16' height='16'/>"
                   "<image href='a.png' x='32' width='16' height='16'/></svg>"
      dataUsingEncoding:NSUTF8StringEncoding];
  CGSize size = CGSizeMake(48, 16);
  SrSVGPreparedImage* cold = [SrSVGPreparedImage prepareWithData:data
                                                            size:size
                                                           color:nil
                                                      imageCache:nil];
  NSSet* expected = [NSSet setWithArray:@[@"a.png", @"b.png"]];
  XCTAssertEqualObjects(cold.missingImageURLs, expected);
  XCTAssertFalse(cold.diagnostics.hasError);
  XCTAssertNotNil(cold.image);
  XCTAssertEqual(RedPixelsInImage(cold.image), 0u);

  SrSVGView* view = [[SrSVGView alloc] initWithData:data];
  view.frame = (CGRect){CGPointZero, size};
  view.imageCache = [[SrSVGImageCache alloc] init];
  UIImage* tile = [UIImage imageWithData:responseData];
  [view.imageCache setImage:tile forHref:@"a.png"];
  SrSVGPreparedImage* partial =
      [SrSVGPreparedImage prepareWithData:data
                                     size:size
                                    color:nil
                               imageCache:view.imageCache];
  XCTAssertEqualObjects(partial.missingImageURLs,
                        [NSSet setWithObject:@"b.png"]);
  XCTAssertFalse(partial.diagnostics.hasError);
  XCTAssertEqual(RedPixelsInImage(partial.image), 512u);

  [view.imageCache setImage:tile forHref:@"b.png"];
  SrSVGPreparedImage* warm =
      [SrSVGPreparedImage prepareWithData:data
                                     size:size
                                    color:nil
                               imageCache:view.imageCache];
  XCTAssertEqualObjects(warm.missingImageURLs, [NSSet set]);
  XCTAssertEqual(RedPixelsInImage(warm.image), 768u);
  XCTAssertEqual(RedPixelCount(view), 768u);
  XCTAssertEqualObjects(partial.missingImageURLs,
                        [NSSet setWithObject:@"b.png"]);
  XCTAssertEqual(RedPixelsInImage(partial.image), 512u);
}

- (void)testAnimatedDocumentSkipsPreRenderButStillSupportsSnapshots {
  NSData* data = [@"<svg viewBox='0 0 16 16'>"
                   "<image href='tile.png' width='16' height='16'/>"
                   "<rect width='16' height='16' fill='black'>"
                   "<animate attributeName='x' from='0' to='16' dur='2s'/>"
                   "</rect></svg>" dataUsingEncoding:NSUTF8StringEncoding];
  CGSize size = CGSizeMake(16, 16);
  SrSVGPreparedImage* result = [SrSVGPreparedImage prepareWithData:data
                                                              size:size
                                                             color:nil
                                                        imageCache:nil];
  XCTAssertTrue(result.hasAnimations);
  XCTAssertNil(result.image);
  XCTAssertEqualObjects(result.missingImageURLs, [NSSet set]);
  XCTAssertFalse(result.diagnostics.hasError);

  SrSVG* renderer = [[SrSVG alloc] init];
  SrSvgImageCallback provider = ^UIImage*(NSString* href) {
    XCTAssertEqualObjects(href, @"tile.png");
    return [UIImage imageWithData:responseData];
  };
  UIImage* first = [renderer getSrSvgDrawImageWithData:data
                                               andSize:size
                                           andCallback:provider];
  XCTAssertNotNil(first);
  XCTAssertTrue(renderer.hasAnimations);
  XCTAssertEqual(RedPixelsInImage(first), 0u);
  SrSVGRenderResult* diagnostics = nil;
  UIImage* middle = [renderer getSrSvgDrawImageWithData:data
                                                andSize:size
                                               andColor:nil
                                                 atTime:1
                                            andCallback:provider
                                                 result:&diagnostics];
  XCTAssertNotNil(diagnostics);
  XCTAssertFalse(diagnostics.hasError);
  XCTAssertEqual(RedPixelsInImage(middle), 128u);
}

- (void)testPreRenderReportsInvalidDataAndSize {
  const uint8_t bytes[] = {0xff, 0xfe, 0xfa, 0xff};
  NSData* invalid = [NSData dataWithBytes:bytes length:sizeof(bytes)];
  NSData* notSvg = [@"<html/>" dataUsingEncoding:NSUTF8StringEncoding];
  NSData* svg = [@"<svg/>" dataUsingEncoding:NSUTF8StringEncoding];
  for (NSData* data in @[invalid, notSvg, svg]) {
    SrSVGPreparedImage* result = [SrSVGPreparedImage
        prepareWithData:data
                   size:data == svg ? CGSizeZero : CGSizeMake(16, 16)
                  color:nil
             imageCache:nil];
    XCTAssertNotNil(result);
    XCTAssertFalse(result.hasAnimations);
    XCTAssertNil(result.image);
    XCTAssertEqualObjects(result.missingImageURLs, [NSSet set]);
    XCTAssertTrue(result.diagnostics.hasError);
    XCTAssertGreaterThan(result.diagnostics.errorMessage.length, 0u);
  }
}

- (void)testPreRenderIncludesRuntimeDiagnosticsAndHostColor {
  NSData* data = [@"<svg viewBox='0 0 16 16'>"
                   "<use id='cycle' href='#cycle'/>"
                   "<rect width='16' height='16' fill='currentColor'/></svg>"
      dataUsingEncoding:NSUTF8StringEncoding];
  SrSVGPreparedImage* result =
      [SrSVGPreparedImage prepareWithData:data
                                     size:CGSizeMake(16, 16)
                                    color:@"#ff0000"
                               imageCache:nil];
  XCTAssertNotNil(result.image);
  XCTAssertEqual(RedPixelsInImage(result.image), 256u);
  XCTAssertTrue(result.diagnostics.hasError);
  XCTAssertTrue([result.diagnostics.errorMessage containsString:@"recursive"]);
}

- (void)testSharedRequestsCoalesceAndNotifyBothViewsOnMainThread {
  SvgImageLoader* loader = [self loader];
  NSString* url = @"https://image-regression.test/shared.png";
  ImageLoaderTrackingView* first = [[ImageLoaderTrackingView alloc] init];
  ImageLoaderTrackingView* second = [[ImageLoaderTrackingView alloc] init];
  XCTestExpectation* ready =
      [self expectationWithDescription:@"Both views redraw"];
  ready.expectedFulfillmentCount = 2;
  first.onDisplay = ^{
    XCTAssertTrue(NSThread.isMainThread);
    [ready fulfill];
  };
  second.onDisplay = first.onDisplay;
  XCTAssertNil([loader imageForHref:url view:first]);
  XCTAssertNil([loader imageForHref:url view:first]);
  XCTAssertNil([loader imageForHref:url view:second]);
  [self waitForExpectations:@[ready] timeout:5];
  XCTAssertEqual(RequestCount(url), 1u);
  XCTAssertNotNil([loader imageForHref:url view:first]);
  XCTAssertEqual([loader imageForHref:url view:first],
                 [loader imageForHref:url view:second]);
  XCTAssertEqual(RequestCount(url), 1u);
}

- (void)testPendingRequestDoesNotRetainItsView {
  SvgImageLoader* loader = [self loader];
  NSString* url = @"https://image-regression.test/weak-view.png";
  __weak UIView* weakView;
  @autoreleasepool {
    UIView* view = [[UIView alloc] init];
    weakView = view;
    XCTAssertNil([loader imageForHref:url view:view]);
  }
  XCTAssertNil(weakView);

  ImageLoaderTrackingView* replacement = [[ImageLoaderTrackingView alloc] init];
  XCTestExpectation* ready =
      [self expectationWithDescription:@"Replacement view redraws"];
  replacement.onDisplay = ^{
    XCTAssertTrue(NSThread.isMainThread);
    [ready fulfill];
  };
  XCTAssertNil([loader imageForHref:url view:replacement]);
  [self waitForExpectations:@[ready] timeout:5];
  XCTAssertEqual(RequestCount(url), 1u);
  XCTAssertNotNil([loader imageForHref:url view:replacement]);
}

- (void)testQueuedImageLookupDoesNotRetainViewOrCallProviderAfterRelease {
  __weak SrSVGView* weakView;
  __block NSUInteger calls = 0;
  @autoreleasepool {
    SrSVGView* view = [[SrSVGView alloc]
        initWithString:
            @"<svg><image width='32' height='32' href='a.png'/></svg>"];
    view.frame = CGRectMake(0, 0, 32, 32);
    weakView = view;
    view.imageCallback = ^UIImage*(NSString* href) {
      ++calls;
      return nil;
    };
    XCTAssertEqual(RedPixelCount(view), 0u);
  }
  XCTAssertNil(weakView);
  XCTestExpectation* turn = [self expectationWithDescription:@"Queue drained"];
  dispatch_async(dispatch_get_main_queue(), ^{ [turn fulfill]; });
  [self waitForExpectations:@[turn] timeout:3];
  XCTAssertEqual(calls, 0u);
}

- (void)testImageCallbackCanHideAndReplaceContent {
  SrSVGView* view = [[SrSVGView alloc]
      initWithString:@"<svg viewBox='0 0 32 32'>"
                      "<image width='32' height='32' href='missing.png'/>"
                      "<rect width='16' height='32' fill='red'/></svg>"];
  view.frame = CGRectMake(0, 0, 32, 32);
  __weak SrSVGView* weakView = view;
  __block NSUInteger calls = 0;
  XCTestExpectation* replaced =
      [self expectationWithDescription:@"Replaced after draw"];
  view.imageCallback = ^UIImage*(NSString* href) {
    ++calls;
    weakView.hidden = YES;
    SrSVGRenderResult* result = [weakView
        parseContentWithResult:@"<svg viewBox='0 0 32 32'><rect width='32' "
                               @"height='32' fill='red'/></svg>"];
    XCTAssertFalse(result.hasError);
    [replaced fulfill];
    return nil;
  };
  XCTAssertEqual(RedPixelCount(view), 512u);
  XCTAssertEqual(calls, 0u);
  [self waitForExpectations:@[replaced] timeout:3];
  XCTAssertTrue(view.hidden);
  view.hidden = NO;
  XCTAssertEqual(RedPixelCount(view), 1024u);
  XCTAssertEqual(calls, 1u);
}

- (void)testImageCallbackReplacementSchedulesAnotherDraw {
  SrSVGView* view = [[SrSVGView alloc]
      initWithString:
          @"<svg><image width='32' height='32' href='a.png'/></svg>"];
  UIWindow* window = [[UIWindow alloc] initWithFrame:CGRectMake(0, 0, 32, 32)];
  view.frame = window.bounds;
  __weak SrSVGView* weakView = view;
  XCTestExpectation* replaced =
      [self expectationWithDescription:@"New image requested"];
  view.imageCallback = ^UIImage*(NSString* href) {
    if ([href isEqualToString:@"a.png"]) {
      [weakView parseContentWithResult:
                    @"<svg><image width='32' height='32' href='b.png'/></svg>"];
    } else {
      XCTAssertEqualObjects(href, @"b.png");
      weakView.imageCallback = nil;
      [replaced fulfill];
    }
    return nil;
  };
  [window addSubview:view];
  window.hidden = NO;
  [self waitForExpectations:@[replaced] timeout:3];
  [view removeFromSuperview];
  window.hidden = YES;
}

- (void)testImageCallbackCanClearContent {
  SrSVGView* view = [[SrSVGView alloc]
      initWithString:@"<svg viewBox='0 0 32 32'>"
                      "<image width='32' height='32' href='tile.png'/></svg>"];
  view.frame = CGRectMake(0, 0, 32, 32);
  __weak SrSVGView* weakView = view;
  UIImage* image = [UIImage imageWithData:responseData];
  XCTestExpectation* cleared =
      [self expectationWithDescription:@"Cleared after draw"];
  view.imageCallback = ^UIImage*(NSString* href) {
    [weakView parseContentWithResult:@""];
    [cleared fulfill];
    return image;
  };
  XCTAssertEqual(RedPixelCount(view), 0u);
  [self waitForExpectations:@[cleared] timeout:3];
  XCTAssertEqual(RedPixelCount(view), 0u);
}

- (void)testProviderReplacementDiscardsOldBatchAndSchedulesRedraw {
  SrSVGView* view = [[SrSVGView alloc]
      initWithString:@"<svg><image width='32' height='32' href='a.png'/>"
                      "<image width='32' height='32' href='b.png'/></svg>"];
  UIWindow* window = [[UIWindow alloc] initWithFrame:CGRectMake(0, 0, 32, 32)];
  view.frame = window.bounds;
  __weak SrSVGView* weakView = view;
  __block NSUInteger oldCalls = 0;
  XCTestExpectation* replacement =
      [self expectationWithDescription:@"New provider"];
  replacement.expectedFulfillmentCount = 2;
  UIImage* stale = [UIImage imageWithData:responseData];
  view.imageCallback = ^UIImage*(NSString* href) {
    ++oldCalls;
    weakView.imageCallback = ^UIImage*(NSString* url) {
      [replacement fulfill];
      return nil;
    };
    return stale;
  };
  [window addSubview:view];
  window.hidden = NO;
  [self waitForExpectations:@[replacement] timeout:3];
  XCTAssertEqual(oldCalls, 1u);
  XCTAssertEqual(RedPixelCount(view), 0u);
  [view removeFromSuperview];
  window.hidden = YES;
}

- (void)testMissingImagesAreBatchedAndRetriedOnlyOnNotification {
  SrSVGView* view = [[SrSVGView alloc]
      initWithString:
          @"<svg viewBox='0 0 32 32'><defs><pattern id='p' "
          @"patternUnits='userSpaceOnUse' "
           "width='8' height='8'><image width='8' height='8' href='tile.png'/>"
           "</pattern></defs><rect width='32' height='32' "
           "fill='url(#p)'/></svg>"];
  view.frame = CGRectMake(0, 0, 32, 32);
  XCTestExpectation* miss = [self expectationWithDescription:@"First lookup"];
  XCTestExpectation* hit = [self expectationWithDescription:@"Cache populated"];
  __block NSUInteger calls = 0;
  __block BOOL ready = NO;
  UIImage* image = [UIImage imageWithData:responseData];
  view.imageCallback = ^UIImage*(NSString* href) {
    XCTAssertTrue(NSThread.isMainThread);
    XCTAssertEqualObjects(href, @"tile.png");
    ++calls;
    if (!ready) {
      [miss fulfill];
      return nil;
    }
    [hit fulfill];
    return image;
  };
  XCTAssertEqual(RedPixelCount(view), 0u);
  XCTAssertEqual(RedPixelCount(view), 0u);
  XCTAssertEqual(calls, 0u);
  [self waitForExpectations:@[miss] timeout:3];
  XCTAssertEqual(RedPixelCount(view), 0u);
  XCTestExpectation* turn = [self expectationWithDescription:@"No polling"];
  dispatch_async(dispatch_get_main_queue(), ^{ [turn fulfill]; });
  [self waitForExpectations:@[turn] timeout:3];
  XCTAssertEqual(calls, 1u);
  ready = YES;
  [view invalidateResources];
  [view invalidateResources];
  [self waitForExpectations:@[hit] timeout:3];
  XCTAssertEqual(RedPixelCount(view), 1024u);
  XCTAssertEqual(RedPixelCount(view), 1024u);
  XCTAssertEqual(calls, 2u);
}

- (void)testCachedImagesDrawImmediatelyAndOnlyMissesReachProvider {
  SrSVGView* view = [[SrSVGView alloc]
      initWithString:@"<svg viewBox='0 0 32 32'>"
                      "<image width='16' height='16' href='warm.png'/>"
                      "<image x='16' width='16' height='16' href='cold.png'/>"
                      "</svg>"];
  view.frame = CGRectMake(0, 0, 32, 32);
  UIImage* image = [UIImage imageWithData:responseData];
  XCTestExpectation* cold = [self expectationWithDescription:@"Cache miss"];
  __block NSUInteger requests = 0;
  view.imageCallback = ^UIImage*(NSString* href) {
    XCTAssertEqualObjects(href, @"cold.png");
    ++requests;
    [cold fulfill];
    return image;
  };
  SrSVGImageCache* cache = [[SrSVGImageCache alloc] init];
  view.imageCache = cache;
  [cache setImage:image forHref:@"warm.png"];
  XCTAssertEqual(RedPixelCount(view), 256u);
  XCTAssertEqual(requests, 0u);
  XCTAssertNil([cache imageForHref:@"cold.png"]);
  [self waitForExpectations:@[cold] timeout:3];
  XCTAssertEqual(requests, 1u);
  XCTAssertEqual(RedPixelCount(view), 512u);
  XCTAssertEqual([cache imageForHref:@"cold.png"], image);
  view.imageCallback = nil;
  XCTAssertEqual(RedPixelCount(view), 512u);
  view.imageCache = nil;
  XCTAssertEqual(RedPixelCount(view), 0u);
  XCTAssertEqual([cache imageForHref:@"warm.png"], image);
}

- (void)testSharedCacheWithoutCallbackDrawsFirstFrameAndRechecksMisses {
  SrSVGImageCache* cache = [[SrSVGImageCache alloc] init];
  UIImage* image = [UIImage imageWithData:responseData];
  [cache setImage:image forHref:@"warm.png"];
  ImageLoaderTrackingPreview* view = [[ImageLoaderTrackingPreview alloc]
      initWithString:@"<svg viewBox='0 0 32 32'>"
                      "<image width='16' height='16' href='warm.png'/>"
                      "<image x='16' width='16' height='16' href='cold.png'/>"
                      "</svg>"];
  view.frame = CGRectMake(0, 0, 32, 32);
  view.imageCache = cache;
  XCTAssertEqual(RedPixelCount(view), 256u);
  XCTestExpectation* miss = [self expectationWithDescription:@"Miss drained"];
  dispatch_async(dispatch_get_main_queue(), ^{ [miss fulfill]; });
  [self waitForExpectations:@[miss] timeout:3];
  XCTestExpectation* redraw = [self expectationWithDescription:@"Cache filled"];
  view.onDisplay = ^{ [redraw fulfill]; };
  [cache setImage:image forHref:@"cold.png"];
  [view invalidateResources];
  [self waitForExpectations:@[redraw] timeout:3];
  view.onDisplay = nil;
  XCTAssertEqual(RedPixelCount(view), 512u);
}

- (void)testSharedCacheKeepsPendingRequestsLocalAndRechecksBeforeLoading {
  NSString* content = @"<svg viewBox='0 0 32 32'>"
                       "<image width='32' height='32' href='tile.png'/></svg>";
  SrSVGImageCache* cache = [[SrSVGImageCache alloc] init];
  UIImage* image = [UIImage imageWithData:responseData];
  SrSVGView* first = [[SrSVGView alloc] initWithString:content];
  SrSVGView* second = [[SrSVGView alloc] initWithString:content];
  __block NSUInteger requests = 0;
  for (SrSVGView* view in @[first, second]) {
    view.frame = CGRectMake(0, 0, 32, 32);
    view.imageCache = cache;
    view.imageCallback = ^UIImage*(NSString* href) {
      ++requests;
      return image;
    };
    XCTAssertEqual(RedPixelCount(view), 0u);
  }
  XCTestExpectation* drained =
      [self expectationWithDescription:@"Both queued lookups"];
  dispatch_async(dispatch_get_main_queue(), ^{ [drained fulfill]; });
  [self waitForExpectations:@[drained] timeout:3];
  XCTAssertEqual(requests, 1u);
  first.imageCallback = nil;
  XCTAssertEqual(RedPixelCount(second), 1024u);
  [second parseContentWithResult:content];
  XCTAssertEqual(RedPixelCount(second), 1024u);
  second.imageCache = [[SrSVGImageCache alloc] init];
  XCTAssertEqual(RedPixelCount(second), 0u);
  second.imageCallback = nil;
}

- (void)testReadyImageDisplaysWhileAnotherImageIsPending {
  SrSVGView* view = [[SrSVGView alloc]
      initWithString:@"<svg viewBox='0 0 32 32'>"
                      "<image width='16' height='16' href='slow.png'/>"
                      "<image x='16' width='16' height='16' href='fast.png'/>"
                      "</svg>"];
  view.frame = CGRectMake(0, 0, 32, 32);
  UIImage* image = [UIImage imageWithData:responseData];
  XCTestExpectation* fast = [self expectationWithDescription:@"First image"];
  XCTestExpectation* slow = [self expectationWithDescription:@"Second image"];
  __block BOOL ready = NO;
  view.imageCallback = ^UIImage*(NSString* href) {
    if ([href isEqualToString:@"fast.png"]) {
      XCTAssertFalse(ready);
      [fast fulfill];
      return image;
    }
    if (!ready) {
      return nil;
    }
    [slow fulfill];
    return image;
  };
  XCTAssertEqual(RedPixelCount(view), 0u);
  [self waitForExpectations:@[fast] timeout:3];
  XCTAssertEqual(RedPixelCount(view), 256u);
  ready = YES;
  [view invalidateResources];
  [self waitForExpectations:@[slow] timeout:3];
  XCTAssertEqual(RedPixelCount(view), 512u);
}

- (void)testImageCallbackDuringPlayback {
  SrSVGView* view = [[SrSVGView alloc]
      initWithString:@"<svg viewBox='0 0 32 32'>"
                      "<image width='32' height='32' href='tile.png'/>"
                      "<rect width='32' height='32' fill='black'>"
                      "<animate attributeName='x' from='0' to='32' "
                      "dur='0.2s' fill='freeze'/></rect></svg>"];
  UIWindow* window = [[UIWindow alloc] initWithFrame:CGRectMake(0, 0, 32, 32)];
  view.frame = window.bounds;
  UIImage* image = [UIImage imageWithData:responseData];
  view.imageCallback = ^UIImage*(NSString* href) {
    XCTAssertEqualObjects(href, @"tile.png");
    return image;
  };
  XCTAssertEqual(RedPixelCount(view), 0u);
  [window addSubview:view];
  window.hidden = NO;
  NSPredicate* visible =
      [NSPredicate predicateWithBlock:^BOOL(id obj, NSDictionary* bindings) {
        return RedPixelCount(obj) > 900;
      }];
  [self expectationForPredicate:visible evaluatedWithObject:view handler:nil];
  [self waitForExpectationsWithTimeout:3 handler:nil];
  view.imageCallback = nil;
  XCTAssertEqual(RedPixelCount(view), 0u);
  [view removeFromSuperview];
  window.hidden = YES;
}

- (void)testActualPreviewRepaintsAfterRemoteImageCompletes {
  SvgImageLoader* loader = [self loader];
  NSString* url = @"https://image-regression.test/preview.png";
  NSString* content = [NSString
      stringWithFormat:
          @"<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 32 32'>"
           "<image width='32' height='32' href='%@'/></svg>",
          url];
  ImageLoaderTrackingPreview* preview =
      [[ImageLoaderTrackingPreview alloc] initWithFrame:CGRectMake(0, 0, 32, 32)
                                                content:content
                                                  color:nil
                                            imageLoader:loader
                                               fileName:@"loader-preview.svg"];
  XCTestExpectation* ready =
      [self expectationWithDescription:@"Preview redraws"];
  preview.onDisplay = ^{
    XCTAssertTrue(NSThread.isMainThread);
    [ready fulfill];
  };
  XCTAssertEqual(RedPixelCount(preview), 0u);
  [self waitForExpectations:@[ready] timeout:5];
  XCTAssertGreaterThan(RedPixelCount(preview), 900u);

  [loader clearCallbacks];
  SvgImagePreviewView* replacement =
      [[SvgImagePreviewView alloc] initWithFrame:preview.frame
                                         content:content
                                           color:nil
                                     imageLoader:loader
                                        fileName:@"loader-preview.svg"];
  XCTAssertGreaterThan(RedPixelCount(replacement), 900u);
  XCTAssertEqual(RequestCount(url), 1u);
}

@end
