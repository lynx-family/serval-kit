// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/element/markdown_page.h"

#include <algorithm>

namespace serval::markdown {
bool MarkdownPage::HasDeferredDrawable(float top, float bottom) const {
  const auto first = std::lower_bound(
      deferred_drawable_regions_.begin(), deferred_drawable_regions_.end(), top,
      [this](uint32_t index, float y) {
        return GetRegionRect(index).GetBottom() < y;
      });
  return first != deferred_drawable_regions_.end() &&
         GetRegionRect(*first).GetTop() <= bottom;
}

std::vector<ScrollState> MarkdownPage::GetScrollState() const {
  std::vector<ScrollState> state;
  for (uint32_t i = 0; i < regions_.size(); i++) {
    auto* region = regions_[i].get();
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
    auto* region = regions_[state.index_].get();
    if (region->scroll_x_ && region->element_->GetType() == state.type_) {
      region->scroll_x_offset_ = state.scroll_offset_;
    }
  }
}
}  // namespace serval::markdown
