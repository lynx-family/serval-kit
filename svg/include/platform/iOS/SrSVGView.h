// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#import <UIKit/UIKit.h>

#import "SrSVG.h"

NS_ASSUME_NONNULL_BEGIN

// Share decoded images for one loader and decode size. Background bitmap
// renders may read the cache. Each view tracks its own missing hrefs.
@interface SrSVGImageCache : NSObject
- (nullable UIImage*)imageForHref:(NSString*)href;
- (void)setImage:(UIImage*)image forHref:(NSString*)href;
@end

// Requested once per missing href on the main queue. Complete on any queue
// with a decoded image, or nil on failure.
typedef void (^SrSVGImageLoader)(NSString* href,
                                 void (^completion)(UIImage* _Nullable image));

@interface SrSVGView : UIView

// Call on the main thread with a pixel viewport. Parsing and static drawing
// run on a worker. The view plays animations and refreshes images automatically.
// Update again for a new document or viewport. Empty data clears the view.
// Pass a background queue for parsing and every static redraw, or nil for
// the SDK serial queue. The main queue also selects the SDK queue.
// The loader is retained until the next update. Capture the view weakly.
- (void)updateWithData:(NSData*)data
                  size:(CGSize)size
                 color:(nullable NSString*)color
           imageLoader:(nullable SrSVGImageLoader)imageLoader
           renderQueue:(nullable dispatch_queue_t)renderQueue;

@property(nonatomic, copy, nullable) NSString* color;
// Called on the main queue after drawing, once per missing href. Return an
// available image for the next draw, or nil while the resource is unavailable.
@property(nonatomic, copy, nullable) SrSvgImageCallback imageCallback;

// Shared images are available even without an imageCallback. With nil, each
// document gets a private cache. Configure on the main thread.
@property(nonatomic, strong, nullable) SrSVGImageCache* imageCache;

// Retry unresolved images on the main queue when the loader reports readiness.
- (void)invalidateResources;

- (instancetype)initWithString:(NSString*)svgDoc;
- (instancetype)initWithData:(NSData*)data;
// Preferred entry for callers that need both rendering and diagnostics.
- (SrSVGRenderResult*)parseContentWithResult:(NSString*)content;

@end

NS_ASSUME_NONNULL_END
