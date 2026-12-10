// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_HARMONY_HARMONY_RESOURCE_LOADER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_HARMONY_HARMONY_RESOURCE_LOADER_H_
#include <cstdint>
#include <memory>
#include <string>

#include "arkui/native_type.h"
#include "markdown/parser/markdown_resource_loader.h"
#include "native_drawing/drawing_types.h"
namespace serval::markdown {
class MarkdownDrawable;
struct HarmonyReplacementView {
  ArkUI_NodeHandle view_{nullptr};
  std::string alt_text_;
};
class IHarmonyResourceLoader : public MarkdownPlaceholderMeasurer {
 public:
  // Numeric weight (100..900) and style (0 normal, 1 italic), matching the
  // Android/iOS resource contract.
  virtual OH_Drawing_Font* LoadFont(const char* family, int32_t weight,
                                    int32_t style) = 0;
  virtual ArkUI_NodeHandle LoadImageView(const char* src, float desire_width,
                                         float desire_height, float max_width,
                                         float max_height,
                                         float border_radius) = 0;
  virtual ArkUI_NodeHandle LoadInlineView(const char* id, float max_width,
                                          float max_height) = 0;
  virtual HarmonyReplacementView LoadReplacementView(void* ud, int id,
                                                     float max_width,
                                                     float max_height) = 0;
  // Return a ready drawable in physical pixels, or null for literal text.
  virtual std::shared_ptr<MarkdownDrawable> LoadFormula(const char* formula,
                                                        float font_size,
                                                        uint32_t color,
                                                        float max_width,
                                                        bool display_mode) {
    return nullptr;
  }
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_HARMONY_HARMONY_RESOURCE_LOADER_H_
