// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_block.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include "markdown/draw/markdown_canvas.h"
#include "markdown/draw/markdown_path.h"
#include "markdown/element/markdown_context.h"
#include "markdown/layout/markdown_layout_block.h"
#include "markdown/render/markdown_render_paragraph.h"
#include "markdown/style/markdown_style_value.h"

namespace serval::markdown {
namespace {

constexpr float kScrollDecayPerSecond = 5.f;
constexpr float kScrollStopSpeed = 5.f;  // Pixels per second.

float DistanceToInterval(float value, float start, float end) {
  return std::abs(value - std::clamp(value, start, end));
}

float LineInset(const MarkdownLineStylePart& line) {
  // Round caps extend half a stroke past each centerline endpoint.
  return line.shrink_ + (line.radius_ > 0 ? line.width_ / 2 : 0);
}

void DrawBox(tttext::ICanvasHelper* canvas, const RectF& rect, float radius,
             tttext::Painter* painter) {
  if (radius > 0) {
    canvas->DrawRoundRect(rect.GetLeft(), rect.GetTop(), rect.GetRight(),
                          rect.GetBottom(), radius, painter);
  } else {
    canvas->DrawRect(rect.GetLeft(), rect.GetTop(), rect.GetRight(),
                     rect.GetBottom(), painter);
  }
}

}  // namespace

const RenderNode* RenderNode::GetPrevious() const {
  return index_in_parent_ == 0 ? nullptr
                               : parent_->GetChild(index_in_parent_ - 1);
}

const RenderNode* RenderNode::GetNext() const {
  if (!parent_ || index_in_parent_ + 1 == parent_->GetChildCount()) {
    return nullptr;
  }
  return parent_->GetChild(index_in_parent_ + 1);
}

Range RenderNode::HitTest(PointF point, CharRangeType type) const {
  if (parent_) {
    point += parent_->GetGlobalContentOffset();
  }
  return HitTestPagePoint(point, type);
}

RenderBlock::RenderBlock(const RectF& rect, const LayoutBlock& source)
    : RenderBlock(rect, source.GetCharRange(), source.GetOrigin()) {
  layout_block_id_ = source.GetId();
  layout_block_type_ = source.GetType();
  if (layout_block_type_ == LayoutNodeType::kTableRow) {
    child_order_ = ChildOrder::kTableRow;
    children_.reserve(source.GetChildCount());
  }
  source.ApplyRenderStyle(*this);
}

void RenderBlock::AppendChild(RenderNode* child) {
  // Negative margins can overlap siblings or change their visual order.
  if (child_order_ == ChildOrder::kVertical && !children_.empty() &&
      children_.back()->GetRect().GetBottom() > child->GetRect().GetTop()) {
    child_order_ = ChildOrder::kOverlapping;
  }
  child->parent_ = this;
  child->page_origin_ += GetPageOrigin();
  child->UpdateGlobalOffset(GetGlobalContentOffset());
  child->index_in_parent_ = GetChildCount();
  children_.push_back(child);
}

bool RenderBlock::CanDrawLine(float length, const MarkdownLineStylePart& line) {
  return line.IsEnabled() && length > 2 * LineInset(line);
}

void RenderBlock::AddLineAttachment(PointF start, PointF end,
                                    const MarkdownLineStylePart& line) {
  const auto span = end - start;
  const float length = span.LengthToZero();
  if (!CanDrawLine(length, line)) {
    return;
  }
  const auto offset = (span / length) * LineInset(line);
  auto& attachment = line_attachments_.emplace_back();
  attachment.start_ = start + offset;
  attachment.end_ = end - offset;
  attachment.style_.line_type_ = line.line_type_;
  attachment.style_.color_ = line.color_;
  attachment.style_.cap_ =
      line.radius_ > 0 ? tttext::Cap::kRound_Cap : tttext::Cap::kButt_Cap;
  attachment.style_.width_ = std::make_unique<MarkdownLengthValue>(
      line.width_, StyleValuePattern::kRawPx);
}

Range RenderBlock::HitTestPagePoint(PointF point, CharRangeType type) const {
  const auto local = point - GetGlobalContentOffset();
  const bool row = child_order_ == ChildOrder::kTableRow;
  const bool ordered = child_order_ != ChildOrder::kOverlapping;
  const float pos = row ? local.x_ : local.y_;
  using Distance = std::pair<float, float>;
  const RenderNode* closest = nullptr;
  Distance best;
  const auto consider = [&](const RenderNode* child) {
    const auto chars = child->GetCharRange();
    if (chars.start_ == chars.end_) {
      return;
    }
    const auto& rect = child->GetRect();
    const float dx =
        DistanceToInterval(local.x_, rect.GetLeft(), rect.GetRight());
    const float dy =
        DistanceToInterval(local.y_, rect.GetTop(), rect.GetBottom());
    const auto distance = row ? Distance{dx, 0} : Distance{dy, dx};
    if (!closest || distance < best) {
      closest = child;
      best = distance;
    }
  };
  auto it = children_.begin();
  if (ordered && children_.size() > 1) {
    it = std::lower_bound(children_.begin(), children_.end(), pos,
                          [row](const RenderNode* node, float value) {
                            const auto& rect = node->GetRect();
                            return (row ? rect.GetRight() : rect.GetBottom()) <
                                   value;
                          });
    // The nearest preceding sibling with text wins ties in document order.
    for (auto prev = it; prev != children_.begin() && !closest;) {
      consider(*--prev);
    }
  }
  for (; it != children_.end(); ++it) {
    const auto& rect = (*it)->GetRect();
    const float start = row ? rect.GetLeft() : rect.GetTop();
    if (ordered && closest && start - pos > best.first) {
      break;
    }
    consider(*it);
    if (closest && best == Distance{}) {
      break;
    }
  }
  return closest ? closest->HitTestPagePoint(point, type) : Range{};
}

std::vector<const RenderNode*>::const_iterator RenderBlock::FirstChildAtOrAfter(
    int32_t char_index) const {
  // Sibling character ranges stay ordered even when their boxes overlap.
  return std::upper_bound(children_.begin(), children_.end(), char_index,
                          [](int32_t pos, const RenderNode* child) {
                            return pos < child->GetCharRange().end_;
                          });
}

template <typename Visitor>
void RenderBlock::VisitChildrenInRange(Range range, Visitor visit) const {
  auto it = FirstChildAtOrAfter(range.start_);
  for (; it != children_.end(); ++it) {
    const auto chars = (*it)->GetCharRange();
    if (chars.start_ >= range.end_) {
      break;
    }
    const Range overlap{std::max(range.start_, chars.start_),
                        std::min(range.end_, chars.end_)};
    if (overlap.start_ < overlap.end_) {
      visit(**it, overlap);
    }
  }
}

void RenderBlock::AppendText(Range range, std::string& text,
                             char separator) const {
  const auto chars = GetCharRange();
  if (marker_ && range.start_ == chars.start_) {
    text += marker_->alt_text_;
  }
  const char between = child_order_ == ChildOrder::kTableRow ? ' ' : '\n';
  VisitChildrenInRange(range, [&](const RenderNode& child, Range overlap) {
    // Only the last paragraph in a cell inherits the column separator.
    const bool last = child.GetCharRange().end_ == chars.end_;
    child.AppendText(overlap, text, last ? separator : between);
  });
}

void RenderBlock::VisitParagraphs(Range range,
                                  const ParagraphVisitor& visit) const {
  VisitChildrenInRange(range, [&](const RenderNode& child, Range overlap) {
    child.VisitParagraphs(overlap, visit);
  });
}

void RenderBlock::ApplyViewport(TextViewport& viewport) const {
  if (viewport.type == RectType::kSelection &&
      (clip_to_viewport_ || scroll_x_)) {
    viewport.clip = viewport.Clip(ToPageRect(viewport_rect_));
  }
}

bool RenderBlock::IsPointInViewport(PointF point) const {
  for (auto* block = this; block; block = block->GetParent()) {
    if ((block->clip_to_viewport_ || block->scroll_x_) &&
        !block->ToPageRect(block->viewport_rect_)
             .Contains(point.x_, point.y_)) {
      return false;
    }
  }
  return true;
}

float RenderBlock::MinScrollXOffset() const {
  // A clipped root's viewport can start before its border box.
  return scroll_x_ ? std::min(0.f, viewport_rect_.GetRight() - content_width_)
                   : 0.f;
}

bool RenderBlock::CanScrollX(float delta_x) const {
  return delta_x < 0 ? scroll_x_offset_ > MinScrollXOffset()
                     : delta_x > 0 && scroll_x_offset_ < 0;
}

bool RenderBlock::ApplyScrollXOffset(float offset) {
  offset = std::clamp(offset, MinScrollXOffset(), 0.f);
  if (offset == scroll_x_offset_) {
    return false;
  }
  scroll_x_offset_ = offset;
  UpdateDrawableBounds(/*scrolled=*/true);
  return true;
}

void RenderBlock::UpdateDrawableBounds(bool scrolled) const {
  const auto offset = GetGlobalContentOffset();
  if (background_drawable_) {
    background_drawable_->SetBounds(
        {offset.x_, offset.y_,
         scroll_x_ ? content_width_ : GetRect().GetWidth(),
         GetRect().GetHeight()});
  }
  if (marker_) {
    auto rect = marker_->rect_;
    rect.Offset(offset.x_, offset.y_);
    marker_->drawable_->SetBounds(rect);
  }
  for (const auto* child : children_) {
    if (scrolled) {
      child->UpdateGlobalOffset(offset);
    }
    child->UpdateDrawableBounds(scrolled);
  }
}

bool RenderBlock::StartScrollInertia(float velocity_x) {
  scroll_x_velocity_ =
      std::abs(velocity_x) > kScrollStopSpeed && CanScrollX(velocity_x)
          ? velocity_x
          : 0.f;
  return HasScrollInertia();
}

bool RenderBlock::AdvanceScrollInertia(float elapsed_ms) {
  if (!HasScrollInertia()) {
    return false;
  }
  // Integrate exponential decay only up to the stop speed, so the last
  // frame covers the same distance regardless of the frame interval.
  const float decay = std::exp(-kScrollDecayPerSecond * elapsed_ms / 1000.f);
  const float speed =
      std::max(kScrollStopSpeed, std::abs(scroll_x_velocity_) * decay);
  const float velocity = std::copysign(speed, scroll_x_velocity_);
  const float delta = (scroll_x_velocity_ - velocity) / kScrollDecayPerSecond;
  const bool changed = ApplyScrollXOffset(scroll_x_offset_ + delta);
  scroll_x_velocity_ =
      speed > kScrollStopSpeed && CanScrollX(velocity) ? velocity : 0.f;
  return changed;
}

const RenderParagraph* RenderBlock::FindParagraph(
    int32_t index, TextViewport& viewport) const {
  ApplyViewport(viewport);
  const RenderParagraph* result = nullptr;
  VisitChildrenInRange({index, index + 1}, [&](const RenderNode& child, Range) {
    result = child.GetType() == RenderNodeType::kParagraph
                 ? static_cast<const RenderParagraph*>(&child)
                 : static_cast<const RenderBlock&>(child).FindParagraph(
                       index, viewport);
  });
  return result;
}

void RenderBlock::VisitTextBounds(Range range, TextViewport viewport,
                                  const LineVisitor& visit) const {
  ApplyViewport(viewport);
  VisitChildrenInRange(range, [&](const RenderNode& child, Range overlap) {
    child.VisitTextBounds(overlap, viewport, visit);
  });
}

void RenderBlock::DrawContent(tttext::ICanvasHelper* canvas,
                              MarkdownContext* context,
                              int32_t max_char_count) const {
  if (clip_to_viewport_ || scroll_x_) {
    const auto& viewport = viewport_rect_;
    canvas->ClipRect(viewport.GetLeft(), viewport.GetTop(), viewport.GetRight(),
                     viewport.GetBottom(), true);
  }
  if (scroll_x_) {
    canvas->Translate(scroll_x_offset_, 0);
  }
  float height = GetRect().GetHeight();
  if (!table_rows_.empty() && max_char_count < GetCharRange().end_) {
    const auto row = std::lower_bound(
        table_rows_.begin(), table_rows_.end(), max_char_count,
        [](const TableRow& row, int32_t end) { return row.char_end_ < end; });
    height = row->table_height_;
  }
  const auto bounds =
      RectF::MakeWH(scroll_x_ ? content_width_ : GetRect().GetWidth(), height);
  const float radius =
      std::min({border_radius_, bounds.GetWidth() / 2, bounds.GetHeight() / 2});
  if (radius > 0) {
    if (auto* extension = context->GetMarkdownCanvasExtend(canvas)) {
      MarkdownPath path;
      path.AddRoundRect({bounds, radius, radius});
      extension->ClipPath(&path);
    }
  }

  if (background_color_) {
    auto painter = canvas->CreatePainter();
    painter->SetFillColor(background_color_);
    DrawBox(canvas, bounds, radius, painter.get());
  }
  if (background_drawable_) {
    background_drawable_->DrawOnRect(canvas, bounds, nullptr);
  }
  if (!border_overlay_) {
    DrawBorder(canvas, bounds, radius);
  }
  DrawAttachments(canvas, context);
  for (const auto* child : children_) {
    if (!child->DrawIfVisible(canvas, context, max_char_count)) {
      break;
    }
  }
  if (border_overlay_) {
    DrawBorder(canvas, bounds, radius);
  }
}

void RenderBlock::DrawBorder(tttext::ICanvasHelper* canvas, const RectF& bounds,
                             float radius) const {
  const auto& edge = border_width_;
  if (!border_color_ ||
      !(edge.top_ || edge.right_ || edge.bottom_ || edge.left_)) {
    return;
  }
  const float width = bounds.GetWidth();
  const float height = bounds.GetHeight();
  auto painter = canvas->CreatePainter();
  if (edge.top_ == edge.right_ && edge.top_ == edge.bottom_ &&
      edge.top_ == edge.left_) {
    // Inset the stroke centerline so the outer edge follows the border box.
    const float half = edge.top_ / 2;
    painter->SetStrokeColor(border_color_);
    painter->SetStrokeWidth(edge.top_);
    DrawBox(canvas, RectF::MakeLTRB(half, half, width - half, height - half),
            radius - half, painter.get());
    return;
  }

  // Disjoint strips keep translucent corners from being painted twice.
  painter->SetFillColor(border_color_);
  const float top = std::min(edge.top_, height);
  const float bottom = std::max(top, height - edge.bottom_);
  if (top > 0) {
    canvas->DrawRect(0, 0, width, top, painter.get());
  }
  if (bottom < height) {
    canvas->DrawRect(0, bottom, width, height, painter.get());
  }
  if (top == bottom) {
    return;
  }
  const float left = std::min(edge.left_, width);
  const float right = std::max(left, width - edge.right_);
  if (left > 0) {
    canvas->DrawRect(0, top, left, bottom, painter.get());
  }
  if (right < width) {
    canvas->DrawRect(right, top, width, bottom, painter.get());
  }
}

void RenderBlock::DrawAttachments(tttext::ICanvasHelper* canvas,
                                  MarkdownContext* context) const {
  const MarkdownLengthContext lengths{};
  for (const auto& line : line_attachments_) {
    MarkdownTextAttachment::DrawLine(
        canvas, line.start_, line.end_, lengths, line.style_,
        line.style_.width_->CalculateLengthValue(lengths), context);
  }
  if (marker_ && !marker_->rect_.IsEmpty()) {
    marker_->drawable_->Draw(canvas, marker_->rect_.GetLeft(),
                             marker_->rect_.GetTop());
  }
}

}  // namespace serval::markdown
