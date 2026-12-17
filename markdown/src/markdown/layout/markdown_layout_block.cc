// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_block.h"

#include <algorithm>

#include "markdown/layout/markdown_layout_paragraph.h"
#include "markdown/render/markdown_render_tree.h"

namespace serval::markdown {
namespace {

float CollapseSiblingMargins(float bottom, float top) {
  return std::max({bottom, top, 0.f}) + std::min({bottom, top, 0.f});
}

float RemainingSpace(float available, float used) {
  // Negative margins cannot reopen an exhausted dimension.
  return available > 0 ? std::max(0.f, available - used) : 0.f;
}

}  // namespace

void LayoutBlock::ClearLayout() {
  if (dirty_) {
    return;
  }
  origin_ = {};
  box_ = {};
  dirty_ = true;
  for (auto* child = GetFirstChild(); child && !child->IsInline();
       child = child->GetNext()) {
    static_cast<LayoutBlock*>(child)->ClearLayout();
  }
}

LayoutContent LayoutBlock::MeasureContent(const LayoutConstraints&) {
  return {.layout_children_ = HasContent()};
}

void LayoutBlock::Align(PointF document_origin) {
  const auto* parent = static_cast<const LayoutBlock*>(GetParent());
  const auto parent_origin = parent ? parent->GetOrigin() : document_origin;
  const auto& border = box_.border_rect_;
  origin_ = parent_origin + PointF{border.GetLeft(), border.GetTop()};
  AlignContent(document_origin);
}

void LayoutBlock::AlignContent(PointF document_origin) {
  // Child border boxes already include their parent's insets and list column.
  for (auto* node = GetFirstChild(); node; node = node->GetNext()) {
    auto& child = *static_cast<LayoutBlock*>(node);
    if (child.box_.placed_) {
      child.Align(document_origin);
    }
  }
}

void LayoutBlock::ApplyRenderStyle(RenderBlock& block) const {
  block.border_width_ = box_style_.border_width_;
  block.border_overlay_ = GetType() == LayoutNodeType::kTableRow ||
                          GetType() == LayoutNodeType::kTableCell;
  block.border_color_ = box_style_.border_color_;
  block.border_radius_ = box_style_.border_radius_;
  block.background_color_ = background_color_;
  block.background_drawable_ = background_drawable_;
  block.content_width_ = box_.scroll_width_;
  block.scroll_x_ =
      scroll_x_ && block.content_width_ > block.viewport_rect_.GetWidth();
}

bool LayoutBlock::HasBoxDecoration() const {
  const auto& border = box_style_.border_width_;
  return background_color_ || background_drawable_ || border.top_ ||
         border.right_ || border.bottom_ || border.left_;
}

bool LayoutBlock::NeedsRenderBlock() const {
  // Transparent boxes still clip their children to rounded corners.
  return scroll_x_ || box_style_.border_radius_ > 0 || HasBoxDecoration();
}

RenderBlock* LayoutBlock::AppendRenderNode(MarkdownRenderTree& tree,
                                           RenderBlock& parent,
                                           PointF& offset) const {
  auto rect = box_.border_rect_;
  if (!NeedsRenderBlock()) {
    offset.Translate(rect.GetLeft(), rect.GetTop());
    return &parent;
  }
  rect.Offset(offset.x_, offset.y_);
  offset = {};
  return tree.AppendChild<RenderBlock>(&parent, rect, *this);
}

LayoutEdges LayoutBlock::ContentInsets() const {
  const auto& padding = box_style_.padding_;
  const auto& border = box_style_.border_width_;
  return {padding.top_ + border.top_, padding.right_ + border.right_,
          padding.bottom_ + border.bottom_, padding.left_ + border.left_};
}

bool LayoutBlock::IsGroup() const {
  return GetType() == LayoutNodeType::kBlock ||
         GetType() == LayoutNodeType::kListItem ||
         GetType() == LayoutNodeType::kTableCell ||
         GetType() == LayoutNodeType::kQuote;
}

void LayoutBlock::LayoutChildren(LayoutContent& content,
                                 const LayoutConstraints& limits,
                                 const LayoutEdges& insets) {
  float margin_bottom = 0;
  float space_after = 0;
  for (auto* node = GetFirstChild(); node && !content.overflow_;
       node = node->GetNext()) {
    auto& child = *static_cast<LayoutBlock*>(node);
    const auto& margin = child.box_style_.margin_;
    const float gap =
        space_after + CollapseSiblingMargins(margin_bottom, margin.top_);
    auto remaining = limits;
    remaining.height_ = RemainingSpace(limits.height_ - content.height_, gap);
    if (remaining.remaining_lines_ > 0) {
      remaining.remaining_lines_ -= content.line_count_;
    }
    if (remaining.height_ <= 0 || remaining.remaining_lines_ == 0) {
      content.overflow_ = true;
      break;
    }

    const float top = content.height_ + gap;
    const auto result = child.LayoutSubtree(
        remaining, box_.char_range_.start_ + content.char_count_);
    auto& box = child.box_;
    content.overflow_ = box.overflow_;
    if (box.placed_) {
      content.char_count_ += result.char_count_;
      if (result.last_text_overflow_) {
        content.last_text_overflow_ = result.last_text_overflow_;
      }
      content.truncation_target_ = result.truncation_target_;
      content.has_block_view_ |= box.has_block_view_;
      auto& rect = box.border_rect_;
      rect.OffsetTo(insets.left_ + margin.left_, insets.top_ + top);
      // Negative margins can reduce the height of a nonempty group to zero.
      box_.placed_ = true;
      content.width_ = std::max(content.width_,
                                margin.left_ + rect.GetWidth() + margin.right_);
      content.line_count_ += box.line_count_;
    } else if (box.overflow_ || !child.IsGroup()) {
      continue;
    }

    // An empty group separates its neighbors even without a render box.
    content.height_ = top + box.border_rect_.GetHeight();
    margin_bottom = margin.bottom_;
    space_after = child.space_after_;
  }
  // The document stops at its last visible block.
  if (GetSyntaxType() != MarkdownSyntaxType::kSource) {
    content.height_ += margin_bottom;
  }
}

LayoutContent LayoutBlock::LayoutSubtree(LayoutConstraints limits,
                                         int32_t char_start) {
  dirty_ = false;
  box_.char_range_ = {char_start, char_start};
  const auto insets = ContentInsets();
  const auto& margin = box_style_.margin_;
  const float horizontal = insets.left_ + insets.right_;
  const float vertical = insets.top_ + insets.bottom_;
  limits.width_ =
      RemainingSpace(limits.width_, margin.left_ + margin.right_ + horizontal);
  // A cell's max width limits its column request. All rows use the same grid.
  if (box_style_.max_width_ > 0 && GetType() != LayoutNodeType::kTableCell) {
    limits.width_ = std::min(limits.width_, box_style_.max_width_);
  }
  const float border_limit = limits.height_;
  limits.height_ -= vertical;
  LayoutContent content;
  if (limits.width_ <= 0 || limits.height_ <= 0 ||
      limits.remaining_lines_ == 0) {
    content.overflow_ = !IsGroup() || HasContent();
  } else {
    content = MeasureContent(limits);
  }
  if (content.layout_children_) {
    LayoutChildren(content, limits, insets);
  }

  const float height = vertical + std::max(0.f, content.height_);
  box_.overflow_ = content.overflow_ || height > border_limit;
  if (limits.remaining_lines_ >= 0 &&
      content.line_count_ > limits.remaining_lines_) {
    content.line_count_ = limits.remaining_lines_;
    box_.overflow_ = true;
  }
  // Discard padding around rejected content.
  box_.placed_ =
      box_.placed_ || GetSyntaxType() == MarkdownSyntaxType::kSource ||
      content.height_ > 0 || content.line_count_ > 0 ||
      (vertical > 0 && !box_.overflow_ && GetType() != LayoutNodeType::kTable);
  if (!box_.placed_) {
    return {};
  }

  if (box_.overflow_) {
    box_.text_overflow_ = content.last_text_overflow_;
  }
  box_.has_block_view_ = content.has_block_view_;
  if (content.has_block_view_ &&
      GetSyntaxType() == MarkdownSyntaxType::kSource) {
    content.width_ = limits.width_;
  }
  content.width_ = std::max(content.width_, box_style_.min_width_);
  if (!scroll_x_ || box_style_.max_width_ > 0) {
    content.width_ = std::min(
        content.width_, scroll_x_ ? box_style_.max_width_ : limits.width_);
  }
  box_.margin_ = margin;
  box_.space_after_ = space_after_;
  const float viewport = FitsContentWidth()
                             ? std::min(content.width_, limits.width_)
                             : limits.width_;
  box_.border_rect_ =
      RectF::MakeWH(viewport + horizontal, std::min(height, border_limit));
  box_.content_rect_ = {
      insets.left_, insets.top_, content.width_,
      std::max(0.f, box_.border_rect_.GetHeight() - vertical)};
  box_.scroll_width_ = std::max(viewport, content.width_) + horizontal;
  box_.line_count_ = content.line_count_;
  box_.char_range_.end_ += content.char_count_;
  return content;
}

const LayoutBox& LayoutBlock::Layout(const LayoutConstraints& constraints) {
  ClearLayout();
  auto available = constraints;
  available.height_ =
      RemainingSpace(constraints.height_, box_style_.margin_.top_);
  const auto content = LayoutSubtree(available, 0);
  if (box_.overflow_ && content.truncation_target_) {
    AppendTruncation(*content.truncation_target_, constraints);
  }
  box_.border_rect_.OffsetTo(box_.margin_.left_, box_.margin_.top_);

  // A directly laid-out subtree must remain reachable from the root.
  for (auto* parent = GetParent(); parent; parent = parent->GetParent()) {
    auto* ancestor = static_cast<LayoutBlock*>(parent);
    if (!ancestor->dirty_) {
      break;
    }
    ancestor->dirty_ = false;
  }
  return box_;
}

bool LayoutBlock::FitsContentWidth() const {
  // Borders and backgrounds span the available width independently of text.
  return GetType() == LayoutNodeType::kTable ||
         ((GetType() == LayoutNodeType::kParagraph ||
           GetType() == LayoutNodeType::kBlock) &&
          !NeedsRenderBlock());
}

void LayoutBlock::AppendTruncation(LayoutParagraph& paragraph,
                                   const LayoutConstraints& limits) {
  const auto result = paragraph.AppendTruncation(limits);
  const auto end = paragraph.GetCharRange().start_ + result.char_count_;
  // Only the last branch can lose characters or grow to fit the ellipsis.
  float width = result.width_;
  LayoutBlock* block = &paragraph;
  while (true) {
    auto& box = block->box_;
    box.char_range_.end_ = end;
    if (width > box.content_rect_.GetWidth()) {
      box.content_rect_.SetWidth(width);
      const float outer = width + block->HorizontalInsets();
      box.scroll_width_ = std::max(box.scroll_width_, outer);
      if (block->FitsContentWidth()) {
        box.border_rect_.SetWidth(outer);
      }
    }
    if (block == this) {
      break;
    }
    block = static_cast<LayoutBlock*>(block->GetParent());
    width = box.border_rect_.GetRight() + box.margin_.right_ -
            block->box_.content_rect_.GetLeft();
  }
}

}  // namespace serval::markdown
