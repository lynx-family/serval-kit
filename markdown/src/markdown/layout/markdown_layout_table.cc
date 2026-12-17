// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_table.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>

#include "markdown/layout/markdown_layout_paragraph.h"
#include "markdown/render/markdown_render_block.h"

namespace serval::markdown {
namespace {

// Satisfy narrow columns first and divide the remaining width equally among
// the columns that still need to wrap. Keep the original column order.
float FitColumns(std::vector<float>& widths, float budget, float minimum) {
  float total = std::accumulate(widths.begin(), widths.end(), 0.f);
  if (total > budget) {
    auto sorted = widths;
    std::sort(sorted.begin(), sorted.end());
    float remaining = budget;
    size_t count = sorted.size();
    for (float width : sorted) {
      const float share = remaining / count;
      if (width > share) {
        for (auto& column : widths) {
          column = std::min(column, share);
        }
        break;
      }
      remaining -= width;
      --count;
    }
    return budget;
  }
  if (total < minimum) {
    const float extra = (minimum - total) / widths.size();
    for (auto& column : widths) {
      column += extra;
    }
    return minimum;
  }
  return total;
}

}  // namespace

float LayoutTableCell::GetMaxIntrinsicWidth(LayoutConstraints limits) {
  if (box_style_.max_width_ > 0) {
    limits.width_ = std::min(limits.width_, box_style_.max_width_);
  }
  float width = 0;
  for (auto* child = GetFirstChild(); child; child = child->GetNext()) {
    auto& paragraph = *static_cast<LayoutParagraph*>(child);
    width = std::max(width, paragraph.GetMaxIntrinsicWidth(limits));
  }
  if (box_style_.max_width_ > 0) {
    width = std::min(width, box_style_.max_width_);
  }
  return width + HorizontalInsets();
}

void LayoutTable::ApplyRenderStyle(RenderBlock& block) const {
  LayoutBlock::ApplyRenderStyle(block);
  const float bottom = ContentInsets().bottom_;
  block.table_rows_.reserve(GetLayoutBox().line_count_);
  for (auto* node = GetFirstChild(); node; node = node->GetNext()) {
    const auto& row = *static_cast<const LayoutTableRow*>(node);
    if (row.IsDirty()) {
      break;
    }
    const auto& box = row.GetLayoutBox();
    if (box.placed_) {
      block.table_rows_.push_back(
          {box.char_range_.end_, box.border_rect_.GetBottom() + bottom});
    }
  }
}

void LayoutTable::LayoutChildren(LayoutContent& content,
                                 const LayoutConstraints& limits,
                                 const LayoutEdges& insets) {
  // Only rows within the document's line budget participate in column sizing.
  auto* end = GetFirstChild();
  std::vector<float> column_insets;
  float row_insets = 0;
  for (; end && (limits.remaining_lines_ < 0 ||
                 end->GetIndexInParent() < limits.remaining_lines_);
       end = end->GetNext()) {
    const auto& row = *static_cast<const LayoutTableRow*>(end);
    row_insets = std::max(row_insets, row.HorizontalInsets());
    if (static_cast<size_t>(row.GetChildCount()) > column_insets.size()) {
      column_insets.resize(row.GetChildCount());
    }
    for (auto* node = row.GetFirstChild(); node; node = node->GetNext()) {
      const auto& cell = *static_cast<const LayoutTableCell*>(node);
      auto& fixed = column_insets[cell.GetIndexInParent()];
      fixed = std::max(fixed, cell.HorizontalInsets());
    }
  }
  if (column_insets.empty()) {
    return;
  }

  // Scrolling expands the column budget. Resources still use the viewport.
  float width = limits.width_;
  if (scroll_x_) {
    width = box_style_.max_width_ > 0 ? box_style_.max_width_
                                      : std::numeric_limits<float>::max();
  }
  const float fixed =
      std::accumulate(column_insets.begin(), column_insets.end(), row_insets);
  const float budget = width - fixed;
  if (budget <= 0) {
    content.overflow_ = true;
    return;
  }
  const float minimum = std::clamp(box_style_.min_width_ - fixed, 0.f, budget);
  column_widths_.assign(column_insets.size(), 0);
  for (auto* row = GetFirstChild(); row != end; row = row->GetNext()) {
    for (auto* node = row->GetFirstChild(); node; node = node->GetNext()) {
      auto& cell = *static_cast<LayoutTableCell*>(node);
      const auto column = cell.GetIndexInParent();
      const float demand =
          cell.GetMaxIntrinsicWidth(limits) - column_insets[column];
      column_widths_[column] = std::max(column_widths_[column], demand);
    }
  }
  const float used = FitColumns(column_widths_, budget, minimum);
  for (size_t i = 0; i < column_insets.size(); ++i) {
    column_widths_[i] += column_insets[i];
  }
  auto rows = limits;
  rows.width_ = fixed + used;
  // An entirely empty grid has no intrinsic width and consumes no lines.
  if (rows.width_ > 0) {
    LayoutBlock::LayoutChildren(content, rows, insets);
  }
}

void LayoutTableRow::LayoutChildren(LayoutContent& content,
                                    const LayoutConstraints& limits,
                                    const LayoutEdges& insets) {
  const auto& table = *static_cast<const LayoutTable*>(GetParent());
  const auto& widths = table.column_widths_;
  auto available = limits;
  // The row costs one document line, regardless of wrapping inside its cells.
  available.remaining_lines_ = -1;
  for (auto* node = GetFirstChild(); node; node = node->GetNext()) {
    auto& cell = *static_cast<LayoutTableCell*>(node);
    available.width_ = widths[cell.GetIndexInParent()];
    const auto result = cell.LayoutSubtree(
        available, box_.char_range_.start_ + content.char_count_);
    content.char_count_ += result.char_count_;
    const auto& box = cell.box_;
    content.height_ = std::max(content.height_, box.border_rect_.GetHeight());
    content.overflow_ |= box.overflow_;
  }
  if (content.height_ == 0 && content.overflow_) {
    return;
  }

  float x = insets.left_;
  for (auto* node = GetFirstChild(); node; node = node->GetNext()) {
    auto& cell = *static_cast<LayoutTableCell*>(node);
    auto& box = cell.box_;
    const float width = widths[cell.GetIndexInParent()];
    const float extra = content.height_ - box.border_rect_.GetHeight();
    float offset = 0;
    if (cell.vertical_align_ == MarkdownVerticalAlign::kCenter) {
      offset = extra / 2;
    } else if (cell.vertical_align_ == MarkdownVerticalAlign::kBottom) {
      offset = extra;
    }
    // Empty cells still own their background and grid edges.
    box.placed_ = true;
    box.border_rect_ = {x, insets.top_, width, content.height_};
    box.scroll_width_ = width;
    box.content_rect_.Offset(0, offset);
    if (offset != 0) {
      for (auto* child = cell.GetFirstChild(); child;
           child = child->GetNext()) {
        auto& child_box = static_cast<LayoutBlock*>(child)->box_;
        if (child_box.placed_) {
          child_box.border_rect_.Offset(0, offset);
        }
      }
    }
    x += width;
  }
  content.width_ = x - insets.left_;
  content.line_count_ = 1;
  // The table reports its body-cell policy even when only the header fits.
  content.last_text_overflow_ = table.text_overflow_;
}

void LayoutTableCell::LayoutChildren(LayoutContent& content,
                                     const LayoutConstraints& limits,
                                     const LayoutEdges& insets) {
  // Round only the text constraint, keeping fractional column boundaries.
  auto text = limits;
  text.width_ = std::ceil(limits.width_);
  LayoutBlock::LayoutChildren(content, text, insets);
}

}  // namespace serval::markdown
