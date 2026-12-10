// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_H_

#include <algorithm>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

#include "markdown/element/markdown_document.h"
#include "markdown/element/markdown_page.h"
#include "markdown/utils/markdown_marco.h"
#include "markdown/utils/markdown_textlayout_headers.h"

namespace serval::markdown {
class MarkdownContext;
class MarkdownTable;
class MarkdownTableRegion;
// Vertical extent reached by the viewport, including the preload margin.
struct DrawableLoadWindow {
  float top = std::numeric_limits<float>::infinity();
  float bottom = -std::numeric_limits<float>::infinity();

  bool Include(RectF rect, float margin) {
    if (rect.GetWidth() <= 0 || rect.GetHeight() <= 0)
      return false;
    const float new_top = rect.GetTop() - margin;
    const float new_bottom = rect.GetBottom() + margin;
    if (new_top >= top && new_bottom <= bottom)
      return false;
    top = std::min(top, new_top);
    bottom = std::max(bottom, new_bottom);
    return true;
  }
  bool Intersects(float region_top, float region_bottom) const {
    return region_bottom >= top && region_top <= bottom;
  }
};

class L_EXPORT MarkdownLayout {
 public:
  explicit MarkdownLayout(MarkdownDocument* document);
  void SetPaddings(Paddings paddings);
  void SetDrawableLoadWindow(std::optional<DrawableLoadWindow> window) {
    drawable_window_ = window;
  }
  std::pair<float, float> Layout(float width, float height, int text_max_lines);

  static std::pair<float, float> MeasureParagraph(MarkdownContext* context,
                                                  tttext::Paragraph* paragraph,
                                                  float width, float height,
                                                  int max_lines);

 private:
  void Layout(const std::shared_ptr<MarkdownElement>& paragraph, int max_lines,
              bool last);
  std::unique_ptr<MarkdownPageRegion> LayoutRegionWithDrawables(
      MarkdownElement& element, RectF available, float top, float bottom_inset,
      int max_lines, bool last);
  std::unique_ptr<MarkdownPageRegion> LayoutElement(MarkdownElement& element,
                                                    RectF available,
                                                    int max_lines, bool last);
  void ForceAppendEllipsis(MarkdownPageRegion* region);
  std::unique_ptr<MarkdownTableRegion> LayoutTable(
      MarkdownContext* context, MarkdownTable* table, float width, float height,
      float min_width, float delegate_width, int max_lines,
      MarkdownTextOverflow overflow, bool* full_filled);
  std::unique_ptr<tttext::LayoutRegion> LayoutParagraph(
      MarkdownContext* context, tttext::Paragraph* paragraph, float width,
      tttext::LayoutMode width_mode, float height, int max_lines,
      MarkdownTextOverflow overflow, bool* full_filled, bool last);

 private:
  std::optional<DrawableLoadWindow> drawable_window_;
  Paddings paddings_{};
  float max_width_{0};
  float max_height_{0};
  float current_layout_bottom_{0};
  float current_margin_bottom_{0};
  MarkdownDocument* document_{nullptr};
  MarkdownContext* context_{nullptr};
  std::shared_ptr<MarkdownPage> page_{nullptr};
  tttext::TTTextContext text_context_{};
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_H_
