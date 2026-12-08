// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_REGION_H_
#define MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_REGION_H_
#include <memory>
#include <optional>
#include <vector>

#include "markdown/element/markdown_element.h"
#include "markdown/element/markdown_paragraph.h"

namespace serval::markdown {
struct MarkdownPageRegionBorder {
  RectF rect_;
  MarkdownBorderStylePart border_style_;
  MarkdownBorder border_;
  std::optional<MarkdownLineStylePart> quote_line_;
};
using MarkdownBlockBorder = MarkdownPageRegionBorder;
class MarkdownPageParagraphRegion;
class MarkdownPageRegion {
 public:
  MarkdownPageRegion() = default;
  virtual ~MarkdownPageRegion() = default;

 public:
  // Layout records the offset within the parent. Align publishes the page rect.
  PointF offset_{};
  RectF rect_;
  std::unique_ptr<MarkdownPageRegionBorder> border_;
  void SetBorder(MarkdownBorder border, const RectF& bounds) {
    border_ =
        std::make_unique<MarkdownPageRegionBorder>(MarkdownPageRegionBorder{
            bounds, element_->GetBorderStyle(), border, {}});
  }
  virtual bool IsBlock() const { return false; }
  void SetOffsetFrom(const RectF& parent) {
    offset_ = {rect_.GetLeft() - parent.GetLeft(),
               rect_.GetTop() - parent.GetTop()};
  }
  PointF Align(PointF origin) {
    origin += offset_;
    const float dx = origin.x_ - rect_.GetLeft(),
                dy = origin.y_ - rect_.GetTop();
    rect_.OffsetTo(origin.x_, origin.y_);
    if (border_)
      border_->rect_.Offset(dx, dy);
    if (scroll_x_)
      scroll_x_view_rect_.Offset(dx, dy);
    return origin;
  }

  RectF GetContentRect() const;
  uint32_t GetCharStart() const;
  uint32_t GetCharEnd() const {
    return element_->GetCharStart() + element_->GetCharCount();
  }
  // A marker and the first body paragraph share a visual line and a platform region.
  MarkdownPageParagraphRegion* list_marker_{nullptr};
  bool in_list_item_{false};
  bool scroll_x_{false};
  float scroll_x_offset_{0};
  RectF scroll_x_view_rect_;

  std::shared_ptr<MarkdownElement> element_;
};

class MarkdownPageParagraphRegion : public MarkdownPageRegion {
 public:
  ~MarkdownPageParagraphRegion() override = default;

 public:
  std::unique_ptr<tttext::LayoutRegion> region_{nullptr};
};

inline RectF MarkdownPageRegion::GetContentRect() const {
  auto rect = rect_;
  if (list_marker_)
    rect.Union(list_marker_->rect_);
  return rect;
}

inline uint32_t MarkdownPageRegion::GetCharStart() const {
  return list_marker_ ? list_marker_->element_->GetCharStart()
                      : element_->GetCharStart();
}

class MarkdownPageBlockRegion : public MarkdownPageRegion {
 public:
  ~MarkdownPageBlockRegion() override = default;

 public:
  bool IsBlock() const override { return true; }
  PointF content_offset_{};
  std::vector<std::unique_ptr<MarkdownPageRegion>> children_;
  // A list item owns its marker separately from its body children.
  std::unique_ptr<MarkdownPageParagraphRegion> marker_;
  bool standalone_marker_{false};
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_REGION_H_
