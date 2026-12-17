// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/parser/builder/markdown_layout_table_builder.h"

#include <utility>

#include "markdown/layout/markdown_layout_tree.h"

namespace serval::markdown {
namespace {

void SetPaddingAndMaxWidth(LayoutBoxStyle& box,
                           const MarkdownBlockStylePart& block) {
  box.padding_ = {block.padding_top_, block.padding_right_,
                  block.padding_bottom_, block.padding_left_};
  box.max_width_ = block.max_width_;
}

MarkdownTextAlign ResolveCellAlign(MarkdownTextAlign cell,
                                   MarkdownTextAlign column,
                                   MarkdownTextAlign fallback) {
  if (cell != MarkdownTextAlign::kUndefined) {
    return cell;
  }
  return column != MarkdownTextAlign::kUndefined ? column : fallback;
}

}  // namespace

MarkdownLayoutTableBuilder::MarkdownLayoutTableBuilder(
    MarkdownLayoutTree& tree, LayoutNode* parent, const MarkdownStyle& style,
    std::vector<MarkdownTextAlign> column_aligns)
    : tree_(tree),
      style_(style),
      table_(tree.AppendChild<LayoutTable>(parent)) {
  const auto& source = style.table_;
  const auto& block = source.block_;
  auto& box = table_->box_style_;
  table_->column_aligns_ = std::move(column_aligns);
  table_->text_overflow_ = style.table_cell_.base_.text_overflow_;
  table_->scroll_x_ = source.scroll_.scroll_x_;
  SetPaddingAndMaxWidth(box, block);
  box.margin_ = {block.margin_top_, block.margin_right_, block.margin_bottom_,
                 block.margin_left_};
  box.min_width_ = block.min_width_;
  box.border_radius_ = source.border_.border_radius_;

  const auto& table = source.table_;
  if (table.table_background_ == MarkdownTableBackground::kSolid) {
    table_->background_color_ = table.background_color_;
  }

  const float width = source.border_.border_width_;
  if (table.table_border_ == MarkdownTableBorder::kFullRect) {
    box.border_width_ = {width, width, width, width};
    box.border_color_ = source.border_.border_color_;
    const auto split = table.table_split_;
    if (split == MarkdownTableSplit::kAll ||
        split == MarkdownTableSplit::kHorizontal) {
      row_top_width_ = width;
    }
    if (split == MarkdownTableSplit::kAll ||
        split == MarkdownTableSplit::kVertical) {
      cell_left_width_ = width;
    }
  } else if (table.table_border_ == MarkdownTableBorder::kUnderline) {
    row_bottom_width_ = width;
  }
}

LayoutTableRow* MarkdownLayoutTableBuilder::AppendRow(bool is_header) {
  auto* row = tree_.AppendChild<LayoutTableRow>(table_, is_header);
  if (style_.table_.table_.table_background_ !=
      MarkdownTableBackground::kChessBoard) {
    const auto& base =
        is_header ? style_.table_header_.base_ : style_.table_cell_.base_;
    row->background_color_ = base.background_color_;
  }
  auto& box = row->box_style_;
  box.border_color_ = style_.table_.border_.border_color_;
  box.border_width_.top_ = row->GetIndexInParent() == 0 ? 0 : row_top_width_;
  box.border_width_.bottom_ = row_bottom_width_;
  return row;
}

LayoutTableCell* MarkdownLayoutTableBuilder::AppendCell(
    LayoutTableRow* row, MarkdownTextAlign align) {
  return AppendCell(row, align, row->IsHeader());
}

LayoutTableCell* MarkdownLayoutTableBuilder::AppendCell(LayoutTableRow* row,
                                                        MarkdownTextAlign align,
                                                        bool header) {
  const auto& base =
      header ? style_.table_header_.base_ : style_.table_cell_.base_;
  auto* cell = tree_.AppendChild<LayoutTableCell>(row);
  const size_t column = cell->GetIndexInParent();
  auto& box = cell->box_style_;
  SetPaddingAndMaxWidth(
      box, header ? style_.table_header_.block_ : style_.table_cell_.block_);
  box.border_color_ = style_.table_.border_.border_color_;
  box.border_width_.left_ = column == 0 ? 0 : cell_left_width_;

  const auto& table = style_.table_.table_;
  if (table.table_background_ == MarkdownTableBackground::kChessBoard) {
    // Both colors replace the header or body fill, including transparent colors.
    cell->background_color_ = (row->GetIndexInParent() + column) % 2 == 0
                                  ? table.background_color_
                                  : table.alt_color_;
  } else if (!row->background_color_) {
    cell->background_color_ = base.background_color_;
  }

  const auto& columns = table_->column_aligns_;
  const auto column_align =
      column < columns.size() ? columns[column] : MarkdownTextAlign::kUndefined;
  cell->align_ = ResolveCellAlign(align, column_align, base.text_align_);
  cell->vertical_align_ = header ? style_.table_header_.align_.vertical_align_
                                 : style_.table_cell_.align_.vertical_align_;
  return cell;
}

LayoutParagraph* MarkdownLayoutTableBuilder::AppendParagraph(
    LayoutTableCell* cell, const tttext::ParagraphStyle& style) {
  auto* paragraph = tree_.AppendChild<LayoutParagraph>(cell, style);
  // Resolve alignment once, before Textra lays out the individual lines.
  using Align = tttext::ParagraphHorizontalAlignment;
  auto& target = paragraph->paragraph_style_;
  switch (cell->align_) {
    case MarkdownTextAlign::kLeft:
      target.SetHorizontalAlign(Align::kLeft);
      break;
    case MarkdownTextAlign::kCenter:
      target.SetHorizontalAlign(Align::kCenter);
      break;
    case MarkdownTextAlign::kRight:
      target.SetHorizontalAlign(Align::kRight);
      break;
    case MarkdownTextAlign::kJustify:
      target.SetHorizontalAlign(Align::kJustify);
      break;
    case MarkdownTextAlign::kStart:
      target.SetHorizontalAlign(Align::kStart);
      break;
    case MarkdownTextAlign::kEnd:
      target.SetHorizontalAlign(Align::kEnd);
      break;
    case MarkdownTextAlign::kUndefined:
      break;
  }
  return paragraph;
}

}  // namespace serval::markdown
