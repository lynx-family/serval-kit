// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_node_owner.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "markdown/element/markdown_drawable.h"

namespace serval::markdown {
namespace {
using ScrollNodes = std::unordered_map<int, MarkdownRenderNode*>;

void CollectScrollNodes(MarkdownRenderNode* node, ScrollNodes& nodes) {
  if (node == nullptr) {
    return;
  }
  if (node->ScrollX() && node->GetSign() != 0) {
    auto [it, inserted] = nodes.emplace(node->GetSign(), node);
    if (!inserted) {
      it->second = nullptr;  // The sign identifies more than one scroller.
    }
  }
  for (auto* child = node->GetFirstChild(); child; child = child->GetNext()) {
    CollectScrollNodes(child, nodes);
  }
}
}  // namespace

MarkdownRenderNodeOwner::ScrollState MarkdownRenderNodeOwner::GetScrollState()
    const {
  ScrollNodes nodes;
  CollectScrollNodes(root_, nodes);
  ScrollState state;
  for (const auto& [sign, node] : nodes) {
    if (node != nullptr) {
      state.emplace(sign, node->GetScrollXOffset());
    }
  }
  return state;
}

void MarkdownRenderNodeOwner::ApplyScrollState(const ScrollState& state) {
  if (state.empty()) {
    return;
  }
  ScrollNodes nodes;
  CollectScrollNodes(root_, nodes);
  for (const auto& [sign, offset] : state) {
    auto it = nodes.find(sign);
    if (it != nodes.end() && it->second != nullptr) {
      it->second->SetScrollXOffset(offset);
    }
  }
}

const MarkdownRenderNodeOwner::Link*
MarkdownRenderNodeOwner::GetLinkByTouchPosition(PointF point) const {
  if (links_.empty()) {
    return nullptr;
  }
  if (root_ == nullptr || root_->GetLineCount() == 0) {
    return nullptr;
  }
  const auto range = root_->GetCharRangeByPoint(
      point, MarkdownRenderNode::CharRangeType::kChar);
  for (const auto& link : links_) {
    if (range.start_ >= link.char_range_.start_ &&
        range.start_ < link.char_range_.end_) {
      return &link;
    }
  }
  return nullptr;
}

Range MarkdownRenderNodeOwner::GetCharRangeByViewRect(RectF view_rect) const {
  if (root_ == nullptr || root_->GetLineCount() == 0) {
    return {};
  }
  const auto origin = root_->GetAbsolutePosition();
  const PointF start = PointF{view_rect.GetLeft(), view_rect.GetTop()} - origin;
  const PointF end =
      PointF{view_rect.GetRight(), view_rect.GetBottom()} - origin;
  const auto touch_start = root_->GetCharRangeByPoint(
      start, MarkdownRenderNode::CharRangeType::kChar);
  const auto touch_end =
      root_->GetCharRangeByPoint(end, MarkdownRenderNode::CharRangeType::kChar);
  return {touch_start.start_, touch_end.end_};
}

std::vector<const MarkdownRenderNodeOwner::Link*>
MarkdownRenderNodeOwner::GetLinksByViewRect(RectF view_rect) const {
  if (links_.empty()) {
    return {};
  }
  const auto range = GetCharRangeByViewRect(view_rect);
  if (range.start_ == range.end_) {
    return {};
  }
  std::vector<const Link*> result;
  for (const auto& link : links_) {
    if (range.start_ >= link.char_range_.end_ ||
        range.end_ <= link.char_range_.start_) {
      continue;
    }
    result.push_back(&link);
  }
  return result;
}

const MarkdownRenderNodeOwner::Image*
MarkdownRenderNodeOwner::GetImageByTouchPosition(PointF point) const {
  if (images_.empty()) {
    return nullptr;
  }
  if (root_ == nullptr || root_->GetLineCount() == 0) {
    return nullptr;
  }
  const auto range = root_->GetCharRangeByPoint(
      point, MarkdownRenderNode::CharRangeType::kChar);
  for (const auto& image : images_) {
    if (range.start_ == image.char_index_) {
      return &image;
    }
  }
  return nullptr;
}

std::vector<const MarkdownRenderNodeOwner::Image*>
MarkdownRenderNodeOwner::GetImageByViewRect(RectF view_rect) const {
  if (images_.empty()) {
    return {};
  }
  const auto range = GetCharRangeByViewRect(view_rect);
  std::vector<const Image*> result;
  for (const auto& image : images_) {
    if (image.char_index_ >= range.start_ && image.char_index_ < range.end_) {
      result.push_back(&image);
    }
  }
  return result;
}

std::vector<std::string> MarkdownRenderNodeOwner::GetAllImageUrl() const {
  std::vector<std::string> result;
  result.reserve(images_.size());
  for (const auto& image : images_) {
    result.push_back(image.url_);
  }
  return result;
}

PointF MarkdownRenderNodeOwner::GetElementOrigin(int32_t char_index,
                                                 bool is_block) const {
  if (root_ == nullptr || root_->GetLineCount() == 0) {
    return {};
  }
  std::vector<RectF> rects;
  root_->GetSelectionRectByCharPos(
      &rects, char_index, char_index + 1,
      MarkdownRenderNode::RectType::kCharBounding,
      MarkdownRenderNode::RectCoordinate::kAbsolute);
  return rects.empty() ? PointF{}
                       : PointF{is_block ? 0.f : rects.front().GetLeft(),
                                rects.front().GetTop()};
}

PointF MarkdownRenderNodeOwner::GetInlineViewOrigin(std::string_view id) const {
  for (const auto& view : inline_views_) {
    if (view.id_ == id) {
      return GetElementOrigin(view.char_index_, view.is_block_view_);
    }
  }
  return truncation_delegate_ != nullptr && truncation_id_ == id
             ? GetTruncationOrigin()
             : PointF{};
}

PointF MarkdownRenderNodeOwner::GetTruncationOrigin() const {
  if (root_ == nullptr || !HasTruncationView()) {
    return {};
  }
  const auto* node = truncation_position_->node;
  return node->GetAbsolutePosition() + PointF{node->GetScrollXOffset(), 0} +
         truncation_position_->origin;
}

std::vector<std::pair<std::string, PointF>>
MarkdownRenderNodeOwner::GetAllInlineViewOrigin() const {
  std::vector<std::pair<std::string, PointF>> result;
  result.reserve(inline_views_.size() + 1);
  for (const auto& view : inline_views_) {
    result.emplace_back(
        view.id_, GetElementOrigin(view.char_index_, view.is_block_view_));
  }
  if (truncation_delegate_ != nullptr) {
    const auto origin = GetTruncationOrigin();
    if (!(origin == PointF{})) {
      result.emplace_back(truncation_id_, origin);
    }
  }
  return result;
}

std::vector<std::string> MarkdownRenderNodeOwner::GetAllInlineViewId() const {
  std::vector<std::string> result;
  result.reserve(inline_views_.size() + 1);
  for (const auto& view : inline_views_) {
    result.push_back(view.id_);
  }
  if (truncation_delegate_ != nullptr) {
    result.push_back(truncation_id_);
  }
  return result;
}

std::vector<std::string> MarkdownRenderNodeOwner::GetVisibleInlineViews(
    int32_t animation_step, bool content_complete) const {
  if (root_ == nullptr || root_->GetLineCount() == 0) {
    return {};
  }
  const int32_t char_count = root_->GetCharCount();
  animation_step = std::min(animation_step, char_count);
  const int32_t char_end = root_->GetAbsoluteCharPos() + animation_step;
  std::vector<std::string> result;
  for (const auto& view : inline_views_) {
    if (view.char_index_ < char_end) {
      result.push_back(view.id_);
    }
  }
  if (!cursor_id_.empty() &&
      (!content_complete || animation_step < char_count)) {
    result.push_back(cursor_id_);
  }
  if (animation_step >= char_count && HasTruncationView()) {
    result.push_back(truncation_id_);
  }
  return result;
}

void MarkdownRenderNodeOwner::AlignChildViews() const {
  for (const auto& view : inline_views_) {
    if (view.view_ != nullptr) {
      const auto origin =
          GetElementOrigin(view.char_index_, view.is_block_view_);
      view.view_->Align(origin.x_, origin.y_);
    }
  }
  for (const auto& image : images_) {
    if (image.image_ != nullptr) {
      const auto origin = GetElementOrigin(image.char_index_);
      image.image_->Align(origin.x_, origin.y_);
    }
  }
  if (truncation_delegate_ != nullptr) {
    const auto origin = GetTruncationOrigin();
    truncation_delegate_->Align(origin.x_, origin.y_);
  }
}

void MarkdownRenderNodeOwner::UpdateInlineViewBounds(
    const MarkdownRenderNode* node, int32_t animation_step) const {
  node = node == nullptr ? root_ : node;
  if (node == nullptr) {
    return;
  }
  const int32_t char_end = root_->GetAbsoluteCharPos() +
                           std::min(animation_step, root_->GetCharCount());
  const auto update_bounds = [](MarkdownDrawable* view, PointF origin) {
    view->SetBounds(RectF::MakeLTWH(origin.x_, origin.y_, view->GetAdvance(),
                                    view->GetDescent() - view->GetAscent()));
  };
  for (const auto& view : inline_views_) {
    if (view.view_ == nullptr ||
        (node != root_ && (view.char_index_ < node->GetAbsoluteCharPos() ||
                           view.char_index_ >= node->GetAbsoluteCharPos() +
                                                   node->GetCharCount()))) {
      continue;
    }
    if (view.char_index_ < char_end) {
      update_bounds(view.view_.get(),
                    GetElementOrigin(view.char_index_, view.is_block_view_));
    } else {
      view.view_->SetBounds(RectF::MakeEmpty());
    }
  }
  if (truncation_delegate_ != nullptr) {
    const auto* target =
        HasTruncationView() ? truncation_position_->node : nullptr;
    const bool contains_target =
        target != nullptr &&
        (target == node ||
         (target->GetAbsoluteCharPos() >= node->GetAbsoluteCharPos() &&
          target->GetAbsoluteCharPos() <
              node->GetAbsoluteCharPos() + node->GetCharCount()));
    if (node == root_ || contains_target) {
      if (target != nullptr && animation_step >= root_->GetCharCount()) {
        update_bounds(truncation_delegate_.get(), GetTruncationOrigin());
      } else {
        truncation_delegate_->SetBounds(RectF::MakeEmpty());
      }
    }
  }
}
}  // namespace serval::markdown
