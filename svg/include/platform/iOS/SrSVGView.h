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

@interface SrSVGView : UIView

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
