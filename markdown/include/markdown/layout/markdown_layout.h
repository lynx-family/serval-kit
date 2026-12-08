// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_H_

#include <algorithm>
#include <memory>
#include <utility>

#include "markdown/element/markdown_document.h"
#include "markdown/element/markdown_page.h"
#include "markdown/element/markdown_pending_drawable.h"
#include "markdown/utils/markdown_marco.h"
#include "markdown/utils/markdown_textlayout_headers.h"

namespace serval::markdown {
class MarkdownContext;
class MarkdownListItem;
class MarkdownTableElement;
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
  struct BlockFlow {
    float bottom;
    // Adjoining margins combine the largest positive and most negative values.
    struct CollapsedMargin {
      void Add(float margin) {
        positive = std::max(positive, margin);
        negative = std::min(negative, margin);
      }
      float Value() const { return positive + negative; }
      float positive{0};
      float negative{0};
    } margin{};
    float paragraph_space{};
    bool has_region{};
  };
  struct BlockBox;
  struct ChildLayout;
  struct ListItemLayout;
  RectF LayoutChildren(const MarkdownBlockElement& block, const RectF& content,
                       BlockFlow& flow, MarkdownPageBlockRegion& output,
                       const ListItemLayout* list = nullptr);
  RectF LayoutListItem(const MarkdownListItem& item, const RectF& content,
                       BlockFlow& flow, MarkdownPageBlockRegion& output);
  ChildLayout LayoutChild(const std::shared_ptr<MarkdownElement>& element,
                          const RectF& parent, BlockFlow& flow,
                          bool standalone_marker = false);
  RectF LayoutBlock(const MarkdownBlockElement& block, const BlockBox& box,
                    BlockFlow& flow, MarkdownPageBlockRegion& output);
  std::unique_ptr<MarkdownPageRegion> LayoutElement(MarkdownElement& element,
                                                    RectF content,
                                                    bool standalone_marker);
  friend class MarkdownRunPlaceholder;
  static std::shared_ptr<MarkdownDrawable> LoadDrawable(
      MarkdownDocument* document, MarkdownParagraphElement& element,
      const MarkdownDrawableRequest& request, float width, float height);
  static std::shared_ptr<MarkdownDrawable> LoadImage(
      MarkdownDocument* document, const MarkdownElement& element,
      const MarkdownImageRequest& request, float layout_width,
      float layout_height);
  void ForceAppendEllipsis(MarkdownPageRegion* region);
  std::unique_ptr<MarkdownPageRegion> LayoutTable(
      const MarkdownTableElement& element, const RectF& content, float width,
      int max_lines);
  std::unique_ptr<tttext::LayoutRegion> LayoutParagraph(
      MarkdownContext* context, tttext::Paragraph* paragraph, float width,
      tttext::LayoutMode width_mode, float height, int max_lines,
      MarkdownTextOverflow overflow, bool* full_filled = nullptr,
      bool last = false);

  Paddings paddings_{};
  int max_lines_{-1};
  ListItemLayout* list_item_{nullptr};
  MarkdownPageRegion* last_leaf_{nullptr};
  float last_leaf_shift_x_{0};
  float LastLeafRight() const {
    return last_leaf_->rect_.GetRight() + last_leaf_shift_x_;
  }
  MarkdownDocument* document_{nullptr};
  MarkdownContext* context_{nullptr};
  std::shared_ptr<MarkdownPage> page_{nullptr};
  tttext::TTTextContext text_context_{};
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_H_
