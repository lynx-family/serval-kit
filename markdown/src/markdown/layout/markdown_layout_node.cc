// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
#include "markdown/layout/markdown_layout_node.h"

#include "markdown/draw/markdown_path.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_float_comparison.h"

#include <algorithm>
#include <limits>
namespace serval::markdown {
MarkdownLayoutNode::MarkdownLayoutNode(MarkdownContext* context)
    : context_(context), background_() {}
MarkdownLayoutNode::~MarkdownLayoutNode() = default;

void MarkdownLayoutNode::PrependChild(MarkdownLayoutNode* child) {
  MarkdownNode::PrependChild(child);
}
void MarkdownLayoutNode::AppendChild(MarkdownLayoutNode* child) {
  MarkdownNode::AppendChild(child);
}
void MarkdownLayoutNode::InsertBefore(MarkdownLayoutNode* child,
                                      MarkdownLayoutNode* sibling) {
  MarkdownNode::InsertBefore(child, sibling);
}
void MarkdownLayoutNode::InsertAfter(MarkdownLayoutNode* child,
                                     MarkdownLayoutNode* sibling) {
  MarkdownNode::InsertAfter(child, sibling);
}
void MarkdownLayoutNode::RemoveChild(MarkdownLayoutNode* child) {
  auto layout_child =
      std::find(layout_children_.begin(), layout_children_.end(), child);
  if (layout_child != layout_children_.end()) {
    layout_children_.erase(layout_child);
  }
  child->has_layout_ = false;
  child->layout_rect_ = RectF::MakeEmpty();
  MarkdownNode::RemoveChild(child);
}
MarkdownLayoutNode* MarkdownLayoutNode::GetParent() const {
  return static_cast<MarkdownLayoutNode*>(MarkdownNode::GetParent());
}
MarkdownLayoutNode* MarkdownLayoutNode::GetPrevious() const {
  return static_cast<MarkdownLayoutNode*>(MarkdownNode::GetPrevious());
}
MarkdownLayoutNode* MarkdownLayoutNode::GetNext() const {
  return static_cast<MarkdownLayoutNode*>(MarkdownNode::GetNext());
}
MarkdownLayoutNode* MarkdownLayoutNode::GetFirstChild() const {
  return static_cast<MarkdownLayoutNode*>(MarkdownNode::GetFirstChild());
}
MarkdownLayoutNode* MarkdownLayoutNode::GetLastChild() const {
  return static_cast<MarkdownLayoutNode*>(MarkdownNode::GetLastChild());
}
int32_t MarkdownLayoutNode::GetChildCount() const {
  return MarkdownNode::GetChildCount();
}

MarkdownLayoutNode::LayoutResult MarkdownLayoutNode::Layout(
    LayoutParams params) {
  layout_params_ = params;
  if (scroll_x_) {
    params.width = std::numeric_limits<float>::max();
    params.width_mode = tttext::LayoutMode::kAtMost;
  }
  layout_result_ = OnLayout(params);
  scroll_x_offset_ = std::clamp(scroll_x_offset_, GetMinScrollXOffset(), 0.f);
  auto result = layout_result_;
  const auto viewport = GetViewportRect();
  result.width = viewport.GetWidth();
  result.height = viewport.GetHeight();
  return result;
}
void MarkdownLayoutNode::Align(AlignParams params) {
  OnAlign(params);
}
void MarkdownLayoutNode::Render(RenderParams params) {
  if (params.max_char_count < 0 ||
      (params.max_char_count == 0 && params.cursor == nullptr)) {
    return;
  }
  if (params.cursor != nullptr) {
    params.max_char_count = std::min(params.max_char_count, GetCharCount());
    params.cursor_after_char = params.max_char_count == GetCharCount();
  }
  RenderContent(params);
}

void MarkdownLayoutNode::SetScrollX(bool enable) {
  scroll_x_ = enable;
  if (!enable) {
    SetScrollXOffset(0);
  }
}

float MarkdownLayoutNode::GetMinScrollXOffset() const {
  return scroll_x_ ? std::min(0.f, GetViewportRect().GetWidth() -
                                       layout_result_.width)
                   : 0.f;
}

bool MarkdownLayoutNode::SetScrollXOffset(float offset) {
  offset = std::clamp(offset, GetMinScrollXOffset(), 0.f);
  if (offset == scroll_x_offset_) {
    return false;
  }
  scroll_x_offset_ = offset;
  Align({.absolute_position = absolute_position_,
         .absolute_char_pos = absolute_char_pos_});
  return true;
}

RectF MarkdownLayoutNode::GetContentRect() const {
  return RectF::MakeWH(layout_result_.width, layout_result_.height);
}

RectF MarkdownLayoutNode::GetViewportRect() const {
  auto rect = GetContentRect();
  if (ClipToBounds()) {
    if (layout_params_.width_mode != tttext::LayoutMode::kIndefinite) {
      rect.SetWidth(std::min(rect.GetWidth(), layout_params_.width));
    }
    if (layout_params_.height_mode != tttext::LayoutMode::kIndefinite) {
      rect.SetHeight(std::min(rect.GetHeight(), layout_params_.height));
    }
  }
  return rect;
}

RectF MarkdownLayoutNode::GetVisibleRect() const {
  auto rect = GetViewportRect();
  rect.Offset(absolute_position_.x_, absolute_position_.y_);
  return ClipRectToViewports(rect);
}

RectF MarkdownLayoutNode::ClipRectToViewports(RectF rect) const {
  for (auto* node = this; node != nullptr; node = node->GetParent()) {
    if (node->GetParent() != nullptr && !node->HasLayout()) {
      return RectF::MakeEmpty();
    }
    if (!node->ClipToBounds()) {
      continue;
    }
    auto viewport = node->GetViewportRect();
    viewport.Offset(node->absolute_position_.x_, node->absolute_position_.y_);
    const float left = std::max(rect.GetLeft(), viewport.GetLeft());
    const float top = std::max(rect.GetTop(), viewport.GetTop());
    const float right = std::min(rect.GetRight(), viewport.GetRight());
    const float bottom = std::min(rect.GetBottom(), viewport.GetBottom());
    if (right <= left || bottom <= top) {
      return RectF::MakeEmpty();
    }
    rect = RectF::MakeLTRB(left, top, right, bottom);
  }
  return rect;
}

PointF MarkdownLayoutNode::ToContentPoint(PointF point) const {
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

void MarkdownLayoutNode::RenderContent(RenderParams params) {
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
int32_t MarkdownLayoutNode::GetCharCount() const {
  return layout_result_.char_count;
}
int32_t MarkdownLayoutNode::GetLineCount() const {
  return layout_result_.line_count;
}
Range MarkdownLayoutNode::GetCharRangeByPoint(PointF point,
                                              CharRangeType type) {
  point = ToContentPoint(point);
  auto ToChildPoint = [](PointF point, const MarkdownLayoutNode* child) {
    return point -
           PointF{child->layout_rect_.GetLeft(), child->layout_rect_.GetTop()};
  };
  MarkdownLayoutNode* previous = nullptr;
  const bool horizontal = layout_main_axis_ == LayoutMainAxis::kHorizontal;
  const float coordinate = horizontal ? point.x_ : point.y_;
  for (auto* layout_child : layout_children_) {
    if (layout_child->GetCharCount() == 0) {
      continue;
    }
    if (layout_child->layout_rect_.Contains(point.x_, point.y_)) {
      return layout_child->GetCharRangeByPoint(
          ToChildPoint(point, layout_child), type);
    }
    const float start = horizontal ? layout_child->layout_rect_.GetLeft()
                                   : layout_child->layout_rect_.GetTop();
    if (start > coordinate) {
      if (previous != nullptr) {
        const float previous_end = horizontal
                                       ? previous->layout_rect_.GetRight()
                                       : previous->layout_rect_.GetBottom();
        if (coordinate - previous_end > start - coordinate) {
          return layout_child->GetCharRangeByPoint(
              ToChildPoint(point, layout_child), type);
        } else {
          return previous->GetCharRangeByPoint(ToChildPoint(point, previous),
                                               type);
        }
      }
    }
    previous = layout_child;
  }
  if (previous != nullptr) {
    return previous->GetCharRangeByPoint(ToChildPoint(point, previous), type);
  }
  return {0, 0};
}
void MarkdownLayoutNode::GetSelectionRectByCharPos(std::vector<RectF>* result,
                                                   int32_t char_pos_start,
                                                   int32_t char_pos_end,
                                                   RectType type,
                                                   RectCoordinate coordinate) {
  for (auto* layout_child : layout_children_) {
    if (layout_child->absolute_char_pos_ >= char_pos_end) {
      break;
    }
    if (layout_child->absolute_char_pos_ + layout_child->GetCharCount() <=
        char_pos_start) {
      continue;
    }
    layout_child->GetSelectionRectByCharPos(result, char_pos_start,
                                            char_pos_end, type, coordinate);
  }
}
void MarkdownLayoutNode::GetContentByCharPos(std::string* result,
                                             int32_t char_pos_start,
                                             int32_t char_pos_end) {
  for (auto* layout_child : layout_children_) {
    if (layout_child->absolute_char_pos_ >= char_pos_end) {
      break;
    }
    if (layout_child->absolute_char_pos_ + layout_child->GetCharCount() <=
        char_pos_start) {
      continue;
    }
    layout_child->GetContentByCharPos(result, char_pos_start, char_pos_end);
  }
}
void MarkdownLayoutNode::GetLineEndCharIndices(std::vector<int32_t>* result) {
  for (auto* layout_child : layout_children_) {
    layout_child->GetLineEndCharIndices(result);
  }
}

void MarkdownLayoutNode::CleanChildrenLayoutResult() {
  for (auto* layout_child : layout_children_) {
    layout_child->has_layout_ = false;
    layout_child->layout_rect_ = RectF::MakeEmpty();
  }
  layout_children_.clear();
  layout_children_.reserve(static_cast<size_t>(GetChildCount()));
}

MarkdownLayoutNode::LayoutResult MarkdownLayoutNode::OnLayout(
    LayoutParams params) {
  const float inner_left = paddings_.left_ + borders_.left_.width_;
  const float inner_top = paddings_.top_ + borders_.top_.width_;
  const float inner_right = paddings_.right_ + borders_.right_.width_;
  const float inner_bottom = paddings_.bottom_ + borders_.bottom_.width_;

  CleanChildrenLayoutResult();

  return LayoutChildren(params, inner_left, inner_top, inner_right,
                        inner_bottom);
}

MarkdownLayoutNode::LayoutResult MarkdownLayoutNode::LayoutChildren(
    LayoutParams params, float offset_left, float offset_top,
    float offset_right, float offset_bottom) {
  if (params.max_lines == 0 || params.height <= offset_top + offset_bottom) {
    return {
        .overflow = true,
        .truncated = false,
    };
  }

  LayoutResult layout_result{
      .width = offset_left + offset_right,
      .height = offset_top + offset_bottom,
  };
  float previous_left = offset_left;
  const float content_right = params.width - offset_right;

  float previous_top = offset_top;
  const float content_bottom = params.height - offset_bottom;

  float previous_margin = 0;
  for (auto* layout_child = GetFirstChild(); layout_child != nullptr;
       layout_child = layout_child->GetNext()) {
    LayoutParams child_params;
    child_params.width_mode = params.width_mode;
    child_params.width = content_right - previous_left;
    child_params.height_mode = params.height_mode;
    child_params.height = content_bottom - previous_top;
    child_params.max_lines = params.max_lines - layout_result.line_count;
    child_params.last_element =
        params.last_element && layout_child == GetLastChild();

    if (layout_main_axis_ == LayoutMainAxis::kHorizontal) {
      child_params.height -=
          layout_child->margins_.top_ + layout_child->margins_.bottom_;
      const float collapsed_margin =
          CollapseMargin(previous_margin, layout_child->margins_.left_);
      child_params.width -= collapsed_margin + layout_child->margins_.right_;
      previous_margin = layout_child->margins_.right_;
      previous_left += collapsed_margin;
      previous_top += layout_child->margins_.top_;
    } else {
      child_params.width -=
          layout_child->margins_.left_ + layout_child->margins_.right_;
      const float collapsed_margin =
          CollapseMargin(previous_margin, layout_child->margins_.top_);
      child_params.height -= collapsed_margin + layout_child->margins_.bottom_;
      previous_margin = layout_child->margins_.bottom_;
      previous_left += layout_child->margins_.left_;
      previous_top += collapsed_margin;
    }

    const auto child_result = layout_child->Layout(child_params);

    if (child_result.overflow && !child_result.truncated) {
      layout_result.overflow = true;
      layout_result.truncated = false;
      break;
    }

    layout_child->layout_rect_ = RectF::MakeLTWH(
        previous_left, previous_top, child_result.width, child_result.height);
    layout_child->has_layout_ = true;
    layout_children_.emplace_back(layout_child);
    const float child_right =
        previous_left + child_result.width + layout_child->margins_.right_;
    const float child_bottom =
        previous_top + child_result.height + layout_child->margins_.bottom_;

    layout_result.width =
        std::max(layout_result.width, child_right + offset_right);
    layout_result.height =
        std::max(layout_result.height, child_bottom + offset_bottom);
    layout_result.char_count += child_result.char_count;
    layout_result.line_count += child_result.line_count;

    if (layout_main_axis_ == LayoutMainAxis::kHorizontal) {
      previous_left += child_result.width;
      previous_top -= layout_child->margins_.top_;
    } else {
      previous_left -= layout_child->margins_.left_;
      previous_top += child_result.height;
    }

    if (child_result.overflow) {
      layout_result.overflow = true;
      layout_result.truncated = child_result.truncated;
      break;
    }
  }

  if (layout_result.overflow && !layout_result.truncated) {
    layout_result_ = layout_result;
    ForceAddTruncation();
    layout_result_.truncated = !layout_children_.empty();
    layout_result = layout_result_;
  }

  if (!layout_children_.empty()) {
    const auto* first_layout_child = layout_children_.front();
    layout_result.baseline = offset_top + first_layout_child->margins_.top_ +
                             first_layout_child->layout_result_.baseline;
  }

  return layout_result;
}

bool MarkdownLayoutNode::ForceAddTruncation() {
  for (size_t i = layout_children_.size(); i > 0; --i) {
    auto* layout_child = layout_children_[i - 1];
    float old_width = layout_child->GetViewportRect().GetWidth();
    if (layout_child->ForceAddTruncation()) {
      float new_width = layout_child->GetViewportRect().GetWidth();
      auto& margins = layout_child->margins_;
      layout_child->layout_rect_.SetWidth(new_width);
      if (layout_main_axis_ == LayoutMainAxis::kHorizontal) {
        layout_result_.width += new_width - old_width;
        for (size_t j = i; j < layout_children_.size(); ++j) {
          auto* after_layout_child = layout_children_[j];
          after_layout_child->layout_rect_.SetLeft(
              after_layout_child->layout_rect_.GetLeft() + new_width -
              old_width);
        }
      } else {
        layout_result_.width =
            std::max(layout_result_.width,
                     layout_child->layout_rect_.GetRight() + margins.right_ +
                         paddings_.right_ + borders_.right_.width_);
      }
      return true;
    }
    if (layout_child->GetCharCount() > 0) {
      return false;
    }
  }
  return false;
}
void MarkdownLayoutNode::OnAlign(AlignParams params) {
  absolute_position_ = params.absolute_position;
  absolute_char_pos_ = params.absolute_char_pos;
  for (auto* layout_child : layout_children_) {
    params.absolute_position =
        absolute_position_ +
        PointF{scroll_x_offset_ + layout_child->layout_rect_.GetLeft(),
               layout_child->layout_rect_.GetTop()};
    layout_child->Align(params);
    params.absolute_char_pos += layout_child->GetCharCount();
  }
}
void MarkdownLayoutNode::OnRender(RenderParams params) {
  DrawBackground(params);
  DrawBorder(params);
  DrawChildren(params);
}
void MarkdownLayoutNode::DrawChildren(RenderParams params) const {
  const bool cursor_at_next_char =
      params.cursor != nullptr && !params.cursor_after_char;
  for (auto* layout_child : layout_children_) {
    if (params.max_char_count + cursor_at_next_char <= 0) {
      break;
    }
    params.canvas->Save();
    params.canvas->Translate(layout_child->layout_rect_.GetLeft(),
                             layout_child->layout_rect_.GetTop());
    layout_child->RenderContent(params);
    params.canvas->Restore();
    params.max_char_count -= layout_child->GetCharCount();
  }
}
void MarkdownLayoutNode::DrawBackground(const RenderParams& params) const {
  auto radius = GetBorderRadius();
  auto painter = params.canvas->CreatePainter();
  if (background_.background_drawable_ == nullptr) {
    painter->SetFillColor(background_.background_color_);
    if (radius > 0) {
      params.canvas->DrawRoundRect(0, 0, layout_result_.width,
                                   layout_result_.height, radius,
                                   painter.get());
    } else {
      params.canvas->DrawRect(0, 0, layout_result_.width, layout_result_.height,
                              painter.get());
    }
  } else {
    const auto rect =
        RectF::MakeLTWH(0, 0, layout_result_.width, layout_result_.height);
    if (radius > 0) {
      MarkdownPath path;
      path.AddRoundRect(
          {.rect_ = rect, .radius_x_ = radius, .radius_y_ = radius});
      background_.background_drawable_->DrawOnPath(params.canvas, &path, rect,
                                                   painter.get());
    } else {
      background_.background_drawable_->DrawOnRect(params.canvas, rect,
                                                   painter.get());
    }
  }
}
void MarkdownLayoutNode::DrawBorder(const RenderParams& params) const {
  float radius = GetBorderRadius();
  auto painter = params.canvas->CreatePainter();
  if (radius > 0) {
    auto border_width = borders_.left_.width_;
    auto half_border_width = border_width / 2;
    painter->SetStrokeColor(borders_.left_.color_);
    painter->SetStrokeWidth(border_width);
    params.canvas->DrawRoundRect(half_border_width, half_border_width,
                                 layout_result_.width - half_border_width,
                                 layout_result_.height - half_border_width,
                                 radius, painter.get());
  } else {
    if (borders_.left_.type_ != MarkdownBorderType::kNone) {
      auto border_width = borders_.left_.width_;
      auto half_border_width = border_width / 2;
      painter->SetStrokeWidth(border_width);
      painter->SetStrokeColor(borders_.left_.color_);
      params.canvas->DrawLine(half_border_width, 0, half_border_width,
                              layout_result_.height, painter.get());
    }
    if (borders_.right_.type_ != MarkdownBorderType::kNone) {
      auto border_width = borders_.right_.width_;
      auto half_border_width = border_width / 2;
      painter->SetStrokeWidth(border_width);
      painter->SetStrokeColor(borders_.right_.color_);
      params.canvas->DrawLine(layout_result_.width - half_border_width, 0,
                              layout_result_.width - half_border_width,
                              layout_result_.height, painter.get());
    }
    if (borders_.top_.type_ != MarkdownBorderType::kNone) {
      auto border_width = borders_.top_.width_;
      auto half_border_width = border_width / 2;
      painter->SetStrokeWidth(border_width);
      painter->SetStrokeColor(borders_.top_.color_);
      params.canvas->DrawLine(0, half_border_width, layout_result_.width,
                              half_border_width, painter.get());
    }
    if (borders_.bottom_.type_ != MarkdownBorderType::kNone) {
      auto border_width = borders_.bottom_.width_;
      auto half_border_width = border_width / 2;
      painter->SetStrokeWidth(border_width);
      painter->SetStrokeColor(borders_.bottom_.color_);
      params.canvas->DrawLine(
          0, layout_result_.height - half_border_width, layout_result_.width,
          layout_result_.height - half_border_width, painter.get());
    }
  }
}
float MarkdownLayoutNode::GetBorderRadius() const {
  // temporary only support round rect
  if (borders_.left_.type_ != MarkdownBorderType::kNone &&
      borders_.right_.type_ != MarkdownBorderType::kNone &&
      borders_.bottom_.type_ != MarkdownBorderType::kNone &&
      borders_.top_.type_ != MarkdownBorderType::kNone) {
    return borders_.left_.radius_top_;
  }
  return 0;
}
float MarkdownLayoutNode::CollapseMargin(float margin_1, float margin_2) const {
  if (!collapse_margin_) {
    return margin_1 + margin_2;
  }
  if (margin_1 > 0 && margin_2 > 0) {
    return std::max(margin_1, margin_2);
  }
  if (margin_1 < 0 && margin_2 < 0) {
    return std::min(margin_1, margin_2);
  }
  return margin_1 + margin_2;
}
tttext::TextLine* MarkdownLayoutNode::GetMarkerBaseLine() {
  if (layout_children_.empty()) {
    return nullptr;
  }
  return layout_children_.front()->GetMarkerBaseLine();
}
void MarkdownLayoutNode::EnableCollapseMargin(bool enable) {
  collapse_margin_ = enable;
}
bool MarkdownLayoutNode::HasLayout() const {
  return has_layout_;
}
RectF MarkdownLayoutNode::GetLayoutRect() const {
  return layout_rect_;
}
void MarkdownLayoutNode::UpdateLayoutRect(RectF rect) {
  layout_rect_ = rect;
}
}  // namespace serval::markdown
