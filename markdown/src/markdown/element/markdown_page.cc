// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/element/markdown_page.h"
namespace serval::markdown {
void MarkdownPage::AddRegion(std::unique_ptr<MarkdownPageRegion> region) {
  const auto origin = root_.content_offset_;
  region->offset_ = {region->rect_.GetLeft() - origin.x_,
                     region->rect_.GetTop() - origin.y_};
  IndexRegion(*root_.children_.emplace_back(std::move(region)), origin);
}

void MarkdownPage::IndexRegion(MarkdownPageRegion& region, PointF origin) {
  origin = region.Align(origin);
  if (!region.IsBlock()) {
    regions_.push_back(&region);
    return;
  }
  auto& block = static_cast<MarkdownPageBlockRegion&>(region);
  if (block.border_)
    block_borders_.push_back(block.border_.get());
  origin += block.content_offset_;
  if (block.marker_) {
    block.marker_->Align(origin);
    if (block.standalone_marker_)
      regions_.push_back(block.marker_.get());
  }
  for (auto& child : block.children_)
    IndexRegion(*child, origin);
}

std::vector<ScrollState> MarkdownPage::GetScrollState() const {
  std::vector<ScrollState> state;
  for (uint32_t i = 0; i < regions_.size(); i++) {
    auto* region = regions_[i];
    if (region->scroll_x_) {
      state.emplace_back(ScrollState{i, region->element_->GetType(),
                                     region->scroll_x_offset_});
    }
  }
  return state;
}
void MarkdownPage::ApplyScrollState(const std::vector<ScrollState>& states) {
  for (auto& state : states) {
    if (state.index_ >= regions_.size()) {
      break;
    }
    auto* region = regions_[state.index_];
    if (region->scroll_x_ && region->element_->GetType() == state.type_) {
      region->scroll_x_offset_ = state.scroll_offset_;
    }
  }
}
}  // namespace serval::markdown
