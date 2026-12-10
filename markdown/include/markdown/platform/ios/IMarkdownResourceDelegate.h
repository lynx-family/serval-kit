// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef THIRD_PARTY_MARKDOWN_IOS_I_RESOURCE_DELEGATE_H_
#define THIRD_PARTY_MARKDOWN_IOS_I_RESOURCE_DELEGATE_H_

#import <ServalMarkdown/IMarkdownPlatformViewHandle.h>
#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN

// Layout metrics are in points. Ascent is negative and descent is positive.
@protocol IMarkdownFormula <NSObject>
@property(nonatomic, readonly) CGFloat ascent;
@property(nonatomic, readonly) CGFloat descent;
@property(nonatomic, readonly) CGFloat advance;
- (void)drawInContext:(CGContextRef)context rect:(CGRect)rect;
@end

// Set lazyable to YES to defer loading offscreen. NO or an unimplemented
// measure method requests an immediate load during layout. Use negative
// dimensions for the built-in placeholder. Sizes are in points.
typedef struct {
  float width;
  float height;
  BOOL lazyable;
} ServalMarkdownImagePlaceholder;
typedef struct {
  ServalMarkdownMeasureResult size;
  ServalMarkdownVerticalAlign verticalAlign;
  float verticalAlignLength;
  BOOL lazyable;
} ServalMarkdownInlineViewPlaceholder;
typedef struct {
  ServalMarkdownMeasureResult size;
  BOOL lazyable;
} ServalMarkdownFormulaPlaceholder;

@protocol IMarkdownResourceDelegate <NSObject>
// Called during layout, which may run off the main thread.
- (nullable UIImage*)loadImageByURL:(nonnull NSString*)url;
- (nullable UIFont*)loadFontByFamilyName:(nonnull NSString*)family
                                  Weight:(int)weight
                                   Style:(int)style;
- (nullable id<IMarkdownPlatformViewHandle>)loadInlineView:
    (nonnull NSString*)idSelector;

@optional
- (ServalMarkdownImagePlaceholder)measureImageByURL:(NSString*)url
                                        desireWidth:(CGFloat)desireWidth
                                       desireHeight:(CGFloat)desireHeight
                                           maxWidth:(CGFloat)maxWidth
                                          maxHeight:(CGFloat)maxHeight;
- (ServalMarkdownInlineViewPlaceholder)
    measureInlineView:(NSString*)idSelector
              byWidth:(CGFloat)width
            widthMode:(ServalMarkdownLayoutMode)widthMode
               height:(CGFloat)height
           heightMode:(ServalMarkdownLayoutMode)heightMode;
- (ServalMarkdownFormulaPlaceholder)measureFormula:(NSString*)formula
                                          fontSize:(CGFloat)fontSize
                                          maxWidth:(CGFloat)maxWidth
                                       displayMode:(BOOL)displayMode;
// Return a ready formula during layout, or nil to display its literal source.
- (nullable id<IMarkdownFormula>)loadFormula:(NSString*)formula
                                    fontSize:(CGFloat)fontSize
                                       color:(uint32_t)color
                                    maxWidth:(CGFloat)maxWidth
                                 displayMode:(BOOL)displayMode;
// Called during layout, which may run off the main thread.
// Return YES if the image needs an animated image view.
- (BOOL)isAnimatedImage:(nonnull UIImage*)image;
// Called on the main thread when preparing to draw an animated image.
// Return a distinct image view for each call using the already loaded image.
- (nullable UIImageView*)loadAnimatedImage:(nonnull UIImage*)image;
@end

NS_ASSUME_NONNULL_END

#endif  // THIRD_PARTY_MARKDOWN_IOS_I_RESOURCE_DELEGATE_H_
