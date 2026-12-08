// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_PAGE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_PAGE_H_

#include <memory>
#include <utility>
#include <vector>

#include "markdown/element/markdown_attachments.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/element/markdown_region.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_marco.h"
#include "markdown/utils/markdown_textlayout_headers.h"
namespace serval::markdown {
struct ScrollState {
  uint32_t index_;
  MarkdownElementType type_;
  float scroll_offset_;
};
class L_EXPORT MarkdownPage {
 public:
  MarkdownPage() = default;
  void SetElements(
      const std::vector<std::shared_ptr<MarkdownElement>>& elements) {
    elements_ = elements;
  }
  float GetLayoutHeight() const { return layout_height_; }
  float GetLayoutWidth() const { return layout_width_; }
  float GetMaxWidth() const { return max_width_; }
  float GetMaxHeight() const { return max_height_; }
  int GetLineCount() const { return line_count_; }
  bool FullFilled() const { return full_filled_; }
  void SetCustomTypewriterCursor(
      std::shared_ptr<MarkdownDrawable> custom_typewriter_cursor) {
    custom_typewriter_cursor_ = std::move(custom_typewriter_cursor);
  }
  std::shared_ptr<MarkdownDrawable> GetCustomTypewriterCursor() const {
    return custom_typewriter_cursor_;
  }
  const MarkdownPageBlockRegion& GetRoot() const { return root_; }
  MarkdownPageRegion* GetRegion(uint32_t index) const {
    if (index >= regions_.size())
      return nullptr;
    return regions_[index];
  }
  RectF GetRegionRect(uint32_t index) const {
    if (index >= regions_.size())
      return RectF::MakeEmpty();
    auto* region = regions_[index];
    auto rect = region->border_ ? region->border_->rect_ : region->rect_;
    if (region->list_marker_)
      rect.Union(region->list_marker_->rect_);
    return rect;
  }
  uint32_t GetRegionCount() const {
    return static_cast<uint32_t>(regions_.size());
  }
  MarkdownBlockBorder* GetExtraBorder(uint32_t index) const {
    if (index >= block_borders_.size())
      return nullptr;
    return block_borders_[index];
  }
  uint32_t GetExtraBorderCount() const {
    return static_cast<uint32_t>(block_borders_.size());
  }

  void ClearAttachments() { attachments_.clear(); }
  void AddTextAttachments(
      std::vector<std::unique_ptr<MarkdownTextAttachment>> attachment) {
    for (auto& value : attachment) {
      attachments_.emplace_back(std::move(value));
    }
  }
  const std::vector<std::unique_ptr<MarkdownTextAttachment>>&
  GetTextAttachments() const {
    return attachments_;
  }
  void SetBorderAttachments(
      std::vector<std::unique_ptr<MarkdownTextAttachment>>&& attachments) {
    border_attachments_ = std::move(attachments);
  }
  const std::vector<std::unique_ptr<MarkdownTextAttachment>>&
  GetBorderAttachments() const {
    return border_attachments_;
  }
  std::vector<ScrollState> GetScrollState() const;
  void ApplyScrollState(const std::vector<ScrollState>& states);
  void AddRegion(std::unique_ptr<MarkdownPageRegion> region);

 private:
  std::vector<std::shared_ptr<MarkdownElement>> elements_;
  void IndexRegion(MarkdownPageRegion& region, PointF origin);
  MarkdownPageBlockRegion root_;
  std::vector<MarkdownPageRegion*> regions_;
  std::vector<std::unique_ptr<MarkdownTextAttachment>> attachments_;
  std::vector<std::unique_ptr<MarkdownTextAttachment>> border_attachments_;
  int line_count_{0};
  bool full_filled_{false};
  float layout_width_{};
  float layout_height_{};
  float max_width_{};
  float max_height_{};
  std::shared_ptr<MarkdownDrawable> custom_typewriter_cursor_{nullptr};
  std::vector<MarkdownBlockBorder*> block_borders_;
  friend class MarkdownLayout;
  friend class MarkdownDrawer;
  friend class MarkdownParser;
  friend class MarkdownSelection;
  friend class MarkdownDocument;
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_PAGE_H_
