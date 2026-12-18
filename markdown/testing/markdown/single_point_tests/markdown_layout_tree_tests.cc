// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_tree.h"

#include <string>
#include <variant>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/parser/builder/markdown_layout_table_builder.h"
#include "markdown/parser/builder/markdown_layout_tree_builder.h"
#include "markdown/parser/embed/markdown_parser_discount.h"
#include "markdown/style/markdown_style_reader.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"

namespace serval::markdown {

TEST(MarkdownLayoutTreeTest, PrefixHeightUsesPageLineBottomsAfterLayout) {
  auto context = testing::CreateTestMarkdownSharedContext();
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  root->box_style_.margin_.top_ = 3;
  root->box_style_.padding_ = {4, 0, 8, 0};
  auto* group = tree.AppendChild<LayoutBlock>(root);
  group->box_style_.margin_.top_ = 5;
  group->box_style_.padding_.top_ = 2;
  auto* first = tree.AppendChild<LayoutParagraph>(group);
  first->box_style_.border_width_.top_ = 1;
  first->box_style_.padding_.top_ = 2;
  first->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(tree, first, "甲乙丙丁")
      ->style_.SetTextSize(10);
  tree.AppendChild<LayoutSplit>(root)->line_style_.width_ = 3;
  auto* last = tree.AppendChild<LayoutParagraph>(root);
  last->box_style_.margin_.top_ = 6;
  last->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(tree, last, "戊己")
      ->style_.SetTextSize(10);

  const auto& box = tree.Layout({20, 200, -1, context.get()});
  ASSERT_EQ(box.char_range_.end_, 6);
  EXPECT_EQ(tree.GetHeightByCharCount(0), 0);
  EXPECT_EQ(tree.GetHeightByCharCount(1), 31);
  EXPECT_EQ(tree.GetHeightByCharCount(2), 31);
  EXPECT_EQ(tree.GetHeightByCharCount(3), 45);
  EXPECT_EQ(tree.GetHeightByCharCount(4), 45);
  EXPECT_EQ(tree.GetHeightByCharCount(5), 68);
  EXPECT_EQ(tree.GetHeightByCharCount(6), 76);
  EXPECT_EQ(tree.GetHeightByCharCount(99), box.border_rect_.GetBottom());
  tree.Align({30, 40});
  EXPECT_EQ(tree.GetHeightByCharCount(2), 31);

  tree.Layout({40, 200, -1, context.get()});
  EXPECT_EQ(tree.GetHeightByCharCount(3), 31);
  EXPECT_EQ(tree.GetHeightByCharCount(5), 54);
  EXPECT_EQ(tree.GetHeightByCharCount(6), 62);
}

TEST(MarkdownLayoutTreeTest, BoxStyleStoresNumericEdgesAndWidthLimits) {
  MarkdownLayoutTree tree;
  auto* table = tree.AppendChild<LayoutTable>(tree.GetRoot());
  auto& box = table->box_style_;
  EXPECT_EQ(box.margin_.left_, 0);
  EXPECT_EQ(box.padding_.top_, 0);
  EXPECT_EQ(box.min_width_, 0);
  EXPECT_EQ(box.max_width_, 0);

  box.margin_ = {1, -2, 3, 4};
  box.padding_ = {5, 6, 7, 8};
  box.min_width_ = 120;
  box.max_width_ = 320;

  EXPECT_EQ(box.margin_.top_, 1);
  EXPECT_EQ(box.margin_.right_, -2);
  EXPECT_EQ(box.margin_.bottom_, 3);
  EXPECT_EQ(box.margin_.left_, 4);
  EXPECT_EQ(box.padding_.left_, 8);
  EXPECT_EQ(table->box_style_.min_width_, 120);
  EXPECT_EQ(table->box_style_.max_width_, 320);
  EXPECT_EQ(tree.GetRoot()->box_style_.max_width_, 0);
}

TEST(MarkdownLayoutTreeTest, BoxStyleRepresentsQuoteAndCodeBorders) {
  MarkdownLayoutTree tree;
  auto* quote = tree.AppendChild<LayoutQuote>(tree.GetRoot());
  auto* code =
      tree.AppendChild<LayoutParagraph>(quote, MarkdownSyntaxType::kCodeBlock);
  quote->box_style_.border_width_.left_ = 4;
  code->box_style_.border_width_ = {2, 2, 2, 2};
  code->box_style_.border_color_ = 0xff123456u;
  code->box_style_.border_radius_ = 6;

  EXPECT_EQ(quote->box_style_.border_width_.left_, 4);
  EXPECT_EQ(quote->box_style_.border_width_.top_, 0);
  EXPECT_EQ(code->box_style_.border_width_.right_, 2);
  EXPECT_EQ(code->box_style_.border_color_, 0xff123456u);
  EXPECT_EQ(code->box_style_.border_radius_, 6);
  EXPECT_EQ(quote->box_style_.border_radius_, 0);
}

TEST(MarkdownLayoutTreeTest, SplitStyleResolvesToLineInsteadOfBoxBorder) {
  MarkdownLayoutTree tree;
  MarkdownSplitStyle style{};
  style.border_ = {MarkdownBorderType::kSolid, 0xff123456u, 3, 1};
  style.block_.margin_top_ = 5;
  style.block_.padding_left_ = 7;
  style.block_.max_width_ = 90;
  auto* split =
      MarkdownLayoutTreeBuilder::AppendSplit(tree, tree.GetRoot(), style);
  EXPECT_EQ(split->GetType(), LayoutNodeType::kSplit);
  EXPECT_EQ(split->GetSyntaxType(), MarkdownSyntaxType::kSplit);
  EXPECT_EQ(split->box_style_.margin_.top_, 5);
  EXPECT_EQ(split->box_style_.padding_.left_, 7);
  EXPECT_EQ(split->box_style_.max_width_, 90);
  EXPECT_EQ(split->box_style_.border_width_.top_, 0);
  EXPECT_EQ(split->box_style_.border_color_, 0u);
  EXPECT_EQ(split->line_style_.line_type_, MarkdownLineType::kSolid);
  EXPECT_EQ(split->line_style_.color_, 0xff123456u);
  EXPECT_EQ(split->line_style_.width_, 3);
  EXPECT_EQ(split->line_style_.radius_, 1);
}

TEST(MarkdownLayoutTreeTest, PreservesNestedBlocksAndSiblingOrder) {
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  EXPECT_EQ(root->GetType(), LayoutNodeType::kBlock);
  EXPECT_EQ(root->GetSyntaxType(), MarkdownSyntaxType::kSource);
  EXPECT_EQ(root->GetParent(), nullptr);
  EXPECT_EQ(tree.GetNodeCount(), 1u);

  auto* quote = tree.AppendChild<LayoutQuote>(root);
  auto* list =
      tree.AppendChild<LayoutBlock>(quote, MarkdownSyntaxType::kOrderedList);
  auto* item = tree.AppendChild<LayoutListItem>(list);
  auto* paragraph = tree.AppendChild<LayoutParagraph>(item);
  const auto node_count = tree.GetNodeCount();
  item->marker_.emplace(LayoutListMarker::Ordered{"3.", {}});
  EXPECT_EQ(tree.GetNodeCount(), node_count);
  paragraph->SetSourceRange({10, 15});
  auto* text = MarkdownLayoutTreeBuilder::AppendText(tree, paragraph, "hello");
  auto* next =
      tree.AppendChild<LayoutParagraph>(root, MarkdownSyntaxType::kCodeBlock);

  const auto& view = tree;
  EXPECT_EQ(view.GetRoot()->GetChildCount(), 2);
  EXPECT_EQ(view.GetRoot()->GetFirstChild(), quote);
  EXPECT_EQ(view.GetRoot()->GetLastChild(), next);
  EXPECT_EQ(quote->GetType(), LayoutNodeType::kQuote);
  EXPECT_EQ(quote->GetNext(), next);
  EXPECT_EQ(next->GetPrevious(), quote);
  EXPECT_EQ(next->GetSyntaxType(), MarkdownSyntaxType::kCodeBlock);
  EXPECT_EQ(list->GetSyntaxType(), MarkdownSyntaxType::kOrderedList);
  ASSERT_EQ(list->GetFirstChild(), item);
  ASSERT_EQ(item->GetType(), LayoutNodeType::kListItem);
  EXPECT_EQ(item->GetChildCount(), 1);
  EXPECT_EQ(item->GetFirstChild(), paragraph);
  EXPECT_EQ(paragraph->GetIndexInParent(), 0);
  EXPECT_EQ(std::get<LayoutListMarker::Ordered>(item->marker_->content_).text_,
            "3.");
  EXPECT_EQ(paragraph->GetType(), LayoutNodeType::kParagraph);
  EXPECT_EQ(paragraph->GetParent(), item);
  EXPECT_EQ(paragraph->GetSourceRange().start_, 10);
  EXPECT_EQ(paragraph->GetSourceRange().end_, 15);
  EXPECT_EQ(view.GetNode(text->GetId()), text);
  EXPECT_EQ(paragraph->GetFirstChild(), text);
  EXPECT_EQ(text->text_, "hello");
}

TEST(MarkdownLayoutTreeTest, PreservesStyledTextAndPlaceholderOrder) {
  MarkdownLayoutTree tree;
  auto* paragraph = tree.AppendChild<LayoutParagraph>(tree.GetRoot());
  auto defaults = paragraph->paragraph_style_.GetDefaultStyle();
  defaults.SetTextSize(16);
  defaults.SetForegroundColor(tttext::TTColor(0xff112233u));
  paragraph->paragraph_style_.SetDefaultStyle(defaults);
  auto* lead = MarkdownLayoutTreeBuilder::AppendText(tree, paragraph, "Read ");
  auto* bold = MarkdownLayoutTreeBuilder::AppendText(tree, paragraph, "this");
  bold->style_.SetBold(true);
  bold->style_.SetForegroundColor(tttext::TTColor(0xff445566u));
  bold->SetSourceRange({5, 9});
  auto* image = MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, paragraph,
      LayoutPlaceholder::Image{"pic.png", 24, 18,
                               LayoutPlaceholder::ImageCaption{"Caption", {}}},
      "pic");
  image->style_.SetVerticalAlignment(
      tttext::CharacterVerticalAlignment::kMiddle);
  image->SetSourceRange({9, 24});
  auto* tail = MarkdownLayoutTreeBuilder::AppendText(tree, paragraph, ".");

  EXPECT_FALSE(paragraph->IsInline());
  EXPECT_EQ(paragraph->GetChildCount(), 4);
  EXPECT_EQ(paragraph->GetFirstChild(), lead);
  EXPECT_EQ(lead->GetNext(), bold);
  EXPECT_EQ(bold->GetNext(), image);
  EXPECT_EQ(image->GetNext(), tail);
  EXPECT_EQ(tail->GetPrevious(), image);
  EXPECT_EQ(paragraph->GetLastChild(), tail);
  EXPECT_TRUE(bold->IsInline());
  EXPECT_EQ(bold->GetType(), LayoutNodeType::kText);
  EXPECT_EQ(bold->text_, "this");
  EXPECT_EQ(bold->GetSourceRange().end_, image->GetSourceRange().start_);
  EXPECT_TRUE(bold->style_.GetBold());
  EXPECT_EQ(bold->style_.GetForegroundColor().GetPlainColor(), 0xff445566u);
  EXPECT_EQ(lead->style_.GetForegroundColor().GetPlainColor(), 0xff112233u);
  EXPECT_FALSE(tail->style_.GetBold());
  EXPECT_EQ(tail->style_.GetVerticalAlignment(),
            tttext::CharacterVerticalAlignment::kBaseLine);
  EXPECT_TRUE(image->IsInline());
  EXPECT_EQ(image->GetType(), LayoutNodeType::kPlaceholder);
  EXPECT_EQ(image->GetParent(), paragraph);
  EXPECT_EQ(image->GetIndexInParent(), 2);
  EXPECT_EQ(image->style_.GetTextSize(), 16);
  EXPECT_EQ(image->alt_text_, "pic");
  const auto& payload = std::get<LayoutPlaceholder::Image>(image->payload_);
  EXPECT_EQ(payload.url_, "pic.png");
  EXPECT_EQ(payload.width_, 24);
  ASSERT_TRUE(payload.caption_.has_value());
  EXPECT_EQ(payload.caption_->text_, "Caption");
}

TEST(MarkdownLayoutTreeTest, AllowsAdjacentPlaceholdersWithoutDummyText) {
  MarkdownLayoutTree tree;
  auto* paragraph = tree.AppendChild<LayoutParagraph>(tree.GetRoot());
  auto* view = MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, paragraph, LayoutPlaceholder::InlineView{"badge"});
  auto* formula = MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, paragraph, LayoutPlaceholder::Formula{"x+1"}, "$x+1$");

  EXPECT_EQ(paragraph->GetChildCount(), 2);
  EXPECT_EQ(paragraph->GetFirstChild(), view);
  EXPECT_EQ(view->GetNext(), formula);
  EXPECT_EQ(paragraph->GetLastChild(), formula);
  EXPECT_EQ(std::get<LayoutPlaceholder::InlineView>(view->payload_).id_,
            "badge");
  EXPECT_EQ(std::get<LayoutPlaceholder::Formula>(formula->payload_).text_,
            "x+1");
  EXPECT_EQ(formula->alt_text_, "$x+1$");
}

TEST(MarkdownLayoutTreeTest, BorrowsReplacementDataFromCaller) {
  int data = 42;
  MarkdownLayoutTree tree;
  auto* paragraph = tree.AppendChild<LayoutParagraph>(tree.GetRoot());
  auto* placeholder = MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, paragraph, LayoutPlaceholder::Replacement{&data, 7});
  const auto& replacement =
      std::get<LayoutPlaceholder::Replacement>(placeholder->payload_);
  EXPECT_EQ(replacement.node_id_, 7);
  EXPECT_EQ(replacement.data_, &data);
}

TEST(MarkdownLayoutTreeTest, KeepsTableRowsCellsAndParagraphsDistinct) {
  MarkdownLayoutTree tree;
  auto* table = tree.AppendChild<LayoutTable>(tree.GetRoot());
  auto* header = tree.AppendChild<LayoutTableRow>(table, true);
  auto* body = tree.AppendChild<LayoutTableRow>(table);
  auto* first = tree.AppendChild<LayoutTableCell>(body);
  auto* second = tree.AppendChild<LayoutTableCell>(body);
  auto* text = tree.AppendChild<LayoutParagraph>(second);

  EXPECT_EQ(table->GetType(), LayoutNodeType::kTable);
  EXPECT_EQ(header->GetType(), LayoutNodeType::kTableRow);
  EXPECT_TRUE(header->IsHeader());
  EXPECT_FALSE(body->IsHeader());
  EXPECT_EQ(body->GetIndexInParent(), 1);
  EXPECT_EQ(first->GetType(), LayoutNodeType::kTableCell);
  EXPECT_EQ(first->GetIndexInParent(), 0);
  EXPECT_EQ(second->GetIndexInParent(), 1);
  EXPECT_EQ(second->GetParent(), body);
  EXPECT_EQ(second->GetFirstChild(), text);
}

TEST(MarkdownLayoutTreeTest, ResolvesTableStylesOntoRowsCellsAndText) {
  MarkdownLayoutTree tree;
  MarkdownStyle style{};
  style.table_.block_.margin_left_ = 3;
  style.table_.block_.min_width_ = 100;
  style.table_.block_.max_width_ = 400;
  style.table_.scroll_.scroll_x_ = true;
  auto& header = style.table_header_;
  header.base_.background_color_ = 0x80112233u;
  header.block_.padding_top_ = 7;
  header.block_.max_width_ = 150;
  header.align_.vertical_align_ = MarkdownVerticalAlign::kTop;
  auto& body = style.table_cell_;
  body.base_.background_color_ = 0x80445566u;
  body.base_.text_align_ = MarkdownTextAlign::kRight;
  body.block_.padding_left_ = 9;
  body.block_.max_width_ = 120;
  body.align_.vertical_align_ = MarkdownVerticalAlign::kBottom;

  MarkdownLayoutTableBuilder builder(tree, tree.GetRoot(), style,
                                     {MarkdownTextAlign::kCenter});
  auto* table = builder.GetTable();
  auto* header_row = builder.AppendRow(true);
  auto* title = builder.AppendCell(header_row);
  tttext::Style defaults;
  defaults.SetBackgroundColor(tttext::TTColor(0u));
  defaults.SetBold(true);
  defaults.SetFontDescriptor({{"Heading"}, tttext::FontStyle::Normal(), 0});
  tttext::ParagraphStyle paragraph_style;
  paragraph_style.SetDefaultStyle(defaults);
  paragraph_style.SetHorizontalAlign(
      tttext::ParagraphHorizontalAlignment::kCenter);
  auto* title_paragraph = builder.AppendParagraph(title, paragraph_style);
  auto* title_text =
      MarkdownLayoutTreeBuilder::AppendText(tree, title_paragraph, "Title");
  auto* icon = MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, title_paragraph, LayoutPlaceholder::InlineView{"icon"});
  auto* body_row = builder.AppendRow();
  auto* first = builder.AppendCell(body_row, MarkdownTextAlign::kLeft);
  auto* second = builder.AppendCell(body_row);
  defaults.SetBold(false);
  defaults.SetFontDescriptor({});
  paragraph_style.SetDefaultStyle(defaults);
  paragraph_style.SetHorizontalAlign(
      tttext::ParagraphHorizontalAlignment::kRight);
  paragraph_style.SetLineHeightInPxExact(22);
  auto* paragraph = builder.AppendParagraph(second, paragraph_style);
  auto* text = MarkdownLayoutTreeBuilder::AppendText(tree, paragraph, "Body");

  EXPECT_TRUE(table->scroll_x_);
  EXPECT_EQ(table->box_style_.margin_.left_, 3);
  EXPECT_EQ(table->box_style_.min_width_, 100);
  EXPECT_EQ(table->box_style_.max_width_, 400);
  EXPECT_EQ(header_row->background_color_, 0x80112233u);
  EXPECT_EQ(body_row->background_color_, 0x80445566u);
  EXPECT_EQ(title->box_style_.padding_.top_, 7);
  EXPECT_EQ(title->box_style_.max_width_, 150);
  EXPECT_EQ(title->vertical_align_, MarkdownVerticalAlign::kTop);
  EXPECT_EQ(title->align_, MarkdownTextAlign::kCenter);
  EXPECT_EQ(title_paragraph->paragraph_style_.GetHorizontalAlign(),
            tttext::ParagraphHorizontalAlignment::kCenter);
  EXPECT_TRUE(title_text->style_.GetBold());
  EXPECT_EQ(title_text->style_.GetBackgroundColor().GetPlainColor(), 0u);
  EXPECT_TRUE(icon->style_.GetBold());
  EXPECT_EQ(icon->style_.GetBackgroundColor().GetPlainColor(), 0u);
  EXPECT_EQ(first->align_, MarkdownTextAlign::kLeft);
  EXPECT_EQ(second->align_, MarkdownTextAlign::kRight);
  EXPECT_EQ(second->vertical_align_, MarkdownVerticalAlign::kBottom);
  EXPECT_EQ(second->box_style_.padding_.left_, 9);
  EXPECT_EQ(second->box_style_.max_width_, 120);
  EXPECT_EQ(paragraph->paragraph_style_.GetLineHeightInPx(), 22);
  EXPECT_FALSE(text->style_.GetBold());
  EXPECT_EQ(text->style_.GetBackgroundColor().GetPlainColor(), 0u);
  const auto& font = title_text->style_.GetFontDescriptor();
  ASSERT_EQ(font.font_family_list_.size(), 1u);
  EXPECT_EQ(font.font_family_list_.front(), "Heading");
}

TEST(MarkdownLayoutTreeTest, KeepsRowColorsForPlainAndSolidTables) {
  MarkdownLayoutTree tree;
  MarkdownStyle style{};
  auto& table = style.table_.table_;
  table.background_color_ = 0xff010203u;
  table.alt_color_ = 0x80040506u;
  style.table_header_.base_.background_color_ = 0x40070809u;
  style.table_cell_.base_.background_color_ = 0x400a0b0cu;

  for (auto mode :
       {MarkdownTableBackground::kNone, MarkdownTableBackground::kSolid}) {
    table.table_background_ = mode;
    MarkdownLayoutTableBuilder builder(tree, tree.GetRoot(), style);
    auto* header = builder.AppendRow(true);
    auto* body = builder.AppendRow();
    EXPECT_EQ(
        builder.GetTable()->background_color_,
        mode == MarkdownTableBackground::kNone ? 0u : table.background_color_);
    for (auto* row : {header, body}) {
      EXPECT_EQ(builder.AppendCell(row)->background_color_, 0u);
      EXPECT_EQ(builder.AppendCell(row)->background_color_, 0u);
    }
    EXPECT_EQ(header->background_color_, 0x40070809u);
    EXPECT_EQ(body->background_color_, 0x400a0b0cu);
  }
}

TEST(MarkdownLayoutTreeTest, ChessboardColorsReplaceHeaderAndBodyBackgrounds) {
  MarkdownLayoutTree tree;
  MarkdownStyle style{};
  auto& table = style.table_.table_;
  table.table_background_ = MarkdownTableBackground::kChessBoard;
  table.background_color_ = 0x80010203u;
  style.table_header_.base_.background_color_ = 0xff070809u;
  style.table_cell_.base_.background_color_ = 0xff0a0b0cu;

  for (const auto alt : {0x40040506u, 0u}) {
    table.alt_color_ = alt;
    MarkdownLayoutTableBuilder builder(tree, tree.GetRoot(), style);
    auto* header = builder.AppendRow(true);
    auto* body = builder.AppendRow();
    EXPECT_EQ(builder.GetTable()->background_color_, 0u);
    EXPECT_EQ(header->background_color_, 0u);
    EXPECT_EQ(body->background_color_, 0u);
    EXPECT_EQ(builder.AppendCell(header)->background_color_,
              table.background_color_);
    EXPECT_EQ(builder.AppendCell(header)->background_color_, alt);
    EXPECT_EQ(builder.AppendCell(body)->background_color_, alt);
    EXPECT_EQ(builder.AppendCell(body)->background_color_,
              table.background_color_);
  }
}

TEST(MarkdownLayoutTreeTest, AssignsEachTableGridLineToOneSideOnly) {
  MarkdownLayoutTree tree;
  MarkdownStyle style{};
  style.table_.border_.border_width_ = 2;
  style.table_.border_.border_color_ = 0xff123456u;
  style.table_.border_.border_radius_ = 5;
  style.table_.table_.table_border_ = MarkdownTableBorder::kFullRect;
  struct SplitCase {
    MarkdownTableSplit split;
    float horizontal;
    float vertical;
  };
  const SplitCase cases[] = {{MarkdownTableSplit::kNone, 0, 0},
                             {MarkdownTableSplit::kHorizontal, 2, 0},
                             {MarkdownTableSplit::kVertical, 0, 2},
                             {MarkdownTableSplit::kAll, 2, 2}};
  for (const auto& test : cases) {
    style.table_.table_.table_split_ = test.split;
    MarkdownLayoutTableBuilder builder(tree, tree.GetRoot(), style);
    const auto& box = builder.GetTable()->box_style_;
    EXPECT_EQ(box.border_width_.top_, 2);
    EXPECT_EQ(box.border_width_.right_, 2);
    EXPECT_EQ(box.border_width_.bottom_, 2);
    EXPECT_EQ(box.border_width_.left_, 2);
    EXPECT_EQ(box.border_radius_, 5);
    EXPECT_EQ(box.border_color_, 0xff123456u);
    auto* first = builder.AppendRow();
    auto* next = builder.AppendRow();
    EXPECT_EQ(first->box_style_.border_width_.top_, 0);
    EXPECT_EQ(first->box_style_.border_width_.bottom_, 0);
    EXPECT_EQ(next->box_style_.border_width_.top_, test.horizontal);
    for (auto* row : {first, next}) {
      auto* left = builder.AppendCell(row);
      auto* right = builder.AppendCell(row);
      EXPECT_EQ(left->box_style_.border_width_.left_, 0);
      EXPECT_EQ(left->box_style_.border_width_.right_, 0);
      EXPECT_EQ(right->box_style_.border_width_.left_, test.vertical);
      EXPECT_EQ(right->box_style_.border_radius_, 0);
    }
  }
}

TEST(MarkdownLayoutTreeTest, OnlyFullRectEnablesTableSplits) {
  MarkdownLayoutTree tree;
  MarkdownStyle style{};
  style.table_.border_.border_width_ = 3;
  style.table_.table_.table_split_ = MarkdownTableSplit::kAll;
  for (auto border :
       {MarkdownTableBorder::kNone, MarkdownTableBorder::kUnderline}) {
    style.table_.table_.table_border_ = border;
    MarkdownLayoutTableBuilder builder(tree, tree.GetRoot(), style);
    EXPECT_EQ(builder.GetTable()->box_style_.border_width_.bottom_, 0);
    for (auto* row : {builder.AppendRow(true), builder.AppendRow()}) {
      EXPECT_EQ(row->box_style_.border_width_.top_, 0);
      EXPECT_EQ(row->box_style_.border_width_.bottom_,
                border == MarkdownTableBorder::kUnderline ? 3 : 0);
      builder.AppendCell(row);
      EXPECT_EQ(builder.AppendCell(row)->box_style_.border_width_.left_, 0);
    }
  }
}

TEST(MarkdownLayoutTreeTest, NodeIdsAndLinksAreLocalToEachTree) {
  MarkdownLayoutTree tree;
  MarkdownLayoutTree other;
  auto* split = tree.AppendChild<LayoutSplit>(tree.GetRoot());
  auto* paragraph = other.AppendChild<LayoutParagraph>(other.GetRoot());

  EXPECT_EQ(split->GetId(), paragraph->GetId());
  EXPECT_EQ(tree.GetNode(split->GetId()), split);
  EXPECT_EQ(other.GetNode(paragraph->GetId()), paragraph);
  EXPECT_EQ(split->GetParent(), tree.GetRoot());
  EXPECT_EQ(paragraph->GetParent(), other.GetRoot());
  EXPECT_EQ(split->GetNext(), nullptr);
  EXPECT_EQ(paragraph->GetPrevious(), nullptr);
}

TEST(MarkdownLayoutTreeTest, LineTextsFollowWrappingClippingAndRelayout) {
  auto context = testing::CreateTestMarkdownSharedContext();
  MarkdownLayoutTree tree;
  EXPECT_TRUE(tree.GetLineTexts().empty());
  auto* group = tree.AppendChild<LayoutBlock>(tree.GetRoot());
  auto* p = tree.AppendChild<LayoutParagraph>(group);
  p->text_overflow_ = MarkdownTextOverflow::kClip;
  p->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(tree, p, "甲乙丙丁")
      ->style_.SetTextSize(10);
  tree.AppendChild<LayoutSplit>(tree.GetRoot())->line_style_.width_ = 2;
  auto* tail = tree.AppendChild<LayoutParagraph>(tree.GetRoot());
  MarkdownLayoutTreeBuilder::AppendText(tree, tail, "尾");
  tree.Layout({20, 200, -1, context.get()});
  EXPECT_EQ(tree.GetLineTexts(),
            (std::vector<std::string>{"甲乙", "丙丁", "尾"}));
  tree.Layout({20, 18, -1, context.get()});
  EXPECT_EQ(tree.GetLineTexts(), (std::vector<std::string>{"甲乙", "丙丁"}));
  tree.Layout({20, 14, -1, context.get()});
  EXPECT_EQ(tree.GetLineTexts(), (std::vector<std::string>{"甲乙"}));
  tree.Layout({40, 200, -1, context.get()});
  EXPECT_EQ(tree.GetLineTexts(), (std::vector<std::string>{"甲乙丙丁", "尾"}));
}

TEST(MarkdownLayoutTreeTest, LineTextsKeepBlankLinesAndSpaces) {
  auto context = testing::CreateTestMarkdownSharedContext();
  MarkdownParserDiscount parser(SourceType::kPlainText);
  auto style = MarkdownStyleReader::ReadStyle({}, nullptr, context.get());
  auto layout = MarkdownLayoutTreeBuilder::Build(
      parser.Parse(" 甲😀  \r\n\r\n 乙 \n"), style, context.get());
  const auto& box = layout->Layout({300, 200, -1, context.get()});
  const auto lines = layout->GetLineTexts();
  EXPECT_EQ(lines.size(), box.line_count_);
  EXPECT_EQ(lines, (std::vector<std::string>{" 甲😀  ", "", " 乙 "}));
}

TEST(MarkdownLayoutTreeTest, LineTextsExpandMarkersAndObjectsOnce) {
  testing::MockMarkdownResourceLoader loader;
  auto context = testing::CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownParserDiscount parser;
  auto style = MarkdownStyleReader::ReadStyle({}, &loader, context.get());
  auto layout = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("> 3. [X] **done**\n>    + [ ] todo\n> 4. next\n\n"
                   "- 甲[[ref]]![图示](pic)<br>![按钮](inlineview://id)$x$尾"),
      style, context.get());
  auto* marker_only = layout->AppendChild<LayoutListItem>(layout->GetRoot());
  marker_only->marker_.emplace(LayoutListMarker::Ordered{"5.", {}});
  layout->Layout({500, 1000, -1, context.get()});
  EXPECT_EQ(layout->GetLineTexts(),
            (std::vector<std::string>{"[x] done", "[ ] todo", "4. next",
                                      "- 甲图示", "按钮$x$尾"}));
}

TEST(MarkdownLayoutTreeTest, LineTextsUseParagraphLinesInsideTableCells) {
  auto context = testing::CreateTestMarkdownSharedContext();
  MarkdownLayoutTree tree;
  auto* table = tree.AppendChild<LayoutTable>(tree.GetRoot());
  auto* row = tree.AppendChild<LayoutTableRow>(table);
  auto* cell = tree.AppendChild<LayoutTableCell>(row);
  auto* first = tree.AppendChild<LayoutParagraph>(cell);
  MarkdownLayoutTreeBuilder::AppendText(tree, first, "甲乙丙丁")
      ->style_.SetTextSize(10);
  auto* next = tree.AppendChild<LayoutParagraph>(cell);
  MarkdownLayoutTreeBuilder::AppendText(tree, next, "戊")
      ->style_.SetTextSize(10);
  auto* right = tree.AppendChild<LayoutTableCell>(row);
  auto* last = tree.AppendChild<LayoutParagraph>(right);
  MarkdownLayoutTreeBuilder::AppendText(tree, last, "己")
      ->style_.SetTextSize(10);
  auto* empty = tree.AppendChild<LayoutTableRow>(table);
  tree.AppendChild<LayoutTableCell>(empty);
  tree.AppendChild<LayoutTableCell>(empty);
  auto* tail = tree.AppendChild<LayoutTableRow>(table);
  auto* left = tree.AppendChild<LayoutTableCell>(tail);
  auto* p = tree.AppendChild<LayoutParagraph>(left);
  MarkdownLayoutTreeBuilder::AppendText(tree, p, "庚")->style_.SetTextSize(10);
  tree.AppendChild<LayoutTableCell>(tail);
  tree.Layout({30, 500, -1, context.get()});
  ASSERT_EQ(first->GetLayoutBox().line_count_, 2);
  EXPECT_EQ(tree.GetLineTexts(),
            (std::vector<std::string>{"甲乙", "丙丁", "戊", "己", "庚"}));
  tree.Layout({30, 500, 1, context.get()});
  EXPECT_EQ(tree.GetLineTexts(),
            (std::vector<std::string>{"甲乙", "丙丁", "戊", "己"}));
  tree.Layout({100, 500, -1, context.get()});
  EXPECT_EQ(tree.GetLineTexts(),
            (std::vector<std::string>{"甲乙丙丁", "戊", "己", "庚"}));
}

TEST(MarkdownLayoutTreeTest, LineTextsStopAtFinalTruncation) {
  auto context = testing::CreateTestMarkdownSharedContext();
  MarkdownParserDiscount parser;
  auto style = MarkdownStyleReader::ReadStyle({}, nullptr, context.get());
  auto layout = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("首\n\nABCDEFGHIJ![尾](pic)\n\n末"), style, context.get());
  const auto& box = layout->Layout({70, 200, 2, context.get()});
  const auto end = box.char_range_.end_;
  ASSERT_GT(end, 1);
  ASSERT_LT(end, 11);
  EXPECT_EQ(
      layout->GetLineTexts(),
      (std::vector<std::string>{"首", std::string("ABCDEFGHIJ", end - 1)}));
  layout->Layout({300, 200, -1, context.get()});
  EXPECT_EQ(layout->GetLineTexts(),
            (std::vector<std::string>{"首", "ABCDEFGHIJ尾", "末"}));
}

}  // namespace serval::markdown
