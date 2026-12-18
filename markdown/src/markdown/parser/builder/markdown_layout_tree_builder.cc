// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/parser/builder/markdown_layout_tree_builder.h"

#include <algorithm>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "markdown/element/markdown_context.h"
#include "markdown/parser/builder/markdown_layout_inline_builder.h"
#include "markdown/parser/builder/markdown_layout_table_builder.h"
#include "markdown/parser/embed/markdown_parser_embed.h"
#include "markdown/style/markdown_gradient.h"
#include "markdown/style/markdown_style_initializer.h"

namespace serval::markdown {
namespace {

using Type = MarkdownDomType;

LayoutEdges BlockMargins(const MarkdownBlockStylePart& block) {
  return {block.margin_top_, block.margin_right_, block.margin_bottom_,
          block.margin_left_};
}

void SetBox(LayoutBlock* target, const MarkdownBlockStylePart& block,
            uint32_t background = MarkdownStyleInitializer::COLOR_UNDEFINED) {
  if (background != MarkdownStyleInitializer::COLOR_UNDEFINED) {
    target->background_color_ = background;
  }
  auto& box = target->box_style_;
  box.margin_ = BlockMargins(block);
  box.padding_ = {block.padding_top_, block.padding_right_,
                  block.padding_bottom_, block.padding_left_};
  box.min_width_ = block.min_width_;
  box.max_width_ = block.max_width_;
}

void SetParagraphBox(LayoutParagraph& paragraph,
                     const MarkdownBaseStylePart& base,
                     const MarkdownBlockStylePart& block,
                     const MarkdownBorderStylePart& border) {
  SetBox(&paragraph, block, base.background_color_);
  auto& box = paragraph.box_style_;
  if (border.border_type_ == MarkdownBorderType::kSolid) {
    const auto width = border.border_width_;
    box.border_width_ = {width, width, width, width};
    box.border_color_ = border.border_color_;
  }
  box.border_radius_ = border.border_radius_;
}

template <typename T>
T MarkerType(T type, int32_t level) {
  return type == T::kMixed ? static_cast<T>(level % static_cast<int>(T::kMixed))
                           : type;
}

LayoutTableRow* AppendDomRow(MarkdownLayoutTableBuilder& builder,
                             const MarkdownDomNode& row) {
  bool has_header = false;
  bool has_body = false;
  for (auto* node = row.GetFirstChild(); node; node = node->GetNext()) {
    const auto& cell = static_cast<const MarkdownDomTableCell&>(*node);
    has_header |= cell.IsHeader();
    has_body |= !cell.IsHeader();
  }
  auto* layout_row = builder.AppendRow(has_header && !has_body);
  layout_row->SetSourceRange(row.GetSourceRange());
  if (has_header && has_body) {
    // Mixed rows need independent fills, including transparent cells.
    layout_row->background_color_ = 0;
  }
  return layout_row;
}

// Markers and lines have no measured geometry yet. Use their configured sizes.
bool DrawsMarker(const LayoutListItem& item) {
  if (!item.HasVisibleMarker()) {
    return false;
  }
  const auto& content = item.marker_->content_;
  if (const auto* bullet =
          std::get_if<MarkdownUnorderedListMarkerStyle>(&content)) {
    return bullet->size_.width_ > 0;
  }
  if (const auto* task = std::get_if<LayoutListMarker::Task>(&content)) {
    return task->style_.width_ > 0;
  }
  return std::get<LayoutListMarker::Ordered>(content).style_.GetTextSize() > 0;
}

bool DrawsContent(const LayoutBlock& block) {
  if (block.HasBoxDecoration()) {
    return true;
  }
  switch (block.GetType()) {
    case LayoutNodeType::kParagraph:
    case LayoutNodeType::kTable:  // Keep the grid's internal spacing intact.
      return block.GetFirstChild() != nullptr;
    case LayoutNodeType::kListItem:
      return DrawsMarker(static_cast<const LayoutListItem&>(block));
    case LayoutNodeType::kQuote:
      return static_cast<const LayoutQuote&>(block)
          .line_style_.line_.IsEnabled();
    case LayoutNodeType::kSplit:
      return static_cast<const LayoutSplit&>(block).line_style_.IsEnabled();
    default:
      return false;
  }
}

void ClearSpacing(LayoutBlock& block, bool top) {
  auto& box = block.box_style_;
  if (top) {
    box.margin_.top_ = 0;
    box.padding_.top_ = 0;
  } else {
    box.margin_.bottom_ = 0;
    box.padding_.bottom_ = 0;
    block.space_after_ = 0;
  }
}

void TrimEdge(LayoutBlock* root, bool top) {
  // The root owns View padding. Start at its first or last child.
  auto* block = root;
  for (;;) {
    auto* next = top ? block->GetFirstChild() : block->GetLastChild();
    while (!next && block != root) {
      // Clear the other edge of an empty subtree before visiting its sibling.
      ClearSpacing(*block, !top);
      next = top ? block->GetNext() : block->GetPrevious();
      block = static_cast<LayoutBlock*>(block->GetParent());
    }
    if (!next) {
      return;
    }
    block = static_cast<LayoutBlock*>(next);
    ClearSpacing(*block, top);
    if (DrawsContent(*block)) {
      return;
    }
  }
}

bool StartsListItem(const LayoutParagraph& paragraph) {
  // Spacing and reference badges leave the first character offset at zero.
  for (auto* run = paragraph.GetLastChild(); run; run = run->GetPrevious()) {
    if (run->GetType() != LayoutNodeType::kPlaceholder ||
        !static_cast<const LayoutPlaceholder*>(run)->IsGhost()) {
      return false;
    }
  }
  // The line beside the marker can be inside a quote or another group.
  for (const LayoutNode* block = &paragraph; block->GetParent();
       block = block->GetParent()) {
    for (auto* prev = block->GetPrevious(); prev; prev = prev->GetPrevious()) {
      const bool empty_paragraph =
          prev->GetType() == LayoutNodeType::kParagraph &&
          !prev->GetFirstChild();
      if (prev->GetType() != LayoutNodeType::kSplit && !empty_paragraph) {
        return false;
      }
    }
    const auto* parent = block->GetParent();
    if (parent->GetType() == LayoutNodeType::kListItem &&
        static_cast<const LayoutListItem*>(parent)->HasVisibleMarker()) {
      return true;
    }
  }
  return false;
}

}  // namespace

struct MarkdownLayoutTreeBuilder::BlockFrame {
  MarkdownDomNode* next;
  LayoutBlock* parent;
  const MarkdownBaseStylePart* base;
  const MarkdownDomList* list{nullptr};
  int32_t list_level{-1};
  int32_t item_index{-1};
};

MarkdownLayoutTreeBuilder::MarkdownLayoutTreeBuilder(MarkdownLayoutTree& tree,
                                                     const MarkdownStyle& style,
                                                     MarkdownContext* context)
    : tree_(tree), style_(style), context_(context) {}

std::unique_ptr<MarkdownLayoutTree> MarkdownLayoutTreeBuilder::Build(
    MarkdownDomNode* root, const MarkdownStyle& style, MarkdownContext* context,
    Range content_range) {
  if (!root) {
    return nullptr;
  }
  auto tree = std::make_unique<MarkdownLayoutTree>();
  tree->SetTypewriterCursorStyle(style.typewriter_cursor_.typewriter_cursor_);
  const auto& truncation = style.truncation_.truncation_;
  if (truncation.truncation_type_ == MarkdownTruncationType::kView) {
    tree->SetTruncationViewId(truncation.content_);
  }
  MarkdownLayoutTreeBuilder builder(*tree, style, context);
  if (content_range.start_ > 0 ||
      content_range.end_ != std::numeric_limits<int32_t>::max()) {
    builder.content_range_ = content_range;
  }
  builder.BuildBlocks(root);
  if (context && context->GetTrimParagraphSpaces()) {
    TrimEdge(tree->GetRoot(), /*top=*/true);
    TrimEdge(tree->GetRoot(), /*top=*/false);
  }
  return tree;
}

bool MarkdownLayoutTreeBuilder::IntersectsContent(
    const MarkdownDomNode& node) const {
  const auto source = node.GetSourceRange();
  const auto range = *content_range_;
  if (node.GetType() == Type::kTable || node.GetType() == Type::kSplit) {
    return range.start_ <= source.start_ && source.start_ < range.end_;
  }
  // External DOM containers can leave source positions to their children.
  if (source.start_ == source.end_ && node.GetFirstChild()) {
    return true;
  }
  return std::max(range.start_, source.start_) <
         std::min(range.end_, source.end_);
}

LayoutSplit* MarkdownLayoutTreeBuilder::AppendSplit(
    MarkdownLayoutTree& tree, LayoutNode* parent,
    const MarkdownSplitStyle& style) {
  auto* split = tree.AppendChild<LayoutSplit>(parent);
  SetBox(split, style.block_);
  // The existing style API supplies the separator stroke via border properties.
  const auto& stroke = style.border_;
  split->line_style_ = {stroke.border_width_, stroke.border_color_,
                        stroke.border_radius_, 0,
                        stroke.border_type_ == MarkdownBorderType::kSolid
                            ? MarkdownLineType::kSolid
                            : MarkdownLineType::kNone};
  return split;
}

LayoutText* MarkdownLayoutTreeBuilder::AppendText(MarkdownLayoutTree& tree,
                                                  LayoutParagraph* paragraph,
                                                  std::string text,
                                                  const tttext::Style* style) {
  return tree.AppendChild<LayoutText>(
      paragraph, style ? *style : paragraph->paragraph_style_.GetDefaultStyle(),
      std::move(text));
}

LayoutPlaceholder* MarkdownLayoutTreeBuilder::AppendPlaceholder(
    MarkdownLayoutTree& tree, LayoutParagraph* paragraph,
    LayoutPlaceholder::Payload payload, std::string alt_text,
    const tttext::Style* style) {
  if (auto* view = std::get_if<LayoutPlaceholder::InlineView>(&payload);
      view && view->is_block_ &&
      (paragraph->GetParent()->GetType() == LayoutNodeType::kTableCell ||
       StartsListItem(*paragraph))) {
    view->is_block_ = false;
  }
  return tree.AppendChild<LayoutPlaceholder>(
      paragraph, style ? *style : paragraph->paragraph_style_.GetDefaultStyle(),
      std::move(payload), std::move(alt_text));
}

void MarkdownLayoutTreeBuilder::BuildBlocks(MarkdownDomNode* root) {
  auto* source = tree_.GetRoot();
  SetBox(source, style_.root_.block_);
  source->SetSourceRange(root->GetSourceRange());
  std::vector<BlockFrame> stack{{root, source, &style_.normal_text_.base_}};
  while (!stack.empty()) {
    auto& frame = stack.back();
    auto* node = frame.next;
    if (!node) {
      // A slice may intersect only the syntax around a container's children.
      if (content_range_ && frame.parent != source &&
          !frame.parent->GetFirstChild()) {
        tree_.RemoveLastLeaf();
      }
      stack.pop_back();
      continue;
    }
    frame.next = static_cast<MarkdownDomNode*>(node->GetNext());
    if (node->GetType() == Type::kListItem) {
      ++frame.item_index;
    }
    if (content_range_ && !IntersectsContent(*node)) {
      continue;
    }
    ++node_id_;

    // Only containers descend with an inherited block context. Leaves build
    // their own inline content and resume at the next sibling.
    auto child = frame;
    switch (node->GetType()) {
      case Type::kSource:
      case Type::kUndefined:
        if (node != root) {
          child.parent = tree_.AppendChild<LayoutBlock>(frame.parent);
        }
        break;
      case Type::kQuote:
        child.parent = AppendQuote(frame.parent);
        child.base = &style_.quote_.base_;
        break;
      case Type::kOrderedList:
      case Type::kUnorderedList:
        EnterList(child, static_cast<const MarkdownDomList&>(*node));
        break;
      case Type::kListItem:
        child.parent = AppendListItem(
            frame, static_cast<const MarkdownDomListItem&>(*node));
        break;
      case Type::kSplit: {
        auto* split = AppendSplit(tree_, frame.parent, style_.split_);
        split->SetSourceRange(node->GetSourceRange());
        split->space_after_ =
            std::max(0.f, style_.normal_text_.base_.paragraph_space_);
        continue;
      }
      case Type::kTable:
        BuildTable(frame.parent, static_cast<const MarkdownDomTable&>(*node));
        continue;
      case Type::kParagraph:
      case Type::kHeader:
      case Type::kCodeBlock:
        BuildParagraph(frame.parent, *node, *frame.base);
        continue;
      case Type::kPlaceHolder:
      case Type::kFormula:
        BuildBlockPlaceholder(frame.parent, *node, *frame.base);
        continue;
      default:
        continue;
    }
    child.parent->SetSourceRange(node->GetSourceRange());
    child.next = static_cast<MarkdownDomNode*>(node->GetFirstChild());
    if (child.next) {
      stack.push_back(child);
    }
  }
}

LayoutQuote* MarkdownLayoutTreeBuilder::AppendQuote(LayoutBlock* parent) {
  auto* quote = tree_.AppendChild<LayoutQuote>(parent);
  SetBox(quote, style_.quote_.block_, style_.quote_.base_.background_color_);
  quote->indent_ = style_.quote_.indent_.indent_;
  quote->line_style_ = style_.quote_border_line_;
  return quote;
}

void MarkdownLayoutTreeBuilder::EnterList(BlockFrame& frame,
                                          const MarkdownDomList& list) {
  const bool ordered = list.GetType() == Type::kOrderedList;
  auto* block = tree_.AppendChild<LayoutBlock>(
      frame.parent, ordered ? MarkdownSyntaxType::kOrderedList
                            : MarkdownSyntaxType::kUnorderedList);
  const auto& base =
      ordered ? style_.ordered_list_.base_ : style_.unordered_list_.base_;
  SetBox(block,
         ordered ? style_.ordered_list_.block_ : style_.unordered_list_.block_,
         base.background_color_);
  // The parent item already reserves its marker column.
  const float indent = ordered ? style_.ordered_list_.indent_.indent_
                               : style_.unordered_list_.indent_.indent_;
  if (indent > 0) {
    block->box_style_.margin_.left_ += indent * list.GetExtraLevel();
  }

  frame.parent = block;
  frame.list = &list;
  frame.item_index = -1;
  frame.list_level += 1 + list.GetExtraLevel();
  if (frame.base != &style_.quote_.base_) {
    frame.base = &base;
  }
}

LayoutListItem* MarkdownLayoutTreeBuilder::AppendListItem(
    const BlockFrame& frame, const MarkdownDomListItem& node) {
  auto* item = tree_.AppendChild<LayoutListItem>(frame.parent);
  SetBox(item, style_.list_item_.block_);
  if (!frame.list) {
    return item;
  }

  const auto& list = *frame.list;
  const auto& base = *frame.base;
  if (const auto* first = node.GetFirstChild(); first && content_range_) {
    item->hide_marker_ =
        content_range_->start_ >
        static_cast<const MarkdownDomNode*>(first)->GetSourceRange().start_;
  }
  if (!list.IsTight()) {
    item->space_after_ = std::max(0.f, base.paragraph_space_);
  }
  item->write_direction_ =
      MarkdownParserEmbed::ConvertWriteDirection(base.direction_);
  const auto task = node.GetTaskState();
  if (task != MarkdownTaskState::kNone) {
    item->marker_.emplace(LayoutListMarker::Task{task, style_.task_list_marker_,
                                                 base.font_size_});
  } else if (list.GetType() == Type::kOrderedList) {
    const auto type = MarkerType(
        style_.ordered_list_.ordered_list_.number_type_, frame.list_level);
    auto number = MarkdownParserEmbed::MarkdownNumberTypeToString(
        type, list.GetStart() + frame.item_index);
    number += list.GetDelimiter() == ')' ? ')' : '.';
    const auto& marker = style_.ordered_list_number_;
    tttext::Style text;
    ApplyTextStyle(marker.base_, text);
    item->marker_.emplace(LayoutListMarker::Ordered{std::move(number), text});
    item->marker_->margin_ = BlockMargins(marker.block_);
  } else {
    auto bullet = style_.unordered_list_marker_;
    bullet.marker_.mark_type_ =
        MarkerType(bullet.marker_.mark_type_, frame.list_level);
    item->marker_.emplace(bullet);
  }
  return item;
}

void MarkdownLayoutTreeBuilder::BuildParagraph(
    LayoutBlock* parent, const MarkdownDomNode& node,
    const MarkdownBaseStylePart& inherited) {
  const bool is_code = node.GetType() == Type::kCodeBlock;
  auto* paragraph = tree_.AppendChild<LayoutParagraph>(
      parent, is_code ? MarkdownSyntaxType::kCodeBlock
                      : MarkdownSyntaxType::kParagraph);
  const auto* run_base = &inherited;
  if (is_code) {
    const auto& code = style_.code_block_;
    run_base = &code.base_;
    SetParagraphBox(*paragraph, code.base_, code.block_, code.border_);
    paragraph->scroll_x_ = code.scroll_.scroll_x_;
  } else if (node.GetType() == Type::kHeader) {
    const auto level = static_cast<const MarkdownDomHeader&>(node).GetHN();
    run_base = &MarkdownParserEmbed::GetHNStyle(style_, level);
    SetBox(paragraph, MarkdownParserEmbed::GetHNBlockStyle(style_, level),
           run_base->background_color_);
  } else if (&inherited == &style_.normal_text_.base_) {
    SetBox(paragraph,
           parent == tree_.GetRoot() ? style_.normal_text_.block_
                                     : MarkdownBlockStylePart{},
           inherited.background_color_);
  }
  paragraph->SetSourceRange(node.GetSourceRange());
  // Quotes and lists supply paragraph metrics even for headings and code.
  // Their runs still use the heading or code font and foreground color.
  const auto& paragraph_base =
      &inherited == &style_.normal_text_.base_ ? *run_base : inherited;
  ApplyParagraphStyle(paragraph_base, *paragraph);
  paragraph->space_after_ = std::max(0.f, paragraph_base.paragraph_space_);

  const auto* only_child =
      !is_code && node.GetChildCount() == 1
          ? static_cast<const MarkdownDomNode*>(node.GetFirstChild())
          : nullptr;
  const bool single_child_paragraph =
      only_child && node.GetType() == Type::kParagraph;
  MarkdownLayoutInlineBuilder inlines(*this, paragraph);
  if (single_child_paragraph && only_child->GetType() == Type::kDoubleBraces) {
    const auto& braces = style_.double_braces_;
    ApplyStandaloneStyle(*paragraph, braces.base_, braces.block_,
                         braces.border_, braces.background_);
    ++node_id_;  // Count the wrapper before visiting its inline children.
    inlines.Build(*only_child);
  } else if (run_base == &paragraph_base) {
    inlines.Build(node);
  } else {
    tttext::Style text;
    ApplyTextStyle(*run_base, text, /*include_background=*/false);
    inlines.Build(node, text);
  }
  if (content_range_ && !paragraph->GetFirstChild()) {
    tree_.RemoveLastLeaf();
    return;
  }
  if (only_child && only_child->GetType() == Type::kInlineHtml) {
    ApplyParagraphTag(static_cast<const MarkdownDomHtmlNode&>(*only_child),
                      *paragraph);
  } else if (single_child_paragraph && only_child->GetType() == Type::kImage) {
    // Inline and block views also use the image syntax.
    const auto* run =
        static_cast<const LayoutPlaceholder*>(paragraph->GetFirstChild());
    if (std::holds_alternative<LayoutPlaceholder::Image>(run->payload_)) {
      paragraph->paragraph_style_.SetHorizontalAlign(
          tttext::ParagraphHorizontalAlignment::kCenter);
      paragraph->paragraph_style_.SetVerticalAlign(
          tttext::ParagraphVerticalAlignment::kCenter);
      paragraph->last_line_alignment_.reset();
    }
  }
  if (node.IsTight()) {
    paragraph->space_after_ = 0;
  }
}

void MarkdownLayoutTreeBuilder::BuildBlockPlaceholder(
    LayoutBlock* parent, MarkdownDomNode& node,
    const MarkdownBaseStylePart& base) {
  auto* paragraph = tree_.AppendChild<LayoutParagraph>(parent);
  if (&base == &style_.normal_text_.base_) {
    SetBox(paragraph, {}, base.background_color_);
  }
  ApplyParagraphStyle(base, *paragraph);
  paragraph->SetSourceRange(node.GetSourceRange());
  MarkdownLayoutInlineBuilder inlines(*this, paragraph);
  inlines.AppendFormulaOrReplacement(
      node, paragraph->paragraph_style_.GetDefaultStyle(), /*is_block=*/true);
}

void MarkdownLayoutTreeBuilder::BuildTable(LayoutBlock* parent,
                                           const MarkdownDomTable& table) {
  MarkdownLayoutTableBuilder builder(tree_, parent, style_, table.GetAligns());
  builder.GetTable()->SetSourceRange(table.GetSourceRange());
  for (auto* row = table.GetFirstChild(); row; row = row->GetNext()) {
    auto* layout_row =
        AppendDomRow(builder, static_cast<const MarkdownDomNode&>(*row));
    for (auto* node = row->GetFirstChild(); node; node = node->GetNext()) {
      const auto& cell = static_cast<const MarkdownDomTableCell&>(*node);
      auto* layout_cell =
          builder.AppendCell(layout_row, cell.GetAlign(), cell.IsHeader());
      layout_cell->SetSourceRange(cell.GetSourceRange());
      const auto& base = cell.IsHeader() ? style_.table_header_.base_
                                         : style_.table_cell_.base_;
      tttext::ParagraphStyle style;
      ApplyParagraphStyle(base, style);
      auto* paragraph = builder.AppendParagraph(layout_cell, style);
      paragraph->text_overflow_ = base.text_overflow_;
      paragraph->SetSourceRange(cell.GetSourceRange());
      MarkdownLayoutInlineBuilder(*this, paragraph).Build(cell);
    }
  }
}

void MarkdownLayoutTreeBuilder::ApplyParagraphStyle(
    const MarkdownBaseStylePart& base, LayoutParagraph& paragraph) const {
  paragraph.text_overflow_ = base.text_overflow_;
  ApplyParagraphStyle(base, paragraph.paragraph_style_);
  if (base.last_line_alignment_ != MarkdownTextAlign::kUndefined) {
    paragraph.last_line_alignment_ =
        MarkdownParserEmbed::ConvertTextAlign(base.last_line_alignment_);
  }
}

void MarkdownLayoutTreeBuilder::ApplyParagraphStyle(
    const MarkdownBaseStylePart& base, tttext::ParagraphStyle& paragraph,
    bool include_background) const {
  const auto rule = paragraph.GetLineHeightRule() == tttext::RulerType::kAtLeast
                        ? tttext::RulerType::kAtLeast
                        : tttext::RulerType::kExact;
  MarkdownParserEmbed::SetParagraphMetrics(base, &paragraph, rule);
  const auto& truncation = style_.truncation_.truncation_;
  // A standalone style can override a previously applied paragraph ellipsis.
  const bool ellipsis =
      base.text_overflow_ == MarkdownTextOverflow::kEllipsis &&
      truncation.truncation_type_ == MarkdownTruncationType::kText;
  paragraph.SetEllipsis(ellipsis ? truncation.content_.c_str() : "");
  auto text = paragraph.GetDefaultStyle();
  ApplyTextStyle(base, text, include_background);
  paragraph.SetDefaultStyle(text);
}

void MarkdownLayoutTreeBuilder::ApplyTextStyle(
    const MarkdownBaseStylePart& base, tttext::Style& text,
    bool include_background) const {
  MarkdownParserEmbed::SetTextStyle(
      context_ ? context_->GetResourceLoader() : nullptr, base, &text,
      include_background);
}

void MarkdownLayoutTreeBuilder::ApplyParagraphTag(
    const MarkdownDomHtmlNode& html, LayoutParagraph& paragraph) const {
  const auto& name = html.GetClass();
  if (html.GetTag() != "p" || name.empty()) {
    return;
  }
  const auto it = style_.span_styles_.find(name);
  if (it == style_.span_styles_.end()) {
    return;
  }

  // Like Embed, override paragraph defaults after building inline runs.
  const auto& tag = it->second;
  ApplyStandaloneStyle(paragraph, tag.base_, tag.block_, tag.border_,
                       tag.background_);
}

void MarkdownLayoutTreeBuilder::ApplyStandaloneStyle(
    LayoutParagraph& paragraph, const MarkdownBaseStylePart& base,
    const MarkdownBlockStylePart& block, const MarkdownBorderStylePart& border,
    const MarkdownBackgroundStylePart& background) const {
  ApplyParagraphStyle(base, paragraph);
  if (base.paragraph_space_ >= 0) {
    paragraph.space_after_ = base.paragraph_space_;
  }
  SetParagraphBox(paragraph, base, block, border);
  if (!background.background_image_.empty()) {
    paragraph.background_drawable_ = ParseBackgroundDrawableValue(
        background.background_image_,
        context_ ? context_->GetResourceLoader() : nullptr,
        {.font_size_ =
             paragraph.paragraph_style_.GetDefaultStyle().GetTextSize(),
         .root_font_size_ = style_.normal_text_.base_.font_size_},
        context_);
  }
}

}  // namespace serval::markdown
