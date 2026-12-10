// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_IOS_SERVAL_MARKDOWN_PROPS_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_IOS_SERVAL_MARKDOWN_PROPS_H_

#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSUInteger, ServalMarkdownProps) {
  kServalMarkdownPropsAnimationType,
  kServalMarkdownPropsAnimationVelocity,
  kServalMarkdownPropsTextMaxline,
  kServalMarkdownPropsContentComplete,
  kServalMarkdownPropsTypewriterDynamicHeight,
  kServalMarkdownPropsInitialAnimationStep,
  kServalMarkdownPropsMarkdownMaxHeight,
  kServalMarkdownPropsContentRangeStart,
  kServalMarkdownPropsContentRangeEnd,
  kServalMarkdownPropsExposureTags,
  kServalMarkdownPropsAnimationFrameRate,
  kServalMarkdownPropsTypewriterHeightTransitionDuration,
  kServalMarkdownPropsAllowBreakAroundPunctuation,
  kServalMarkdownPropsEnableTextSelection,
  kServalMarkdownPropsSelectionHighlightColor,
  kServalMarkdownPropsSelectionHandleColor,
  kServalMarkdownPropsSelectionHandleSize,
  kServalMarkdownPropsSelectionHandleTouchMargin,
  kServalMarkdownPropsMarkdownEffect,
  kServalMarkdownPropsTextMarkAttachments,
  kServalMarkdownPropsTypewriterHeightTransitionPrefetch,
  kServalMarkdownPropsEnableSyntaxCompletion,
  kServalMarkdownPropsEnableDrawableLazyLoad,
  kServalMarkdownPropsDrawablePreloadMargin,
};

typedef NS_ENUM(NSUInteger, ServalMarkdownTextOverflow) {
  kServalMarkdownTextOverflowClip = 0,
  kServalMarkdownTextOverflowEllipsis = 1,
};

typedef NS_ENUM(NSUInteger, ServalMarkdownSelectionHandleType) {
  kServalMarkdownSelectionHandleTypeLeft = 0,
  kServalMarkdownSelectionHandleTypeRight = 1,
};

typedef NS_ENUM(NSUInteger, ServalMarkdownSelectionState) {
  kServalMarkdownSelectionStateEnter = 0,
  kServalMarkdownSelectionStateMove = 1,
  kServalMarkdownSelectionStateStop = 2,
  kServalMarkdownSelectionStateExit = 3,
};

typedef NS_ENUM(NSUInteger, ServalMarkdownLayoutMode) {
  kServalMarkdownLayoutModeIndefinite,
  kServalMarkdownLayoutModeDefinite,
  kServalMarkdownLayoutModeAtMost,
};

typedef NS_ENUM(NSUInteger, ServalMarkdownVerticalAlign) {
  kServalMarkdownVerticalAlignTop = 0,
  kServalMarkdownVerticalAlignCenter = 1,
  kServalMarkdownVerticalAlignBaseline = 2,
  kServalMarkdownVerticalAlignBottom = 3,
  kServalMarkdownVerticalAlignLength = 4,
  kServalMarkdownVerticalAlignTextTop = 5,
  kServalMarkdownVerticalAlignMiddle = kServalMarkdownVerticalAlignCenter,
  kServalMarkdownVerticalAlignTextBottom = 6,
};

typedef NS_ENUM(NSUInteger, ServalMarkdownPanGestureDirection) {
  kServalMarkdownPanGestureDirectionAll = 0,
  kServalMarkdownPanGestureDirectionHorizontal = 1,
  kServalMarkdownPanGestureDirectionVertical = 2,
};

typedef enum : NSUInteger {
  kServalMarkdownAnimationTypeNone,
  kServalMarkdownAnimationTypeTypewriter,
  kServalMarkdownAnimationTypeLineExpand,
} ServalMarkdownAnimationType;

typedef NS_ENUM(NSUInteger, ServalMarkdownIndexType) {
  kServalMarkdownIndexTypeChar = 0,
  kServalMarkdownIndexTypeSource = 1,
};

typedef NS_ENUM(NSUInteger, ServalMarkdownCharRangeType) {
  kServalMarkdownCharRangeTypeChar = 0,
  kServalMarkdownCharRangeTypeWord = 1,
  kServalMarkdownCharRangeTypeSentence = 2,
  kServalMarkdownCharRangeTypeParagraph = 3,
};

NS_ASSUME_NONNULL_END

#endif  //MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_IOS_SERVAL_MARKDOWN_PROPS_H_
