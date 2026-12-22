// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#import <UIKit/UIKit.h>

#import "markdown/platform/ios/MarkdownPlatformView.h"

#include "markdown/utils/markdown_definition.h"

@interface MarkdownPlatformView () {
  void* _nativePlatformView;
}

@end

@implementation MarkdownPlatformView

- (instancetype)init {
  self = [super init];
  if (self != nil) {
    self.userInteractionEnabled = YES;
  }
  return self;
}

- (instancetype)initWithFrame:(CGRect)frame {
  self = [super initWithFrame:frame];
  if (self != nil) {
    self.userInteractionEnabled = YES;
  }
  return self;
}

- (instancetype)initWithCoder:(NSCoder*)coder {
  self = [super initWithCoder:coder];
  if (self != nil) {
    self.userInteractionEnabled = YES;
  }
  return self;
}

- (void)setNativePlatformView:(void*)platform_view {
  _nativePlatformView = platform_view;
}

- (void*)nativePlatformView {
  return _nativePlatformView;
}

- (void)requestDraw {
  [self setNeedsDisplay];
}

- (ServalMarkdownMeasureResult)
    measureByWidth:(CGFloat)width
         WidthMode:(ServalMarkdownLayoutMode)widthMode
            Height:(CGFloat)height
        HeightMode:(ServalMarkdownLayoutMode)heightMode {
  CGFloat targetWidth = widthMode == kServalMarkdownLayoutModeIndefinite
                            ? serval::markdown::MaxLayoutSize
                            : MIN(width, serval::markdown::MaxLayoutSize);
  CGFloat targetHeight = heightMode == kServalMarkdownLayoutModeIndefinite
                             ? serval::markdown::MaxLayoutSize
                             : MIN(height, serval::markdown::MaxLayoutSize);
  CGSize size = CGSizeMake(targetWidth, targetHeight);
  CGSize fit = [self sizeThatFits:size];
  fit.width = widthMode == kServalMarkdownLayoutModeDefinite
                  ? targetWidth
                  : MIN(fit.width, targetWidth);
  fit.height = heightMode == kServalMarkdownLayoutModeDefinite
                   ? targetHeight
                   : MIN(fit.height, targetHeight);
  return {static_cast<float>(fit.width), static_cast<float>(fit.height),
          static_cast<float>(fit.height)};
}

- (void)align:(CGFloat)left top:(CGFloat)top {
  CGRect newFrame = self.frame;
  newFrame.origin = CGPointMake(left, top);
  self.frame = newFrame;
}

- (void)setVisibility:(BOOL)visible {
  self.hidden = !visible;
}

- (void)setRenderBounds:(CGRect)bounds {
  self.frame = bounds;
}

- (ServalMarkdownVerticalAlign)getVerticalAlign {
  return kServalMarkdownVerticalAlignBaseline;
}

@end
