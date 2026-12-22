// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
#ifndef MARKDOWN_INCLUDE_MARKDOWN_UTILS_MARKDOWN_TEXT_H_
#define MARKDOWN_INCLUDE_MARKDOWN_UTILS_MARKDOWN_TEXT_H_

#include "markdown/utils/textra_handle.h"
#include "markdown/utils/textra_line_metrics.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "markdown/draw/markdown_capi_canvas.h"
#include "markdown/utils/markdown_definition.h"

namespace serval::markdown {
static_assert(MaxLayoutSize < TEXTRA_LAYOUT_MAX_EXTENT);

using MarkdownTextEngine = std::shared_ptr<textra_text_layout_t>;

inline MarkdownTextEngine CreateNativeMarkdownEngine() {
  textra_text_layout_options_t options{};
  options.struct_size = sizeof(options);
  textra_text_layout_t* layout = nullptr;
  if (textra_text_layout_create(&options, &layout) != TEXTRA_STATUS_OK)
    return {};
  return MarkdownTextEngine(layout, textra_text_layout_destroy);
}
inline serval::text::FontDescriptor NativeMarkdownFont(const void* font) {
  if (!font)
    return nullptr;
  serval::text::FontDescriptor descriptor;
  if (serval::text::CreateHandle(descriptor, textra_font_descriptor_create) !=
      TEXTRA_STATUS_OK)
    return nullptr;
  textra_typeface_options_t options{};
  options.struct_size = sizeof(options);
  options.native_font = font;
  if (textra_font_descriptor_set_typeface(descriptor.get(), &options) !=
      TEXTRA_STATUS_OK)
    return nullptr;
  return descriptor;
}
inline serval::text::ParagraphStyle NewMarkdownParagraphStyle() {
  serval::text::ParagraphStyle style;
  serval::text::CreateHandle(style, textra_paragraph_style_create);
  return style;
}
inline serval::text::ParagraphStyle CopyMarkdownParagraphStyle(
    const textra_paragraph_style_t* source) {
  serval::text::ParagraphStyle style;
  serval::text::CreateHandle(style, textra_paragraph_style_clone, source);
  return style;
}
inline serval::text::Style NewMarkdownTextStyle() {
  serval::text::Style style;
  serval::text::CreateHandle(style, textra_style_create);
  return style;
}
inline serval::text::Style CopyMarkdownTextStyle(const textra_style_t* source) {
  serval::text::Style style;
  serval::text::CreateHandle(style, textra_style_clone, source);
  return style;
}
inline float MarkdownTextSize(const textra_style_t* style) {
  float size = 0;
  textra_style_get_text_size(style, &size);
  return size;
}
inline uint32_t MarkdownTextColor(const textra_style_t* style) {
  uint32_t color = 0;
  textra_style_get_foreground_color(style, &color);
  return color;
}

// Paragraph configuration stays in a host-owned C style until layout starts;
// changing a temporary page limit never rewrites this configuration.
class MarkdownTextParagraph {
 public:
  MarkdownTextParagraph() {
    textra_paragraph_options_t options{};
    options.struct_size = sizeof(options);
    Record(serval::text::CreateHandle(paragraph_, textra_paragraph_create,
                                      &options));
    Record(serval::text::CreateHandle(style_, textra_paragraph_style_create));
  }
  textra_paragraph_t* get() const { return paragraph_.get(); }
  textra_paragraph_style_t* style() const { return style_.get(); }
  textra_status_t status() const { return status_; }
  uint32_t CharCount() const {
    uint32_t count = 0;
    textra_paragraph_get_char_count(get(), &count);
    return count;
  }
  uint32_t RunCount() const {
    uint32_t count = 0;
    textra_paragraph_get_run_count(get(), &count);
    return count;
  }
  void AppendText(const textra_style_t* style, std::string_view text) {
    Record(textra_paragraph_add_text_run(get(), style, text.data(),
                                         static_cast<uint32_t>(text.size())));
  }
  void AppendObject(const textra_style_t* style,
                    std::shared_ptr<MarkdownInlineObject> object,
                    bool ghost = false) {
    auto delegate = BindInlineObject(object);
    if (!delegate) {
      Record(TEXTRA_STATUS_INVALID_STATE);
      return;
    }
    const auto status = ghost ? textra_paragraph_add_ghost_shape_run(
                                    get(), style, delegate.get())
                              : textra_paragraph_add_shape_run(
                                    get(), style, delegate.get(), TEXTRA_FALSE);
    Record(status);
    if (status == TEXTRA_STATUS_OK)
      objects_.push_back(std::move(object));
  }
  textra_status_t ApplyPaint(const textra_style_t* style, uint32_t start,
                             uint32_t count) {
    const textra_text_range_t range{start, start + count};
    return textra_paragraph_apply_style(get(), style, &range);
  }
  void SetStyle(const textra_paragraph_style_t* style) {
    Record(serval::text::CreateHandle(style_, textra_paragraph_style_clone,
                                      style));
  }
  void AllowInlineHeight() {
    float height = 0;
    textra_line_height_rule_t rule = TEXTRA_LINE_HEIGHT_RULE_AUTO;
    textra_bool_t factor = TEXTRA_FALSE;
    if (textra_paragraph_style_get_line_height(style(), &height, &rule,
                                               &factor) == TEXTRA_STATUS_OK &&
        !factor && height > 0)
      Record(textra_paragraph_style_set_line_height(
          style(), height, TEXTRA_LINE_HEIGHT_RULE_AT_LEAST));
  }
  textra_status_t PrepareLayout() {
    // A drawable may lay out child text. Measure outside a C operation so its
    // synchronous nested layout remains legal, then expose stable metrics.
    for (const auto& object : objects_)
      object->Layout();
    if (status_ == TEXTRA_STATUS_OK)
      Record(textra_paragraph_set_paragraph_style(get(), style()));
    return status_;
  }
  textra_status_t Layout(const MarkdownTextEngine& engine,
                         textra_layout_region_t* region,
                         textra_text_context_t* context,
                         textra_layout_flow_t* flow) {
    if (!engine)
      return TEXTRA_STATUS_INVALID_STATE;
    // Keep the previous engine alive until Textra finishes rebinding.
    const auto status =
        textra_text_layout_layout(engine.get(), get(), region, context, flow);
    engine_ = engine;
    return status;
  }
  std::string Text(uint32_t start, uint32_t count) const {
    const textra_text_range_t range{start, start + count};
    uint32_t bytes = 0;
    if (textra_paragraph_copy_text(get(), &range, nullptr, 0, &bytes) !=
        TEXTRA_STATUS_OK)
      return {};
    std::string text(bytes, '\0');
    if (textra_paragraph_copy_text(get(), &range, text.data(), bytes, &bytes) !=
        TEXTRA_STATUS_OK)
      return {};
    return text;
  }

 private:
  void Record(textra_status_t status) {
    if (status_ == TEXTRA_STATUS_OK)
      status_ = status;
  }
  MarkdownTextEngine engine_;
  serval::text::Paragraph paragraph_;
  serval::text::ParagraphStyle style_;
  std::vector<std::shared_ptr<MarkdownInlineObject>> objects_;
  textra_status_t status_ = TEXTRA_STATUS_OK;
};

// The host retains its available dimensions as well as measured C metrics.
// Definite boxes use the available size; at-most boxes use measured content.
using MarkdownLineMetrics = serval::text::LineMetrics;

struct MarkdownTextRegion {
  MarkdownTextEngine engine;
  serval::text::Region handle;
  MarkdownTextParagraph* paragraph =
      nullptr;  // Borrowed from the page element.
  float width = 0;
  float height = 0;
  textra_layout_mode_t width_mode = TEXTRA_LAYOUT_MODE_AT_MOST;
  textra_layout_mode_t height_mode = TEXTRA_LAYOUT_MODE_AT_MOST;
  textra_layout_region_t* get() const { return handle.get(); }
  textra_layout_region_metrics_t Metrics() const {
    textra_layout_region_metrics_t metrics{};
    metrics.struct_size = sizeof(metrics);
    if (handle)
      textra_layout_region_get_metrics(get(), &metrics);
    return metrics;
  }
  MarkdownLineMetrics Line(uint32_t index) const {
    MarkdownLineMetrics line{};
    serval::text::ReadLineMetrics(get(), index, &line);
    return line;
  }
  uint32_t LineCount() const { return Metrics().line_count; }
  bool Empty() const { return LineCount() == 0; }
  float Width() const {
    return width_mode == TEXTRA_LAYOUT_MODE_DEFINITE ? width : Metrics().width;
  }
  float Height() const {
    return height_mode == TEXTRA_LAYOUT_MODE_DEFINITE ? height
                                                      : Metrics().height;
  }
};
// Child captions/references are laid out before binding their parent delegate.
// Drawing callbacks only consume these completed regions.
inline std::unique_ptr<MarkdownTextRegion> LayoutMarkdownText(
    const MarkdownTextEngine& engine, MarkdownTextParagraph* paragraph,
    float width, float height,
    textra_layout_mode_t width_mode = TEXTRA_LAYOUT_MODE_AT_MOST,
    textra_layout_mode_t height_mode = TEXTRA_LAYOUT_MODE_AT_MOST,
    bool last_line_can_overflow = true, bool harmony_force_low_api = false) {
  if (!engine || !paragraph || paragraph->PrepareLayout() != TEXTRA_STATUS_OK)
    return nullptr;
  auto region = std::make_unique<MarkdownTextRegion>();
  region->engine = engine;
  region->paragraph = paragraph;
  region->width = std::clamp(width, 0.f, MaxLayoutSize);
  region->height = std::clamp(height, 0.f, MaxLayoutSize);
  region->width_mode = width_mode;
  region->height_mode = height_mode;
  textra_layout_region_options_t options{};
  options.struct_size = sizeof(options);
  options.width = region->width;
  options.height = region->height;
  options.width_mode = width_mode;
  options.height_mode = height_mode;
  if (serval::text::CreateHandle(region->handle, textra_layout_region_create,
                                 &options) != TEXTRA_STATUS_OK)
    return nullptr;
  serval::text::Context context;
  if (serval::text::CreateHandle(context, textra_text_context_create) !=
      TEXTRA_STATUS_OK)
    return nullptr;
  textra_text_context_set_feature(context.get(),
                                  TEXTRA_FEATURE_LAST_LINE_CAN_OVERFLOW,
                                  last_line_can_overflow);
  if (harmony_force_low_api)
    textra_text_context_set_feature(context.get(),
                                    TEXTRA_FEATURE_HARMONY_SHAPER_FORCE_LOW_API,
                                    TEXTRA_TRUE);
  textra_layout_flow_t flow = TEXTRA_LAYOUT_FLOW_NORMAL;
  if (paragraph->Layout(region->engine, region->get(), context.get(), &flow) !=
      TEXTRA_STATUS_OK)
    return nullptr;
  return region;
}
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_UTILS_MARKDOWN_TEXT_H_
