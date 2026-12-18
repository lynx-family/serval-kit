// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_list_item.h"

#include <algorithm>
#include <utility>

#include "markdown/element/markdown_run_delegates.h"
#include "markdown/layout/markdown_layout_paragraph.h"
#include "markdown/render/markdown_render_block.h"

namespace serval::markdown {
namespace {

// The first line's origin includes all intervening block and paragraph insets.
const tttext::TextLine* FindFirstLine(const LayoutNode* node, float& top) {
  for (; node; node = node->GetNext()) {
    const auto& block = *static_cast<const LayoutBlock*>(node);
    if (block.IsDirty()) {
      break;
    }
    const auto& box = block.GetLayoutBox();
    if (!box.line_count_) {
      continue;
    }
    if (node->GetType() == LayoutNodeType::kParagraph) {
      top += box.border_rect_.GetTop() + box.content_rect_.GetTop();
      return static_cast<const LayoutParagraph*>(node)->GetFirstLine();
    }
    if (auto* line = FindFirstLine(node->GetFirstChild(), top)) {
      top += box.border_rect_.GetTop();
      return line;
    }
  }
  return nullptr;
}

}  // namespace

float LayoutListMarker::GetTopOnLine(const tttext::TextLine& line,
                                     const MeasureResult& size) const {
  const float height = size.height_;
  switch (align_) {
    case MarkdownVerticalAlign::kTop:
      return line.GetLineTop();
    case MarkdownVerticalAlign::kBottom:
      return line.GetLineBottom() - height;
    case MarkdownVerticalAlign::kTextTop:
      return line.GetLineTop() + line.GetContentTop();
    case MarkdownVerticalAlign::kTextBottom:
      return line.GetLineTop() + line.GetContentBottom() - height;
    case MarkdownVerticalAlign::kCenter:
      return line.GetLineTop() + (line.GetLineHeight() - height) / 2;
    default:
      return line.GetLineBaseLine() - size.baseline_;
  }
}

LayoutListMarker::LayoutListMarker(Ordered ordered)
    : content_(std::move(ordered)) {}

LayoutListMarker::LayoutListMarker(MarkdownUnorderedListMarkerStyle bullet)
    : content_(bullet), align_(bullet.align_.vertical_align_) {
  const auto& block = bullet.block_;
  margin_ = {block.margin_top_, block.margin_right_, block.margin_bottom_,
             block.margin_left_};
  std::get<MarkdownUnorderedListMarkerStyle>(content_).block_ = {};
}

LayoutListMarker::LayoutListMarker(Task task) : content_(task) {
  margin_.right_ = task.style_.margin_right_;
  std::get<Task>(content_).style_.margin_right_ = 0;
}

MeasureResult LayoutListMarker::Measure(MarkdownContext* context) {
  rect_ = {};
  if (auto* ordered = std::get_if<Ordered>(&content_)) {
    drawable_ = MarkdownTextDelegate::FromText(context, ordered->text_,
                                               ordered->style_);
  } else if (auto* task = std::get_if<Task>(&content_)) {
    drawable_ = std::make_shared<MarkdownTaskListMarkerDelegate>(
        task->state_ == MarkdownTaskState::kChecked, task->style_,
        task->font_size_);
  } else {
    const auto& bullet = std::get<MarkdownUnorderedListMarkerStyle>(content_);
    drawable_ = std::make_shared<MarkdownUnorderedListMarkDelegate>(
        bullet.marker_.mark_type_, bullet);
  }
  // A number never wraps into a second line in the marker column.
  return drawable_->Measure({});
}

std::string LayoutListMarker::GetAltText() const {
  if (const auto* ordered = std::get_if<Ordered>(&content_)) {
    return ordered->text_ + " ";
  }
  if (const auto* task = std::get_if<Task>(&content_)) {
    return task->state_ == MarkdownTaskState::kChecked ? "[x] " : "[ ] ";
  }
  return "- ";
}

void LayoutListItem::LayoutChildren(LayoutContent& content,
                                    const LayoutConstraints& limits,
                                    const LayoutEdges& insets) {
  if (!marker_) {
    return LayoutBlock::LayoutChildren(content, limits, insets);
  }
  const auto size = marker_->Measure(limits.context_);
  const auto& margin = marker_->margin_;
  const float advance = margin.left_ + size.width_ + margin.right_;
  const float max_top = limits.height_ - size.height_ - margin.bottom_;
  // Only a marker without a body may use the entire available width.
  const bool fits =
      GetFirstChild() ? advance < limits.width_ : advance <= limits.width_;
  if (!fits || (!hide_marker_ && max_top < margin.top_)) {
    content.overflow_ = true;
    return;
  }

  // Reserve the same width for every child, including wrapped lines.
  auto body_limits = limits;
  body_limits.width_ -= advance;
  auto body_insets = insets;
  bool rtl = write_direction_ == tttext::WriteDirection::kRTL;
  if (!rtl) {
    body_insets.left_ += advance;
  }
  LayoutBlock::LayoutChildren(content, body_limits, body_insets);
  if (content.overflow_ && !box_.placed_) {
    return;
  }

  // Auto direction is known only after shaping. Moving the column needs no
  // second layout because its width is independent of direction.
  float top = 0;
  const auto* line = FindFirstLine(GetFirstChild(), top);
  if (write_direction_ == tttext::WriteDirection::kAuto && line &&
      line->GetParagraph()->GetResolvedWriteDirection() ==
          tttext::WriteDirection::kRTL) {
    rtl = true;
    for (auto* child = GetFirstChild(); child; child = child->GetNext()) {
      auto& block = *static_cast<LayoutBlock*>(child);
      if (block.IsDirty()) {
        break;
      }
      if (block.box_.placed_) {
        block.box_.border_rect_.Offset(-advance, 0);
      }
    }
  }
  content.width_ += advance;
  if (hide_marker_) {
    return;
  }
  // Mirror the gap along with the marker so it always faces the body.
  const float x =
      rtl ? limits.width_ - margin.left_ - size.width_ : margin.left_;
  const float y =
      line ? top - insets.top_ + marker_->GetTopOnLine(*line, size) : 0;
  const float marker_top = std::clamp(y, margin.top_, max_top);
  marker_->rect_ = {insets.left_ + x, insets.top_ + marker_top, size.width_,
                    size.height_};
  content.height_ =
      std::max(content.height_, marker_top + size.height_ + margin.bottom_);
  if (!box_.placed_) {
    // A marker-only item occupies one line. A marker beside text adds none.
    content.line_count_ = 1;
  }
}

bool LayoutListItem::NeedsRenderBlock() const {
  return HasVisibleMarker() || LayoutBlock::NeedsRenderBlock();
}

void LayoutListItem::ApplyRenderStyle(RenderBlock& block) const {
  LayoutBlock::ApplyRenderStyle(block);
  if (HasVisibleMarker()) {
    block.marker_ = std::make_unique<RenderListMarker>();
    block.marker_->rect_ = marker_->rect_;
    block.marker_->drawable_ = marker_->drawable_;
    block.marker_->alt_text_ = marker_->GetAltText();
  }
}

}  // namespace serval::markdown
