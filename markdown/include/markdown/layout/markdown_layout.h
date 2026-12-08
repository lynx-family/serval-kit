// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_H_

#include <memory>
#include <utility>

#include "markdown/element/markdown_document.h"
#include "markdown/element/markdown_page.h"
#include "markdown/element/markdown_pending_drawable.h"
#include "markdown/utils/markdown_marco.h"
#include "markdown/utils/markdown_textlayout_headers.h"

namespace serval::markdown {
class MarkdownContext;
class MarkdownTable;
class MarkdownTableRegion;
class L_EXPORT MarkdownLayout {
 public:
  explicit MarkdownLayout(MarkdownDocument* document);
  void SetPaddings(Paddings paddings);
  std::pair<float, float> Layout(float width, float height, int text_max_lines);

  static std::pair<float, float> MeasureParagraph(MarkdownContext* context,
                                                  tttext::Paragraph* paragraph,
                                                  float width, float height,
                                                  int max_lines);

 private:
  void Layout(const std::shared_ptr<MarkdownElement>& paragraph, int max_lines,
              bool last);
  std::unique_ptr<MarkdownPageRegion> LayoutElement(
      MarkdownElement& paragraph, int max_lines, float max_width,
      float max_height, float region_left, float region_top, bool last);
  friend class MarkdownRunPlaceholder;
  static std::shared_ptr<MarkdownDrawable> LoadDrawable(
      MarkdownDocument* document, MarkdownParagraphElement& element,
      const MarkdownDrawableRequest& request, float width, float height);
  static std::shared_ptr<MarkdownDrawable> LoadImage(
      MarkdownDocument* document, const MarkdownElement& element,
      const MarkdownImageRequest& request, float layout_width,
      float layout_height);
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
