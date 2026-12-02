// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
#include "markdown/layout/markdown_layout_node.h"

#include "markdown/style/markdown_style.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include "markdown/render/markdown_render_node.h"
#include "markdown/render/markdown_render_node_owner.h"
#include "markdown/utils/markdown_string_utils.h"
namespace serval::markdown {
MarkdownLayoutNode::MarkdownLayoutNode(MarkdownContext* context)
    : context_(context) {}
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
  auto result = layout_result_;
  const auto viewport = GetViewportRect();
  result.width = viewport.GetWidth();
  result.height = viewport.GetHeight();
  return result;
}

RectF MarkdownLayoutNode::GetContentRect() const {
  return RectF::MakeWH(layout_result_.width, layout_result_.height);
}

int32_t MarkdownLayoutNode::GetCharCount() const {
  return layout_result_.char_count;
}
int32_t MarkdownLayoutNode::GetLineCount() const {
  return layout_result_.line_count;
}

void MarkdownLayoutNode::GetLineEndCharIndices(
    std::vector<int32_t>* result) const {
  CollectLineEndCharIndices(result, absolute_char_pos_);
}

void MarkdownLayoutNode::CollectLineEndCharIndices(std::vector<int32_t>* result,
                                                   int32_t char_offset) const {
  for (auto* child : layout_children_) {
    child->CollectLineEndCharIndices(result, char_offset);
    char_offset += child->GetCharCount();
  }
}

int32_t MarkdownLayoutNode::GetCharIndexByLineIndex(int32_t line_index) const {
  if (line_index < 0) {
    return absolute_char_pos_;
  }
  std::vector<int32_t> ends;
  GetLineEndCharIndices(&ends);
  if (ends.empty()) {
    return absolute_char_pos_;
  }
  return static_cast<size_t>(line_index) < ends.size() ? ends[line_index]
                                                       : ends.back();
}

int32_t MarkdownLayoutNode::GetLineIndexByCharIndex(int32_t char_index) const {
  std::vector<int32_t> ends;
  GetLineEndCharIndices(&ends);
  if (ends.empty() || char_index >= ends.back()) {
    return static_cast<int32_t>(ends.size());
  }
  return std::lower_bound(ends.begin(), ends.end(), char_index) - ends.begin();
}

std::vector<std::string> MarkdownLayoutNode::GetLineTexts() const {
  std::vector<std::string> lines;
  lines.reserve(GetLineCount());
  CollectLineTexts(&lines);
  for (auto& line : lines) {
    TrimLineBreaks(&line);
  }
  return lines;
}

void MarkdownLayoutNode::CollectLineTexts(
    std::vector<std::string>* result) const {
  for (const auto* child : layout_children_) {
    child->CollectLineTexts(result);
  }
}

MarkdownLayoutNode::TypewriterInfo MarkdownLayoutNode::CalculateTypewriterInfo(
    int32_t max_char_count, const TypewriterCursorMetrics* cursor) const {
  max_char_count = std::clamp(max_char_count, 0, GetCharCount());
  if (GetCharCount() == 0 || (max_char_count == 0 && cursor == nullptr)) {
    return {};
  }
  auto result =
      OnCalculateTypewriterInfo(absolute_char_pos_ + max_char_count, cursor);
  result.max_height -= absolute_position_.y_;
  if (result.has_cursor) {
    result.cursor_position -= absolute_position_;
  }
  return result;
}

const MarkdownLayoutNode& MarkdownLayoutNode::GetTypewriterChild(
    int32_t char_pos, bool has_cursor) const {
  const int32_t index =
      std::min(char_pos - !has_cursor, absolute_char_pos_ + GetCharCount() - 1);
  const auto child = std::lower_bound(
      layout_children_.begin(), layout_children_.end(), index,
      [](const MarkdownLayoutNode* node, int32_t position) {
        return node->absolute_char_pos_ + node->GetCharCount() <= position;
      });
  assert(child != layout_children_.end());
  return **child;
}

MarkdownLayoutNode::TypewriterInfo
MarkdownLayoutNode::OnCalculateTypewriterInfo(
    int32_t char_pos, const TypewriterCursorMetrics* cursor) const {
  const auto& child = GetTypewriterChild(char_pos, cursor != nullptr);
  auto result = child.OnCalculateTypewriterInfo(char_pos, cursor);
  if (char_pos >= absolute_char_pos_ + GetCharCount()) {
    result.max_height =
        std::max(result.max_height,
                 absolute_position_.y_ + GetViewportRect().GetHeight());
  }
  return result;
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
MarkdownRenderNode* MarkdownLayoutNode::CreateRenderNode(
    MarkdownRenderNodeOwner* owner) {
  return owner->CreateNode<MarkdownRenderNode>();
}
MarkdownRenderNode* MarkdownLayoutNode::TakeRenderTree(
    MarkdownRenderNodeOwner* owner) {
  owner->truncation_position_.reset();
  Align({.absolute_position = absolute_position_,
         .absolute_char_pos = absolute_char_pos_});
  auto* root = BuildRenderTree(owner);
  root->rect_.SetLeft(absolute_position_.x_);
  root->rect_.SetTop(absolute_position_.y_);
  owner->SetRoot(root);
  return root;
}
MarkdownRenderNode* MarkdownLayoutNode::BuildRenderTree(
    MarkdownRenderNodeOwner* owner) {
  auto* render = CreateRenderNode(owner);
  render->SetSign(sign_);
  render->geometry_ = {layout_result_.width, layout_result_.height,
                       layout_result_.char_count, layout_result_.line_count};
  render->rect_ = layout_rect_;
  render->viewport_rect_ = GetViewportRect();
  render->rect_.SetWidth(render->viewport_rect_.GetWidth());
  render->rect_.SetHeight(render->viewport_rect_.GetHeight());
  render->absolute_position_ = absolute_position_;
  render->absolute_char_pos_ = absolute_char_pos_;
  render->borders_ = borders_;
  render->scroll_x_ = scroll_x_;
  render->clip_to_bounds_ = clip_to_bounds_;
  render->horizontal_ = layout_main_axis_ == LayoutMainAxis::kHorizontal;
  for (auto* child : layout_children_) {
    render->AppendChild(child->BuildRenderTree(owner));
  }
  return render;
}
void MarkdownLayoutNode::Align(AlignParams params) {
  OnAlign(params);
}
void MarkdownLayoutNode::OnAlign(AlignParams params) {
  absolute_position_ = params.absolute_position;
  absolute_char_pos_ = params.absolute_char_pos;
  for (auto* child : layout_children_) {
    params.absolute_position =
        absolute_position_ +
        PointF{child->layout_rect_.GetLeft(), child->layout_rect_.GetTop()};
    child->Align(params);
    params.absolute_char_pos += child->GetCharCount();
  }
}
}  // namespace serval::markdown
