// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_UTILS_MARKDOWN_PLATFORM_H_
#define MARKDOWN_INCLUDE_MARKDOWN_UTILS_MARKDOWN_PLATFORM_H_
#include "markdown/utils/markdown_textlayout_headers.h"
namespace serval::markdown {
class MarkdownCanvasExtend;
class MarkdownPlatform {
 public:
  virtual ~MarkdownPlatform() = default;
  virtual MarkdownTextEngine GetTextLayout() = 0;
  static float GetMdLayoutRegionWidth(const MarkdownTextRegion* region) {
    return region ? region->Width() : 0;
  }
  static float GetMdLayoutRegionHeight(const MarkdownTextRegion* region) {
    return region ? region->Height() : 0;
  }
  virtual MarkdownCanvasExtend* GetMarkdownCanvasExtend(
      MarkdownCanvas* /*canvas*/) {
    return nullptr;
  }
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_UTILS_MARKDOWN_PLATFORM_H_
