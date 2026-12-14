// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_tree.h"

#include <utility>

namespace serval::markdown {
namespace {

void SetPaddingAndMaxWidth(LayoutBoxStyle& box,
                           const MarkdownBlockStylePart& block) {
  box.padding_ = {block.padding_top_, block.padding_right_,
                  block.padding_bottom_, block.padding_left_};
  box.max_width_ = block.max_width_;
}

}  // namespace

MarkdownLayoutTree::MarkdownLayoutTree() {
  nodes_.push_back(std::make_unique<LayoutBlock>(MarkdownSyntaxType::kSource));
}

const LayoutBox& MarkdownLayoutTree::Layout(
    const LayoutConstraints& constraints) {
  return GetRoot()->Layout(constraints);
}

std::unique_ptr<MarkdownRenderTree> MarkdownLayoutTree::BuildRenderTree()
    const {
  const auto* root = GetRoot();
  const auto& box = root->GetLayoutBox();
  auto tree = std::make_unique<MarkdownRenderTree>(box.border_rect_,
                                                   root->GetCharRange());
  if (!box.placed_) {
    return tree;
  }
  auto& render_root = *tree->GetRoot();
  root->ApplyRenderStyle(render_root);
  render_root.content_width_ = box.scroll_width_;

  struct Frame {
    const LayoutNode* next;
    RenderBlock& parent;
    PointF offset;
  };
  std::vector<Frame> stack{{root->GetFirstChild(), render_root, {}}};
  while (!stack.empty()) {
    auto& frame = stack.back();
    if (!frame.next) {
      stack.pop_back();
      continue;
    }
    const auto* block = static_cast<const LayoutBlock*>(frame.next);
    frame.next = block->GetNext();
    if (!block->GetLayoutBox().placed_) {
      continue;
    }
    auto offset = frame.offset;
    auto* child_parent = block->AppendRenderNode(*tree, frame.parent, offset);
    if (child_parent && block->GetFirstChild()) {
      stack.push_back({block->GetFirstChild(), *child_parent, offset});
    }
  }
  return tree;
}

void MarkdownLayoutTree::AppendNode(LayoutNode& parent,
                                    std::unique_ptr<LayoutNode> node) {
  node->id_ = nodes_.size();
  node->index_in_parent_ = parent.GetChildCount();
  nodes_.push_back(std::move(node));
  parent.AppendChild(nodes_.back().get());
}

LayoutSplit* MarkdownLayoutTree::AppendSplit(LayoutNode* parent,
                                             const MarkdownSplitStyle& style) {
  auto* split = AppendChild<LayoutSplit>(parent);
  const auto& block = style.block_;
  SetPaddingAndMaxWidth(split->box_style_, block);
  split->box_style_.margin_ = {block.margin_top_, block.margin_right_,
                               block.margin_bottom_, block.margin_left_};
  // The existing style API supplies the separator stroke via border properties.
  const auto& stroke = style.border_;
  split->line_style_ = {stroke.border_width_, stroke.border_color_,
                        stroke.border_radius_, 0,
                        stroke.border_type_ == MarkdownBorderType::kSolid
                            ? MarkdownLineType::kSolid
                            : MarkdownLineType::kNone};
  return split;
}

LayoutTableBuilder::LayoutTableBuilder(
    MarkdownLayoutTree& tree, LayoutNode* parent, const MarkdownStyle& style,
    std::vector<MarkdownTextAlign> column_aligns)
    : tree_(tree),
      style_(style),
      table_(tree.AppendChild<LayoutTable>(parent)) {
  const auto& source = style.table_;
  const auto& block = source.block_;
  auto& box = table_->box_style_;
  table_->column_aligns_ = std::move(column_aligns);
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

LayoutTableRow* LayoutTableBuilder::AppendRow(bool is_header) {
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

LayoutTableCell* LayoutTableBuilder::AppendCell(LayoutTableRow* row,
                                                MarkdownTextAlign align) {
  auto* cell = tree_.AppendChild<LayoutTableCell>(row);
  const size_t column = cell->GetIndexInParent();
  const bool header = row->IsHeader();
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
  }

  if (align == MarkdownTextAlign::kUndefined &&
      column < table_->column_aligns_.size()) {
    align = table_->column_aligns_[column];
  }
  if (align == MarkdownTextAlign::kUndefined) {
    align = header ? style_.table_header_.base_.text_align_
                   : style_.table_cell_.base_.text_align_;
  }
  cell->align_ = align;
  cell->vertical_align_ = header ? style_.table_header_.align_.vertical_align_
                                 : style_.table_cell_.align_.vertical_align_;
  return cell;
}

LayoutParagraph* LayoutTableBuilder::AppendParagraph(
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
