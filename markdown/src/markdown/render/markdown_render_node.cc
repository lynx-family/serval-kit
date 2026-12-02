// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_node.h"
#include "markdown/draw/markdown_path.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/utils/markdown_float_comparison.h"

#include <algorithm>
#include <cassert>
#include <string>
#include <utility>
#include <vector>

namespace serval::markdown {
namespace {
RectF IntersectRects(const RectF& rect, const RectF& other) {
  const float left = std::max(rect.GetLeft(), other.GetLeft());
  const float top = std::max(rect.GetTop(), other.GetTop());
  const float right = std::min(rect.GetRight(), other.GetRight());
  const float bottom = std::min(rect.GetBottom(), other.GetBottom());
  if (right <= left || bottom <= top) {
    return RectF::MakeEmpty();
  }
  return RectF::MakeLTRB(left, top, right, bottom);
}

Range ResolveAttachmentRange(const MarkdownTextAttachment& attachment,
                             int32_t visible_count, int32_t char_count) {
  const auto resolve = [=](int32_t index) {
    const int64_t offset =
        index < 0 ? static_cast<int64_t>(visible_count) + index + 1 : index;
    return static_cast<int32_t>(std::clamp<int64_t>(offset, 0, char_count));
  };
  return {resolve(attachment.start_index_), resolve(attachment.end_index_)};
}
}  // namespace

MarkdownRenderNode::MarkdownRenderNode() = default;
MarkdownRenderNode::~MarkdownRenderNode() = default;
void MarkdownRenderNode::AddAttachment(
    std::unique_ptr<MarkdownTextAttachment> attachment) {
  if (attachment != nullptr) {
    attachments_.emplace_back(std::move(attachment));
  }
}
void MarkdownRenderNode::SetAttachments(
    std::vector<std::unique_ptr<MarkdownTextAttachment>> attachments) {
  attachments_ = std::move(attachments);
}
void MarkdownRenderNode::ClearAttachments() {
  attachments_.clear();
}

void MarkdownRenderNode::DrawAttachments(const DrawParams& params,
                                         AttachmentLayer layer) {
  const int32_t visible_count =
      std::clamp(params.max_char_count, 0, GetCharCount());
  const PointF origin = absolute_position_ + PointF{scroll_x_offset_, 0};
  for (const auto& attachment : attachments_) {
    if (attachment == nullptr || attachment->attachment_layer_ != layer) {
      continue;
    }
    if (attachment->target_ == AttachmentTarget::kNode) {
      attachment->DrawOnRect(params.canvas, GetContentRect(),
                             params.canvas_extend);
      continue;
    }
    auto range =
        ResolveAttachmentRange(*attachment, visible_count, GetCharCount());
    if (range.start_ >= range.end_ || range.start_ >= visible_count) {
      continue;
    }
    std::vector<RectF> rects;
    GetSelectionRectByCharPos(&rects, absolute_char_pos_ + range.start_,
                              absolute_char_pos_ + range.end_,
                              RectType::kLineBounding,
                              RectCoordinate::kAbsolute);
    float total_width = 0;
    for (const auto& rect : rects) {
      total_width += rect.GetWidth();
    }
    if (visible_count < range.end_) {
      rects.clear();
      GetSelectionRectByCharPos(&rects, absolute_char_pos_ + range.start_,
                                absolute_char_pos_ + visible_count,
                                RectType::kLineBounding,
                                RectCoordinate::kAbsolute);
    }
    for (auto& rect : rects) {
      rect.Offset(-origin.x_, -origin.y_);
    }
    attachment->DrawOnMultiLines(params.canvas, rects, total_width,
                                 params.canvas_extend);
  }
}

const MarkdownTextAttachment* MarkdownRenderNode::GetAttachmentByPoint(
    PointF point) {
  const auto range = GetCharRangeByPoint(point, CharRangeType::kChar);
  return range.start_ < range.end_ ? GetAttachmentByCharPos(range.start_)
                                   : nullptr;
}

const MarkdownTextAttachment* MarkdownRenderNode::GetAttachmentByCharPos(
    int32_t char_pos) const {
  const int32_t local_index = char_pos - absolute_char_pos_;
  for (const auto& attachment : attachments_) {
    if (attachment != nullptr &&
        attachment->target_ == AttachmentTarget::kText &&
        !attachment->id_.empty() && local_index >= attachment->start_index_ &&
        local_index < attachment->end_index_) {
      return attachment.get();
    }
  }
  for (const auto* child : render_children_) {
    if (char_pos >= child->absolute_char_pos_ &&
        char_pos < child->absolute_char_pos_ + child->GetCharCount()) {
      return child->GetAttachmentByCharPos(char_pos);
    }
  }
  return nullptr;
}
void MarkdownRenderNode::AppendChild(MarkdownRenderNode* child) {
  MarkdownNode::AppendChild(child);
  render_children_.push_back(child);
  child->OffsetPosition(absolute_position_ + PointF{scroll_x_offset_, 0} +
                        child->GetPosition() - child->absolute_position_);
}
void MarkdownRenderNode::SetPosition(PointF position) {
  auto bounds = rect_;
  bounds.SetLeft(position.x_);
  bounds.SetTop(position.y_);
  SetBounds(bounds);
}
void MarkdownRenderNode::SetSize(SizeF size) {
  auto bounds = rect_;
  bounds.SetWidth(size.width_);
  bounds.SetHeight(size.height_);
  SetBounds(bounds);
}
void MarkdownRenderNode::SetBounds(RectF bounds) {
  const auto offset = PointF{bounds.GetLeft(), bounds.GetTop()} - GetPosition();
  rect_ = bounds;
  viewport_rect_ = RectF::MakeWH(bounds.GetWidth(), bounds.GetHeight());
  OffsetPosition(offset);
  SetScrollXOffset(scroll_x_offset_);
}
void MarkdownRenderNode::OffsetPosition(PointF offset) {
  if (offset.x_ == 0 && offset.y_ == 0) {
    return;
  }
  absolute_position_ += offset;
  for (auto* child : render_children_) {
    child->OffsetPosition(offset);
  }
}
MarkdownRenderNode* MarkdownRenderNode::GetParent() const {
  return static_cast<MarkdownRenderNode*>(MarkdownNode::GetParent());
}
MarkdownRenderNode* MarkdownRenderNode::GetPrevious() const {
  return static_cast<MarkdownRenderNode*>(MarkdownNode::GetPrevious());
}
MarkdownRenderNode* MarkdownRenderNode::GetNext() const {
  return static_cast<MarkdownRenderNode*>(MarkdownNode::GetNext());
}
MarkdownRenderNode* MarkdownRenderNode::GetFirstChild() const {
  return static_cast<MarkdownRenderNode*>(MarkdownNode::GetFirstChild());
}
MarkdownRenderNode* MarkdownRenderNode::GetLastChild() const {
  return static_cast<MarkdownRenderNode*>(MarkdownNode::GetLastChild());
}
int32_t MarkdownRenderNode::GetChildCount() const {
  return MarkdownNode::GetChildCount();
}
void MarkdownRenderNode::Render(RenderParams params) {
  const bool has_cursor =
      params.cursor != nullptr && !params.cursor_bounds.IsEmpty();
  if (params.cursor != nullptr && (!has_cursor || params.max_char_count < 0)) {
    params.cursor->SetBounds(RectF::MakeEmpty());
  }
  if (params.max_char_count < 0) {
    return;
  }
  if (has_cursor) {
    params.max_char_count = std::min(params.max_char_count, GetCharCount());
  }
  RenderContent({.canvas = params.canvas,
                 .max_char_count = params.max_char_count,
                 .canvas_extend = params.canvas_extend});
  if (has_cursor) {
    DrawCursor(params);
  }
}
void MarkdownRenderNode::DrawCursor(const RenderParams& params) const {
  const int32_t char_pos =
      absolute_char_pos_ + std::min(params.max_char_count, GetCharCount() - 1);
  const auto info = GetScrollViewportByCharPos(char_pos);
  auto bounds = params.cursor_bounds;
  bounds.Offset(info.content_origin.x_, info.content_origin.y_);
  if (info.viewport && IntersectRects(bounds, *info.viewport).IsEmpty()) {
    params.cursor->SetBounds(RectF::MakeEmpty());
    return;
  }
  params.cursor->SetBounds(bounds);
  params.canvas->Save();
  if (info.viewport) {
    auto viewport = *info.viewport;
    viewport.Offset(-absolute_position_.x_, -absolute_position_.y_);
    params.canvas->ClipRect(viewport.GetLeft(), viewport.GetTop(),
                            viewport.GetRight(), viewport.GetBottom(), true);
  }
  params.cursor->Draw(params.canvas, bounds.GetLeft() - absolute_position_.x_,
                      bounds.GetTop() - absolute_position_.y_);
  params.canvas->Restore();
}
MarkdownRenderNode::ScrollViewport
MarkdownRenderNode::GetScrollViewportByCharPos(int32_t char_pos) const {
  const auto* target = this;
  while (!target->render_children_.empty()) {
    const auto child = std::lower_bound(
        target->render_children_.begin(), target->render_children_.end(),
        char_pos, [](const MarkdownRenderNode* node, int32_t position) {
          return node->absolute_char_pos_ + node->GetCharCount() <= position;
        });
    assert(child != target->render_children_.end());
    target = *child;
  }
  ScrollViewport result;
  result.content_origin =
      target->absolute_position_ + PointF{target->scroll_x_offset_, 0};
  for (auto* node = target; node != nullptr; node = node->GetParent()) {
    result.scroll_offset.x_ += node->scroll_x_offset_;
    if (node->ClipToBounds()) {
      auto viewport = node->GetViewportRect();
      viewport.Offset(node->absolute_position_.x_, node->absolute_position_.y_);
      result.viewport = result.viewport
                            ? IntersectRects(*result.viewport, viewport)
                            : viewport;
    }
  }
  return result;
}
float MarkdownRenderNode::GetMinScrollXOffset() const {
  return scroll_x_
             ? std::min(0.f, GetViewportRect().GetWidth() - geometry_.width)
             : 0.f;
}
bool MarkdownRenderNode::SetScrollXOffset(float offset) {
  offset = std::clamp(offset, GetMinScrollXOffset(), 0.f);
  if (offset == scroll_x_offset_) {
    return false;
  }
  const auto difference = offset - scroll_x_offset_;
  scroll_x_offset_ = offset;
  for (auto* child : render_children_) {
    child->OffsetPosition({difference, 0});
  }
  return true;
}
RectF MarkdownRenderNode::GetContentRect() const {
  return RectF::MakeWH(geometry_.width, geometry_.height);
}
RectF MarkdownRenderNode::GetVisibleRect() const {
  auto rect = GetViewportRect();
  rect.Offset(absolute_position_.x_, absolute_position_.y_);
  return ClipRectToViewports(rect);
}
RectF MarkdownRenderNode::ClipRectToViewports(RectF rect) const {
  for (auto* node = this; node != nullptr; node = node->GetParent()) {
    if (!node->ClipToBounds()) {
      continue;
    }
    auto viewport = node->GetViewportRect();
    viewport.Offset(node->absolute_position_.x_, node->absolute_position_.y_);
    rect = IntersectRects(rect, viewport);
    if (rect.IsEmpty()) {
      return rect;
    }
  }
  return rect;
}
PointF MarkdownRenderNode::ToContentPoint(PointF point) const {
  if (ClipToBounds()) {
    const auto viewport = GetViewportRect();
    // Keep the open edge outside the text engine's coordinate tolerance.
    point.x_ = std::clamp(point.x_, 0.f,
                          std::max(0.f, viewport.GetWidth() - 2 * Epsilon()));
    point.y_ = std::clamp(point.y_, 0.f,
                          std::max(0.f, viewport.GetHeight() - 2 * Epsilon()));
  }
  point.x_ -= scroll_x_offset_;
  return point;
}
void MarkdownRenderNode::RenderContent(DrawParams params) {
  if (!ClipToBounds()) {
    OnRender(params);
    return;
  }
  const auto viewport = GetViewportRect();
  params.canvas->Save();
  params.canvas->ClipRect(0, 0, viewport.GetWidth(), viewport.GetHeight(),
                          true);
  params.canvas->Translate(scroll_x_offset_, 0);
  OnRender(params);
  params.canvas->Restore();
}
int32_t MarkdownRenderNode::GetCharCount() const {
  return geometry_.char_count;
}
int32_t MarkdownRenderNode::GetLineCount() const {
  return geometry_.line_count;
}
Range MarkdownRenderNode::GetCharRangeByPoint(PointF point,
                                              CharRangeType type) {
  point = ToContentPoint(point);
  auto ToChildPoint = [](PointF point, const MarkdownRenderNode* child) {
    return point - PointF{child->rect_.GetLeft(), child->rect_.GetTop()};
  };
  MarkdownRenderNode* previous = nullptr;
  const bool horizontal = horizontal_;
  const float coordinate = horizontal ? point.x_ : point.y_;
  for (auto* render_child : render_children_) {
    if (render_child->GetCharCount() == 0) {
      continue;
    }
    if (render_child->rect_.Contains(point.x_, point.y_)) {
      return render_child->GetCharRangeByPoint(
          ToChildPoint(point, render_child), type);
    }
    const float start = horizontal ? render_child->rect_.GetLeft()
                                   : render_child->rect_.GetTop();
    if (start > coordinate) {
      if (previous != nullptr) {
        const float previous_end = horizontal ? previous->rect_.GetRight()
                                              : previous->rect_.GetBottom();
        if (coordinate - previous_end > start - coordinate) {
          return render_child->GetCharRangeByPoint(
              ToChildPoint(point, render_child), type);
        } else {
          return previous->GetCharRangeByPoint(ToChildPoint(point, previous),
                                               type);
        }
      }
    }
    previous = render_child;
  }
  if (previous != nullptr) {
    return previous->GetCharRangeByPoint(ToChildPoint(point, previous), type);
  }
  return {0, 0};
}
void MarkdownRenderNode::GetSelectionRectByCharPos(std::vector<RectF>* result,
                                                   int32_t char_pos_start,
                                                   int32_t char_pos_end,
                                                   RectType type,
                                                   RectCoordinate coordinate) {
  for (auto* render_child : render_children_) {
    if (render_child->absolute_char_pos_ >= char_pos_end) {
      break;
    }
    if (render_child->absolute_char_pos_ + render_child->GetCharCount() <=
        char_pos_start) {
      continue;
    }
    render_child->GetSelectionRectByCharPos(result, char_pos_start,
                                            char_pos_end, type, coordinate);
  }
}
RectF MarkdownRenderNode::GetSelectionClosedRectByCharPos(
    int32_t char_pos_start, int32_t char_pos_end, RectType type,
    RectCoordinate coordinate) {
  std::vector<RectF> rects;
  GetSelectionRectByCharPos(&rects, char_pos_start, char_pos_end, type,
                            coordinate);
  if (rects.empty()) {
    return {};
  }
  RectF bounds = rects.front();
  for (size_t i = 1; i < rects.size(); ++i) {
    bounds.Union(rects[i]);
  }
  return bounds;
}

void MarkdownRenderNode::GetContentByCharPos(std::string* result,
                                             int32_t char_pos_start,
                                             int32_t char_pos_end) {
  for (auto* render_child : render_children_) {
    if (render_child->absolute_char_pos_ >= char_pos_end) {
      break;
    }
    if (render_child->absolute_char_pos_ + render_child->GetCharCount() <=
        char_pos_start) {
      continue;
    }
    render_child->GetContentByCharPos(result, char_pos_start, char_pos_end);
  }
}
void MarkdownRenderNode::ApplyStyleInRange(const tttext::Style& style,
                                           Range range) {
  for (auto* child : render_children_) {
    if (child->absolute_char_pos_ >= range.end_) {
      break;
    }
    if (child->absolute_char_pos_ + child->GetCharCount() <= range.start_) {
      continue;
    }
    child->ApplyStyleInRange(style, range);
  }
}
void MarkdownRenderNode::OnRender(DrawParams params) {
  DrawBackground(params);
  DrawBorder(params);
  DrawAttachments(params, AttachmentLayer::kBackground);
  DrawChildren(params);
  DrawAttachments(params, AttachmentLayer::kForeGround);
}
void MarkdownRenderNode::DrawChildren(DrawParams params) const {
  for (auto* render_child : render_children_) {
    // Zero budget still reveals this child's background and border.
    if (params.max_char_count < 0) {
      break;
    }
    params.canvas->Save();
    params.canvas->Translate(render_child->rect_.GetLeft(),
                             render_child->rect_.GetTop());
    render_child->RenderContent(params);
    params.canvas->Restore();
    params.max_char_count -= render_child->GetCharCount();
  }
}
void MarkdownRenderNode::DrawBackground(const DrawParams& params) const {
  auto radius = GetBorderRadius();
  auto painter = params.canvas->CreatePainter();
  if (background_.background_drawable_ == nullptr) {
    painter->SetFillColor(background_.background_color_);
    if (radius > 0) {
      params.canvas->DrawRoundRect(0, 0, geometry_.width, geometry_.height,
                                   radius, painter.get());
    } else {
      params.canvas->DrawRect(0, 0, geometry_.width, geometry_.height,
                              painter.get());
    }
  } else {
    const auto rect = RectF::MakeLTWH(0, 0, geometry_.width, geometry_.height);
    if (radius > 0) {
      MarkdownPath path;
      path.AddRoundRect(
          {.rect_ = rect, .radius_x_ = radius, .radius_y_ = radius});
      background_.background_drawable_->DrawOnPath(
          params.canvas, &path, rect, painter.get(), params.canvas_extend);
    } else {
      background_.background_drawable_->DrawOnRect(
          params.canvas, rect, painter.get(), params.canvas_extend);
    }
  }
}
void MarkdownRenderNode::DrawBorder(const DrawParams& params) const {
  float radius = GetBorderRadius();
  auto painter = params.canvas->CreatePainter();
  if (radius > 0) {
    auto border_width = borders_.left_.width_;
    auto half_border_width = border_width / 2;
    painter->SetStrokeColor(borders_.left_.color_);
    painter->SetStrokeWidth(border_width);
    params.canvas->DrawRoundRect(half_border_width, half_border_width,
                                 geometry_.width - half_border_width,
                                 geometry_.height - half_border_width, radius,
                                 painter.get());
  } else {
    if (borders_.left_.type_ != MarkdownBorderType::kNone) {
      auto border_width = borders_.left_.width_;
      auto half_border_width = border_width / 2;
      painter->SetStrokeWidth(border_width);
      painter->SetStrokeColor(borders_.left_.color_);
      params.canvas->DrawLine(half_border_width, 0, half_border_width,
                              geometry_.height, painter.get());
    }
    if (borders_.right_.type_ != MarkdownBorderType::kNone) {
      auto border_width = borders_.right_.width_;
      auto half_border_width = border_width / 2;
      painter->SetStrokeWidth(border_width);
      painter->SetStrokeColor(borders_.right_.color_);
      params.canvas->DrawLine(geometry_.width - half_border_width, 0,
                              geometry_.width - half_border_width,
                              geometry_.height, painter.get());
    }
    if (borders_.top_.type_ != MarkdownBorderType::kNone) {
      auto border_width = borders_.top_.width_;
      auto half_border_width = border_width / 2;
      painter->SetStrokeWidth(border_width);
      painter->SetStrokeColor(borders_.top_.color_);
      params.canvas->DrawLine(0, half_border_width, geometry_.width,
                              half_border_width, painter.get());
    }
    if (borders_.bottom_.type_ != MarkdownBorderType::kNone) {
      auto border_width = borders_.bottom_.width_;
      auto half_border_width = border_width / 2;
      painter->SetStrokeWidth(border_width);
      painter->SetStrokeColor(borders_.bottom_.color_);
      params.canvas->DrawLine(
          0, geometry_.height - half_border_width, geometry_.width,
          geometry_.height - half_border_width, painter.get());
    }
  }
}
float MarkdownRenderNode::GetBorderRadius() const {
  // temporary only support round rect
  if (borders_.left_.type_ != MarkdownBorderType::kNone &&
      borders_.right_.type_ != MarkdownBorderType::kNone &&
      borders_.bottom_.type_ != MarkdownBorderType::kNone &&
      borders_.top_.type_ != MarkdownBorderType::kNone) {
    return borders_.left_.radius_top_;
  }
  return 0;
}

}  // namespace serval::markdown
