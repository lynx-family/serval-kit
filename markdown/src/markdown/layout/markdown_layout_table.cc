// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_table.h"
#include "markdown/render/markdown_render_node_owner.h"

#include <algorithm>
#include <limits>
#include <numeric>
#include <vector>

#include "markdown/draw/markdown_path.h"
#include "markdown/element/markdown_context.h"
#include "markdown/render/markdown_render_table.h"
#include "markdown/utils/markdown_paragraph_text.h"
#include "markdown/utils/markdown_platform.h"

namespace serval::markdown {
namespace {
constexpr float kInfiniteLayoutSize = std::numeric_limits<float>::max();
}  // namespace

MarkdownLayoutTableCell::MarkdownLayoutTableCell(MarkdownContext* context)
    : MarkdownLayoutNode(context) {}

MarkdownLayoutTableCell::~MarkdownLayoutTableCell() = default;

void MarkdownLayoutTableCell::AppendTextToRow(std::string* row,
                                              bool has_next_cell) const {
  const auto cell_start = row->size();
  std::vector<std::string> lines;
  CollectLineTexts(&lines);
  for (const auto& line : lines) {
    row->append(line);
  }
  FinishTableCellText(row, cell_start, has_next_cell);
}

MarkdownLayoutNode::LayoutResult MarkdownLayoutTableCell::OnLayout(
    LayoutParams params) {
  if (has_definite_width_) {
    layout_params_.width = definite_width_;
    layout_params_.width_mode = tttext::LayoutMode::kDefinite;
    if (!ScrollX()) {
      params.width = definite_width_;
      params.width_mode = tttext::LayoutMode::kDefinite;
    }
  }
  auto result = MarkdownLayoutNode::OnLayout(params);
  if (params.width_mode == tttext::LayoutMode::kDefinite) {
    result.width = params.width;
  }
  return result;
}

void MarkdownLayoutTableCell::ApplyTableCellHeight(float height) {
  float offset = 0;
  const float extra_height = height - layout_result_.height;
  if (vertical_align_ == MarkdownVerticalAlign::kCenter) {
    offset = extra_height / 2;
  } else if (vertical_align_ == MarkdownVerticalAlign::kBottom) {
    offset = extra_height;
  }
  if (offset > 0) {
    for (auto* layout_child : layout_children_) {
      auto rect = layout_child->GetLayoutRect();
      rect.Offset(0, offset);
      layout_child->UpdateLayoutRect(rect);
    }
    layout_result_.baseline += offset;
  }
  layout_result_.height = height;
  layout_rect_.SetHeight(GetViewportRect().GetHeight());
}

MarkdownLayoutTableRow::MarkdownLayoutTableRow(MarkdownContext* context)
    : MarkdownLayoutNode(context) {
  SetLayoutMainAxis(LayoutMainAxis::kHorizontal);
  EnableCollapseMargin(false);
}

MarkdownLayoutTableRow::~MarkdownLayoutTableRow() = default;

void MarkdownLayoutTableRow::CollectLineEndCharIndices(
    std::vector<int32_t>* result, int32_t char_offset) const {
  if (GetLineCount() > 0) {
    result->push_back(char_offset + GetCharCount());
  }
}

void MarkdownLayoutTableRow::CollectLineTexts(
    std::vector<std::string>* result) const {
  if (GetLineCount() == 0) {
    return;
  }
  auto& row = result->emplace_back();
  for (auto* cell : layout_children_) {
    static_cast<const MarkdownLayoutTableCell*>(cell)->AppendTextToRow(
        &row, cell != layout_children_.back());
  }
  row.push_back('\n');
}

MarkdownLayoutNode::TypewriterInfo
MarkdownLayoutTableRow::OnCalculateTypewriterInfo(
    int32_t char_pos, const TypewriterCursorMetrics* cursor) const {
  auto result = MarkdownLayoutNode::OnCalculateTypewriterInfo(char_pos, cursor);
  result.max_height = std::max(
      result.max_height, absolute_position_.y_ + GetViewportRect().GetHeight());
  return result;
}

void MarkdownLayoutTableRow::ClearColumnDefiniteWidth() const {
  for (auto child = first_child_; child != nullptr; child = child->GetNext()) {
    reinterpret_cast<MarkdownLayoutTableCell*>(child)->ClearDefiniteWidth();
  }
}

void MarkdownLayoutTableRow::CollectMaxColumnWidths(
    std::vector<float>* column_widths) const {
  int32_t column_index = 0;
  for (auto* layout_child : layout_children_) {
    if (column_index >= column_widths->size()) {
      break;
    }
    auto* cell = static_cast<MarkdownLayoutTableCell*>(layout_child);
    auto rect = cell->GetLayoutRect();
    auto margins = cell->GetMargins();
    float width = rect.GetWidth() + margins.left_ + margins.right_;
    (*column_widths)[column_index] =
        std::max(width, (*column_widths)[column_index]);
    column_index++;
  }
}

void MarkdownLayoutTableRow::UpdateColumnDefiniteWidth(
    const std::vector<float>& widths) const {
  int32_t column_index = 0;
  for (auto* layout_child : layout_children_) {
    if (column_index >= widths.size()) {
      break;
    }
    auto* cell = static_cast<MarkdownLayoutTableCell*>(layout_child);
    cell->SetDefiniteWidth(widths[column_index]);
    column_index++;
  }
}

void MarkdownLayoutTableRow::UpdateCellHeight() const {
  float cell_max_height = 0;
  for (auto* layout_child : layout_children_) {
    auto* cell = static_cast<MarkdownLayoutTableCell*>(layout_child);
    auto cell_rect = cell->GetLayoutRect();
    auto margins = cell->GetMargins();
    cell_max_height =
        std::max(cell_max_height,
                 cell_rect.GetHeight() + margins.top_ + margins.bottom_);
  }
  for (auto* layout_child : layout_children_) {
    auto* cell = static_cast<MarkdownLayoutTableCell*>(layout_child);
    auto margins = cell->GetMargins();
    float cell_height = cell_max_height - margins.top_ - margins.bottom_;
    cell->ApplyTableCellHeight(cell_height);
  }
}

MarkdownLayoutNode::LayoutResult MarkdownLayoutTableRow::OnLayout(
    LayoutParams params) {
  // max lines means max row count when table layout.
  if (params.max_lines > 0) {
    params.max_lines = std::numeric_limits<int32_t>::max();
  } else {
    return {
        .overflow = true,
        .truncated = false,
    };
  }
  auto result = MarkdownLayoutNode::OnLayout(params);
  result.line_count = 1;
  return result;
}

MarkdownLayoutTable::MarkdownLayoutTable(MarkdownContext* context)
    : MarkdownLayoutNode(context) {}

MarkdownLayoutTable::~MarkdownLayoutTable() = default;

MarkdownLayoutNode::TypewriterInfo
MarkdownLayoutTable::OnCalculateTypewriterInfo(
    int32_t char_pos, const TypewriterCursorMetrics* cursor) const {
  auto result = MarkdownLayoutNode::OnCalculateTypewriterInfo(char_pos, cursor);
  const auto& row = GetTypewriterChild(char_pos, cursor != nullptr);
  result.max_height = std::max(result.max_height,
                               row.GetAbsolutePosition().y_ +
                                   row.GetViewportRect().GetHeight() +
                                   paddings_.bottom_ + borders_.bottom_.width_);
  return result;
}

void MarkdownLayoutTable::ComputeColumnWidths(std::vector<float>& column_widths,
                                              float max_width) const {
  if (min_width_ > max_width) {
    max_width = min_width_;
  }
  const float total_width =
      std::accumulate(column_widths.begin(), column_widths.end(), 0.0f);
  if (total_width > max_width) {
    auto sorted_widths = column_widths;
    std::sort(sorted_widths.begin(), sorted_widths.end());
    uint32_t large_column_start = 0;
    float rest_width = max_width;
    for (; large_column_start < sorted_widths.size(); large_column_start++) {
      const float avg_rest =
          rest_width /
          static_cast<float>(sorted_widths.size() - large_column_start);
      if (sorted_widths[large_column_start] > avg_rest) {
        break;
      }
      rest_width -= sorted_widths[large_column_start];
    }
    float max_column_width = kInfiniteLayoutSize;
    if (large_column_start < sorted_widths.size()) {
      max_column_width = rest_width / static_cast<float>(sorted_widths.size() -
                                                         large_column_start);
    }
    for (auto& column_width : column_widths) {
      column_width = std::min(column_width, max_column_width);
    }
  }

  float min_width = min_width_;
  if (min_width > total_width && column_count_ > 0) {
    const float extra =
        (min_width - total_width) / static_cast<float>(column_count_);
    for (auto& column_width : column_widths) {
      column_width += extra;
    }
  }
}

MarkdownLayoutNode::LayoutResult MarkdownLayoutTable::OnLayout(
    LayoutParams params) {
  if (GetFirstChild() == nullptr) {
    return {};
  }
  visible_row_count_ = 0;
  column_count_ = GetFirstChild()->GetChildCount();
  if (GetRowCount() <= 0 || column_count_ <= 0) {
    return {};
  }
  for (auto* child = first_child_; child != nullptr; child = child->GetNext()) {
    auto* row = reinterpret_cast<MarkdownLayoutTableRow*>(child);
    row->ClearColumnDefiniteWidth();
  }
  MarkdownLayoutNode::OnLayout(
      {.width = kInfiniteLayoutSize,
       .width_mode = tttext::LayoutMode::kAtMost,
       .height = kInfiniteLayoutSize,
       .height_mode = tttext::LayoutMode::kAtMost,
       .max_lines = std::numeric_limits<int32_t>::max(),
       .last_element = false});
  std::vector<float> column_widths(static_cast<size_t>(column_count_), 0);
  for (auto* layout_child : layout_children_) {
    auto* row = static_cast<MarkdownLayoutTableRow*>(layout_child);
    row->CollectMaxColumnWidths(&column_widths);
  }
  float content_max_width = params.width - paddings_.left_ - paddings_.right_ -
                            borders_.left_.width_ - borders_.right_.width_;
  ComputeColumnWidths(column_widths, content_max_width);
  for (auto* layout_child : layout_children_) {
    auto* row = static_cast<MarkdownLayoutTableRow*>(layout_child);
    row->UpdateColumnDefiniteWidth(column_widths);
  }
  auto result = MarkdownLayoutNode::OnLayout(params);
  for (auto* layout_child : layout_children_) {
    auto* row = static_cast<MarkdownLayoutTableRow*>(layout_child);
    row->UpdateCellHeight();
  }
  visible_row_count_ = result.line_count;
  return result;
}

bool MarkdownLayoutTable::ForceAddTruncation() {
  return text_overflow_ == MarkdownTextOverflow::kEllipsis &&
         MarkdownLayoutNode::ForceAddTruncation();
}

MarkdownRenderNode* MarkdownLayoutTableCell::CreateRenderNode(
    MarkdownRenderNodeOwner* owner) {
  auto* render = owner->CreateNode<MarkdownRenderTableCell>();
  return render;
}
MarkdownRenderNode* MarkdownLayoutTableRow::CreateRenderNode(
    MarkdownRenderNodeOwner* owner) {
  auto* render = owner->CreateNode<MarkdownRenderTableRow>();
  return render;
}
MarkdownRenderNode* MarkdownLayoutTable::CreateRenderNode(
    MarkdownRenderNodeOwner* owner) {
  auto* render = owner->CreateNode<MarkdownRenderTable>();
  render->SetInnerBottom(paddings_.bottom_ + borders_.bottom_.width_);
  return render;
}
}  // namespace serval::markdown
