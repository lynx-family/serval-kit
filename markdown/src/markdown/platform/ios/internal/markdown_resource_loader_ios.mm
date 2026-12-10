// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/platform/ios/internal/markdown_resource_loader_ios.h"

#include "markdown/platform/ios/internal/markdown_run_delegate_ios.h"
#include "markdown/platform/ios/internal/markdown_value_convert.h"

namespace serval::markdown {
namespace {
int32_t ConvertToPlatformFontWeight(MarkdownFontWeight weight) {
  switch (weight) {
    case MarkdownFontWeight::kBold:
      return 700;
    case MarkdownFontWeight::k100:
      return 100;
    case MarkdownFontWeight::k200:
      return 200;
    case MarkdownFontWeight::k300:
      return 300;
    case MarkdownFontWeight::k400:
      return 400;
    case MarkdownFontWeight::k500:
      return 500;
    case MarkdownFontWeight::k600:
      return 600;
    case MarkdownFontWeight::k700:
      return 700;
    case MarkdownFontWeight::k800:
      return 800;
    case MarkdownFontWeight::k900:
      return 900;
    case MarkdownFontWeight::kNormal:
    default:
      return 400;
  }
}
}  // namespace

ImagePlaceholderSpec MarkdownResourceLoaderIOS::MeasureImage(
    const char* src, float desire_width, float desire_height, float max_width,
    float max_height) {
  id<IMarkdownResourceDelegate> delegate = delegate_;
  if (![delegate respondsToSelector:@selector
                 (measureImageByURL:
                        desireWidth:desireHeight:maxWidth:maxHeight:)])
    return {};
  auto result = [delegate measureImageByURL:[NSString stringWithUTF8String:src]
                                desireWidth:desire_width
                               desireHeight:desire_height
                                   maxWidth:max_width
                                  maxHeight:max_height];
  return {{result.width, result.height}, result.lazyable != NO};
}

InlineViewPlaceholderSpec MarkdownResourceLoaderIOS::MeasureInlineView(
    const char* key, float max_width, float max_height) {
  id<IMarkdownResourceDelegate> delegate = delegate_;
  if (![delegate respondsToSelector:@selector
                 (measureInlineView:byWidth:widthMode:height:heightMode:)])
    return {};
  auto result = [delegate
      measureInlineView:[NSString stringWithUTF8String:key]
                byWidth:max_width
              widthMode:kServalMarkdownLayoutModeAtMost
                 height:max_height
             heightMode:(max_height < 0 ? kServalMarkdownLayoutModeIndefinite
                                        : kServalMarkdownLayoutModeAtMost)];
  return {{result.size.width, result.size.height, result.size.baseline},
          MarkdownValueConvert::ConvertVerticalAlign(result.verticalAlign),
          result.verticalAlignLength,
          result.lazyable != NO};
}

DrawablePlaceholderSpec MarkdownResourceLoaderIOS::MeasureFormula(
    const char* formula, float font_size, float max_width, bool display_mode) {
  id<IMarkdownResourceDelegate> delegate = delegate_;
  if (![delegate respondsToSelector:@selector
                 (measureFormula:fontSize:maxWidth:displayMode:)])
    return {};
  auto result = [delegate measureFormula:[NSString stringWithUTF8String:formula]
                                fontSize:font_size
                                maxWidth:max_width
                             displayMode:display_mode];
  return {{result.size.width, result.size.height, result.size.baseline},
          result.lazyable != NO};
}

MarkdownResourceLoaderIOS::~MarkdownResourceLoaderIOS() = default;

std::shared_ptr<MarkdownDrawable> MarkdownResourceLoaderIOS::LoadImage(
    const char* src, float desire_width, float desire_height, float max_width,
    float max_height, float border_radius) {
  if (delegate_ == nil || src == nullptr) {
    return nullptr;
  }
  NSString* url = [NSString stringWithUTF8String:src];
  UIImage* image = [delegate_ loadImageByURL:url];
  if (image == nil) {
    return nullptr;
  }
  if ([delegate_ respondsToSelector:@selector(isAnimatedImage:)] &&
      [delegate_ respondsToSelector:@selector(loadAnimatedImage:)] &&
      [delegate_ isAnimatedImage:image]) {
    return std::make_shared<MarkdownImageRunDelegate>(
        image, delegate_, desire_width, desire_height, max_width, max_height,
        border_radius);
  }
  return std::make_shared<MarkdownImageRunDelegate>(
      image, desire_width, desire_height, max_width, max_height, border_radius);
}

std::shared_ptr<MarkdownDrawable> MarkdownResourceLoaderIOS::LoadFormula(
    const char* formula, float font_size, uint32_t color, float max_width,
    bool display_mode) {
  id<IMarkdownResourceDelegate> delegate = delegate_;
  SEL load = @selector(loadFormula:fontSize:color:maxWidth:displayMode:);
  if (![delegate respondsToSelector:load]) {
    return nullptr;
  }
  NSString* text = [NSString stringWithUTF8String:formula];
  id<IMarkdownFormula> result = [delegate loadFormula:text
                                             fontSize:font_size
                                                color:color
                                             maxWidth:max_width
                                          displayMode:display_mode];
  if (result == nil)
    return nullptr;
  return std::make_shared<MarkdownFormulaRunDelegate>(result);
}

std::shared_ptr<MarkdownDrawable> MarkdownResourceLoaderIOS::LoadInlineView(
    const char* id_selector, float max_width, float max_height) {
  if (delegate_ == nil || id_selector == nullptr) {
    return nullptr;
  }
  id<IMarkdownPlatformViewHandle> handle =
      [delegate_ loadInlineView:[NSString stringWithUTF8String:id_selector]];
  if (handle == nil) {
    return nullptr;
  }
  return std::make_shared<MarkdownInlineViewRunDelegate>(handle);
}

void* MarkdownResourceLoaderIOS::LoadFont(const char* family,
                                          MarkdownFontWeight weight) {
  if (delegate_ == nil || family == nullptr) {
    return nullptr;
  }

  UIFont* font =
      [delegate_ loadFontByFamilyName:[NSString stringWithUTF8String:family]
                               Weight:ConvertToPlatformFontWeight(weight)
                                Style:0];
  if (font == nil) {
    return nullptr;
  }
  if (font_cache_ == nil) {
    font_cache_ = [[NSMutableSet alloc] init];
  }
  [font_cache_ addObject:font];
  return (__bridge void*)font;
}

MarkdownReplacementView MarkdownResourceLoaderIOS::LoadReplacementView(
    void* ud, int32_t id, float max_width, float max_height) {
  return {};
}

}  // namespace serval::markdown
