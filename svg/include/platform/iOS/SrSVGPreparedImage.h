// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_PLATFORM_IOS_SRSVGPREPAREDIMAGE_H_
#define SVG_INCLUDE_PLATFORM_IOS_SRSVGPREPAREDIMAGE_H_

#import "platform/iOS/SrSVGView.h"

#ifdef __cplusplus
#include <memory>
#include "parser/SrSVGDOM.h"
#endif

NS_ASSUME_NONNULL_BEGIN

// Private worker output. The view takes the animated DOM on the main queue.
@interface SrSVGPreparedImage : NSObject
@property(nonatomic, readonly, nullable) UIImage* image;
@property(nonatomic, readonly) BOOL hasAnimations;
@property(nonatomic, readonly) NSSet<NSString*>* missingImageURLs;
@property(nonatomic, readonly) SrSVGRenderResult* diagnostics;

+ (instancetype)prepareWithData:(NSData*)data
                           size:(CGSize)size
                          color:(nullable NSString*)color
                     imageCache:(nullable SrSVGImageCache*)imageCache;
#ifdef __cplusplus
- (std::unique_ptr<serval::svg::parser::SrSVGDOM>)takeAnimation;
#endif
@end

NS_ASSUME_NONNULL_END
#endif  // SVG_INCLUDE_PLATFORM_IOS_SRSVGPREPAREDIMAGE_H_
