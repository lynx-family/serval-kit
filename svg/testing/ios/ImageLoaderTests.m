// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#import <UIKit/UIKit.h>
#import <XCTest/XCTest.h>

#import <ServalSVG/SrSVGView.h>
#import "SvgImageLoader.h"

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

static NSUInteger RedPixelsInImage(UIImage* image) {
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
    __block BOOL requested = NO;
    BOOL animated = YES;
    UIImage* image =
        [SrSVG renderStaticImageWithData:data
                                    size:CGSizeMake(16, 16)
                                   color:nil
                           imageCallback:^UIImage*(NSString* href) {
                             XCTAssertFalse(NSThread.isMainThread);
                             requested = YES;
                             return [cache imageForHref:href];
                           }
                           hasAnimations:&animated];
    XCTAssertTrue(requested);
    XCTAssertFalse(animated);
    XCTAssertNotNil(image);
    XCTAssertEqual(RedPixelsInImage(image), 256u);
    [rendered fulfill];
  });
  [self waitForExpectations:@[rendered] timeout:3];
}

- (void)testStaticBitmapDistinguishesAnimationFromDecodeFailure {
  NSData* animatedData =
      [@"<svg><rect width='10' height='10'>"
        "<animate attributeName='x' from='0' to='1' "
        "dur='1s'/></rect></svg>" dataUsingEncoding:NSUTF8StringEncoding];
  const uint8_t bytes[] = {0xff, 0xfe, 0xfa, 0xff};
  NSData* invalid = [NSData dataWithBytes:bytes length:sizeof(bytes)];
  BOOL animated = NO;
  for (NSData* data in @[animatedData, invalid]) {
    XCTAssertNil([SrSVG renderStaticImageWithData:data
                                             size:CGSizeMake(10, 10)
                                            color:nil
                                    imageCallback:^UIImage*(NSString* href) {
                                      XCTFail(@"Unexpected image lookup");
                                      return nil;
                                    }
                                    hasAnimations:&animated]);
    XCTAssertEqual(animated, data == animatedData);
  }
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
