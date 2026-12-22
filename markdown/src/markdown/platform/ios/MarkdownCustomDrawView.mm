// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#import "markdown/platform/ios/MarkdownCustomDrawView.h"

#include "markdown/element/markdown_drawable.h"
#include "markdown/utils/markdown_textlayout_headers.h"

#include "markdown/platform/ios/internal/markdown_canvas_ios.h"

@interface MarkdownCustomDrawView () {
  serval::markdown::MarkdownDrawable* _drawable;
  NSSet<UIView*>* _gifViews;
}
- (void)alignDrawable:(CGFloat)left top:(CGFloat)top;
- (void)updateGifViews:(NSSet<UIView*>*)gifViews;
@end

@implementation MarkdownCustomDrawView

- (instancetype)init {
  self = [super init];
  _drawable = nullptr;
  self.backgroundColor = [UIColor colorWithWhite:0 alpha:0];
  _gifViews = [NSSet set];
  return self;
}

- (void)attachDrawable:(serval::markdown::MarkdownDrawable*)drawable {
  _drawable = drawable;
  if (drawable == nullptr) {
    [self updateGifViews:[NSSet set]];
  }
}

- (void)updateGifViews:(NSSet<UIView*>*)gifViews {
  for (UIView* gifView in _gifViews) {
    if (![gifViews containsObject:gifView] && gifView.superview == self) {
      [gifView removeFromSuperview];
    }
  }
  _gifViews = gifViews;
}

- (void)layoutSubviews {
  [super layoutSubviews];
  [self alignDrawable:self.frame.origin.x top:self.frame.origin.y];
}

- (void)alignDrawable:(CGFloat)left top:(CGFloat)top {
  if (_drawable != nullptr) {
    _drawable->Align(left, top);
  }
}

- (ServalMarkdownMeasureResult)
    measureByWidth:(CGFloat)width
         WidthMode:(ServalMarkdownLayoutMode)widthMode
            Height:(CGFloat)height
        HeightMode:(ServalMarkdownLayoutMode)heightMode {
  if (_drawable == nullptr) {
    return {0, 0, 0};
  }
  serval::markdown::MeasureSpec spec;
  spec.width_ = width;
  spec.height_ = height;
  spec.width_mode_ = static_cast<textra_layout_mode_t>(widthMode);
  spec.height_mode_ = static_cast<textra_layout_mode_t>(heightMode);
  const auto size = _drawable->Measure(spec);
  return {size.width_, size.height_, size.baseline_};
}

- (void)align:(CGFloat)left top:(CGFloat)top {
  [self alignDrawable:self.frame.origin.x top:self.frame.origin.y];
}

- (CGSize)sizeThatFits:(CGSize)size {
  BOOL hasWidth = size.width > 0 && size.width < CGFLOAT_MAX;
  BOOL hasHeight = size.height > 0 && size.height < CGFLOAT_MAX;
  ServalMarkdownLayoutMode widthMode =
      hasWidth ? kServalMarkdownLayoutModeAtMost
               : kServalMarkdownLayoutModeIndefinite;
  ServalMarkdownLayoutMode heightMode =
      hasHeight ? kServalMarkdownLayoutModeAtMost
                : kServalMarkdownLayoutModeIndefinite;
  CGFloat width = hasWidth ? size.width : serval::markdown::MaxLayoutSize;
  CGFloat height = hasHeight ? size.height : serval::markdown::MaxLayoutSize;
  const auto result = [self measureByWidth:width
                                 WidthMode:widthMode
                                    Height:height
                                HeightMode:heightMode];
  return CGSizeMake(result.width, result.height);
}

- (CGSize)intrinsicContentSize {
  CGSize size = self.bounds.size;
  BOOL hasWidth = size.width > 0 && size.width < CGFLOAT_MAX;
  ServalMarkdownLayoutMode widthMode = hasWidth
                                           ? kServalMarkdownLayoutModeDefinite
                                           : kServalMarkdownLayoutModeAtMost;
  CGFloat width = hasWidth ? size.width : serval::markdown::MaxLayoutSize;
  const auto result = [self measureByWidth:width
                                 WidthMode:widthMode
                                    Height:serval::markdown::MaxLayoutSize
                                HeightMode:kServalMarkdownLayoutModeAtMost];
  return CGSizeMake(result.width, result.height);
}

- (CGSize)
      systemLayoutSizeFittingSize:(CGSize)targetSize
    withHorizontalFittingPriority:(UILayoutPriority)horizontalFittingPriority
          verticalFittingPriority:(UILayoutPriority)verticalFittingPriority {
  BOOL hasWidth = targetSize.width > 0 && targetSize.width < CGFLOAT_MAX;
  BOOL hasHeight = targetSize.height > 0 && targetSize.height < CGFLOAT_MAX;
  ServalMarkdownLayoutMode widthMode =
      (horizontalFittingPriority >= UILayoutPriorityRequired && hasWidth)
          ? kServalMarkdownLayoutModeDefinite
          : (hasWidth ? kServalMarkdownLayoutModeAtMost
                      : kServalMarkdownLayoutModeIndefinite);
  ServalMarkdownLayoutMode heightMode =
      (verticalFittingPriority >= UILayoutPriorityRequired && hasHeight)
          ? kServalMarkdownLayoutModeDefinite
          : (hasHeight ? kServalMarkdownLayoutModeAtMost
                       : kServalMarkdownLayoutModeIndefinite);
  CGFloat width = hasWidth ? targetSize.width : serval::markdown::MaxLayoutSize;
  CGFloat height =
      hasHeight ? targetSize.height : serval::markdown::MaxLayoutSize;
  const auto result = [self measureByWidth:width
                                 WidthMode:widthMode
                                    Height:height
                                HeightMode:heightMode];
  return CGSizeMake(result.width, result.height);
}

- (void)drawRect:(CGRect)rect {
  if (_drawable == nullptr) {
    return;
  }
  CGContextRef context = UIGraphicsGetCurrentContext();
  serval::markdown::MarkdownCanvasIOS canvas(context, self);
  _drawable->Draw(&canvas, 0, 0);
  [self updateGifViews:canvas.GetGifViews()];
}

@end
