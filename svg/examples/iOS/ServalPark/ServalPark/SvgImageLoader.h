// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#import <UIKit/UIKit.h>

@class SrSVGImageCache;

NS_ASSUME_NONNULL_BEGIN

@interface SvgImageLoader : NSObject

@property(nonatomic, strong, readonly) SrSVGImageCache* cache;

// Used by the demo on the main thread after the SVG draw finishes.
// Remote images return nil until ready, then redraw each requesting view.
- (nullable UIImage*)imageForHref:(nullable NSString*)href view:(UIView*)view;
- (void)clearCallbacks;

@end

NS_ASSUME_NONNULL_END
