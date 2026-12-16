// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/parser/embed/markdown_parser_discount.h"

#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/parser/builder/markdown_layout_tree_builder.h"
#include "markdown/style/markdown_style_initializer.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_canvas.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"

namespace serval::markdown::testing {
namespace {

using Type = MarkdownDomType;

void ExpectNode(const MarkdownNode* node, Type type, int start, int end) {
  ASSERT_NE(node, nullptr);
  const auto* dom = static_cast<const MarkdownDomNode*>(node);
  EXPECT_EQ(dom->GetType(), type);
  EXPECT_EQ(dom->GetSourceRange().start_, start);
  EXPECT_EQ(dom->GetSourceRange().end_, end);
}

void ExpectChildren(const MarkdownNode* parent, std::vector<Type> expected) {
  ASSERT_NE(parent, nullptr);
  std::vector<Type> types;
  for (auto* node = parent->GetFirstChild(); node; node = node->GetNext()) {
    EXPECT_EQ(node->GetParent(), parent);
    types.push_back(static_cast<MarkdownDomNode*>(node)->GetType());
  }
  EXPECT_EQ(types, expected);
}

TEST(MarkdownParserDiscountTest, PlainTextPreservesLinesAndCodePointRanges) {
  MarkdownParserDiscount parser(SourceType::kPlainText);
  MarkdownParser& base = parser;
  auto* root = base.Parse(std::string("# 中😀  \r\n\n[文](u)\t"), nullptr);
  ExpectNode(root, Type::kSource, 0, 16);
  ExpectChildren(root, {Type::kParagraph, Type::kParagraph, Type::kParagraph});
  for (auto* line = root->GetFirstChild(); line; line = line->GetNext()) {
    EXPECT_TRUE(static_cast<MarkdownDomNode*>(line)->IsTight());
  }
  auto* first = root->GetFirstChild();
  ExpectNode(first, Type::kParagraph, 0, 8);
  ExpectChildren(first, {Type::kRawText, Type::kBreakLine});
  auto* raw = static_cast<MarkdownDomRawText*>(first->GetFirstChild());
  ExpectNode(raw, Type::kRawText, 0, 7);
  EXPECT_EQ(raw->GetText(), "# 中😀  \r");
  ExpectNode(raw->GetNext(), Type::kBreakLine, 7, 8);
  auto* blank = first->GetNext();
  ExpectNode(blank, Type::kParagraph, 8, 9);
  ExpectChildren(blank, {Type::kBreakLine});
  ExpectNode(blank->GetFirstChild(), Type::kBreakLine, 8, 9);
  auto* last = root->GetLastChild();
  ExpectNode(last, Type::kParagraph, 9, 16);
  ExpectChildren(last, {Type::kRawText});
  raw = static_cast<MarkdownDomRawText*>(last->GetFirstChild());
  ExpectNode(raw, Type::kRawText, 9, 16);
  EXPECT_EQ(raw->GetText(), "[文](u)\t");

  root = parser.Parse("\n\n");
  ExpectChildren(root, {Type::kParagraph, Type::kParagraph});
  ExpectNode(root->GetLastChild(), Type::kParagraph, 1, 2);
  root = parser.Parse("");
  ExpectNode(root, Type::kSource, 0, 0);
  ExpectChildren(root, {});
}

TEST(MarkdownParserDiscountTest, PlainTextLaysOutAndDrawsLiteralMarkup) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownStyle style{};
  MarkdownStyleInitializer::InitialNormalTextStyle(&style);
  MarkdownStyleInitializer::InitialOtherStyleByNormalTextStyle(&style);
  style.normal_text_.base_.paragraph_space_ = 12;
  style.normal_text_.block_.padding_top_ = 3;
  MarkdownParserDiscount parser(SourceType::kPlainText);
  auto* root = parser.Parse("# A\n\n[b](u)");
  auto layout = MarkdownLayoutTreeBuilder::Build(root, style, context.get());
  parser.Parse("");
  const auto& box = layout->Layout({300, 300, -1, context.get()});
  EXPECT_EQ(box.line_count_, 3);
  EXPECT_EQ(box.char_range_.end_, 11);
  EXPECT_EQ(layout->GetRoot()->box_style_.padding_.top_, 0);
  for (auto* node = layout->GetRoot()->GetFirstChild(); node;
       node = node->GetNext()) {
    const auto* paragraph = static_cast<const LayoutParagraph*>(node);
    EXPECT_EQ(paragraph->box_style_.padding_.top_, 3);
    EXPECT_EQ(paragraph->space_after_, 0);
  }
  const auto* last =
      static_cast<const LayoutParagraph*>(layout->GetRoot()->GetLastChild());
  EXPECT_TRUE(last->links_.empty());
  EXPECT_EQ(last->GetCharRange().start_, 5);

  auto render = layout->BuildRenderTree();
  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  render->Draw(&canvas, context.get());
  canvas.EndPaint();
  ASSERT_EQ(canvas.GetJson().Size(), 1u);
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 2u);
  EXPECT_STREQ(ops[0]["text"].GetString(), "# A");
  EXPECT_STREQ(ops[1]["text"].GetString(), "[b](u)");
}

TEST(MarkdownParserDiscountTest, TightParagraphOmitsOnlyItsOwnSpacing) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownStyle style{};
  MarkdownStyleInitializer::InitialNormalTextStyle(&style);
  style.normal_text_.base_.paragraph_space_ = 12;
  style.normal_text_.block_.padding_top_ = 3;
  MarkdownParserDiscount parser;
  auto* root = parser.Parse("a\n\nb\n\nc");
  ASSERT_EQ(root->GetChildCount(), 3);
  auto* middle =
      static_cast<MarkdownDomNode*>(root->GetFirstChild()->GetNext());
  EXPECT_FALSE(middle->IsTight());
  middle->SetTight(true);

  auto layout = MarkdownLayoutTreeBuilder::Build(root, style, context.get());
  layout->Layout({300, 300, -1, context.get()});
  const auto* first =
      static_cast<const LayoutParagraph*>(layout->GetRoot()->GetFirstChild());
  const auto* second = static_cast<const LayoutParagraph*>(first->GetNext());
  const auto* third = static_cast<const LayoutParagraph*>(second->GetNext());
  for (const auto* paragraph : {first, second, third}) {
    EXPECT_EQ(paragraph->box_style_.padding_.top_, 3);
  }
  EXPECT_EQ(second->GetLayoutBox().border_rect_.GetTop(),
            first->GetLayoutBox().border_rect_.GetBottom() + 12);
  EXPECT_EQ(third->GetLayoutBox().border_rect_.GetTop(),
            second->GetLayoutBox().border_rect_.GetBottom());
  EXPECT_EQ(third->space_after_, 12);
}

TEST(MarkdownParserDiscountTest, PreservesBlockMarkersAndNestedTaskLists) {
  MarkdownParserDiscount parser;
  auto* root = parser.Parse(
      "## 标😀\n\n---\n\n> 3. [x] **done**\n"
      ">    + [ ] todo\n> 4. next");
  ExpectNode(root, Type::kSource, 0, 55);
  ExpectChildren(root, {Type::kHeader, Type::kSplit, Type::kQuote});
  const auto* header = static_cast<MarkdownDomHeader*>(root->GetFirstChild());
  ExpectNode(header, Type::kHeader, 0, 5);
  EXPECT_EQ(header->GetHN(), 2);
  ExpectNode(header->GetFirstChild(), Type::kRawText, 3, 5);
  ExpectNode(header->GetNext(), Type::kSplit, 7, 10);
  auto* quote = root->GetLastChild();
  ExpectNode(quote, Type::kQuote, 12, 55);
  const auto* list = static_cast<MarkdownDomList*>(quote->GetFirstChild());
  ExpectNode(list, Type::kOrderedList, 14, 55);
  EXPECT_EQ(list->GetStart(), 3);
  EXPECT_EQ(list->GetDelimiter(), '.');
  EXPECT_TRUE(list->IsTight());
  ExpectChildren(list, {Type::kListItem, Type::kListItem});
  const auto* first = static_cast<MarkdownDomListItem*>(list->GetFirstChild());
  EXPECT_EQ(first->GetTaskState(), MarkdownTaskState::kChecked);
  ExpectChildren(first, {Type::kParagraph, Type::kUnorderedList});
  ExpectNode(first->GetFirstChild()->GetFirstChild(), Type::kBold, 21, 29);
  const auto* nested = static_cast<MarkdownDomList*>(first->GetLastChild());
  EXPECT_EQ(nested->GetDelimiter(), '+');
  const auto* task = static_cast<MarkdownDomListItem*>(nested->GetFirstChild());
  EXPECT_EQ(task->GetTaskState(), MarkdownTaskState::kUnchecked);
  const auto* last = static_cast<MarkdownDomListItem*>(list->GetLastChild());
  EXPECT_EQ(last->GetTaskState(), MarkdownTaskState::kNone);
  ExpectNode(last->GetFirstChild(), Type::kParagraph, 51, 55);
}

TEST(MarkdownParserDiscountTest, ResetsStateAndHandlesEmptyBlocks) {
  MarkdownParserDiscount parser;
  auto* root = parser.Parse("  - [x]\n\n  - second");
  const auto* list = static_cast<MarkdownDomList*>(root->GetFirstChild());
  EXPECT_FALSE(list->IsTight());
  EXPECT_EQ(list->GetExtraLevel(), 1);
  ExpectNode(list->GetFirstChild(), Type::kListItem, 0, 7);
  EXPECT_EQ(list->GetFirstChild()->GetChildCount(), 0);
  for (const auto* source : {"", "\n\n", "[id]: url"}) {
    root = parser.Parse(source);
    EXPECT_EQ(root->GetType(), Type::kSource);
    EXPECT_EQ(root->GetChildCount(), 0);
  }
  root = parser.Parse("ok");
  ExpectChildren(root, {Type::kParagraph});
  ExpectNode(root->GetFirstChild()->GetFirstChild(), Type::kRawText, 0, 2);
}

TEST(MarkdownParserDiscountTest, OnlyBlankLinesBetweenDirectBlocksLoosenList) {
  MarkdownParserDiscount parser;
  for (const auto* source : {"- first\n\n  second", "- > quote\n\n  next",
                             "- ```\n  code\n  ```\n\n  next"}) {
    const auto* list =
        static_cast<MarkdownDomList*>(parser.Parse(source)->GetFirstChild());
    ASSERT_EQ(list->GetChildCount(), 1) << source;
    ASSERT_EQ(list->GetFirstChild()->GetChildCount(), 2) << source;
    EXPECT_FALSE(list->IsTight()) << source;
  }
  for (const auto* source :
       {"- > first\n  >\n  > second", "- ```\n  first\n\n  second\n  ```",
        "- first\n\noutside"}) {
    const auto* list =
        static_cast<MarkdownDomList*>(parser.Parse(source)->GetFirstChild());
    EXPECT_TRUE(list->IsTight()) << source;
  }
}

TEST(MarkdownParserDiscountTest, DistinguishesLinkDefinitionsFromBlankLines) {
  MarkdownParserDiscount parser;
  auto* root = parser.Parse("- first\n[id]: url\n- second");
  const auto* list = static_cast<MarkdownDomList*>(root->GetFirstChild());
  ExpectChildren(list, {Type::kListItem, Type::kListItem});
  EXPECT_TRUE(list->IsTight());

  root = parser.Parse("- first\n[id]: url\n\n- second\n- third");
  list = static_cast<MarkdownDomList*>(root->GetFirstChild());
  ExpectChildren(list, {Type::kListItem, Type::kListItem, Type::kListItem});
  EXPECT_FALSE(list->IsTight());
}

TEST(MarkdownParserDiscountTest, ComputesNestedListTightnessIndependently) {
  MarkdownParserDiscount parser;
  for (const bool outer_tight : {true, false}) {
    const auto* source = outer_tight ? "- outer\n  1. one\n\n  2. two\n- last"
                                     : "- outer\n\n  1. one\n  2. two\n- last";
    const auto* outer =
        static_cast<MarkdownDomList*>(parser.Parse(source)->GetFirstChild());
    ExpectChildren(outer, {Type::kListItem, Type::kListItem});
    const auto* first = outer->GetFirstChild();
    ExpectChildren(first, {Type::kParagraph, Type::kOrderedList});
    const auto* inner = static_cast<MarkdownDomList*>(first->GetLastChild());
    ExpectChildren(inner, {Type::kListItem, Type::kListItem});
    EXPECT_EQ(outer->IsTight(), outer_tight) << source;
    EXPECT_EQ(inner->IsTight(), !outer_tight) << source;
  }
}

TEST(MarkdownParserDiscountTest, MapsJoinedLinesToOriginalCodePoints) {
  MarkdownParserDiscount parser;
  auto* root = parser.Parse("> 中😀 **一  \n> 二** &amp;\\*");
  const auto* paragraph = root->GetFirstChild()->GetFirstChild();
  ExpectNode(paragraph, Type::kParagraph, 2, 24);
  ExpectChildren(paragraph, {Type::kRawText, Type::kBold, Type::kRawText,
                             Type::kHtmlEntity, Type::kEscape});
  auto* bold = paragraph->GetFirstChild()->GetNext();
  ExpectNode(bold, Type::kBold, 5, 16);
  ExpectNode(bold->GetFirstChild(), Type::kRawText, 7, 8);
  ExpectNode(bold->GetFirstChild()->GetNext(), Type::kBreakLine, 10, 11);
  ExpectNode(bold->GetLastChild(), Type::kRawText, 13, 14);
  auto* escape = paragraph->GetLastChild();
  auto* entity = static_cast<MarkdownDomRawText*>(escape->GetPrevious());
  ExpectNode(entity, Type::kHtmlEntity, 17, 22);
  EXPECT_EQ(entity->GetText(), "&");
  ExpectNode(escape->GetFirstChild(), Type::kRawText, 23, 24);

  root = parser.Parse("> `甲\n> 乙`");
  auto* code = root->GetFirstChild()->GetFirstChild()->GetFirstChild();
  ExpectNode(code, Type::kInlineCode, 2, 9);
  ExpectChildren(code, {Type::kRawText, Type::kBreakLine, Type::kRawText});
  ExpectNode(code->GetFirstChild(), Type::kRawText, 3, 4);
  ExpectNode(code->GetFirstChild()->GetNext(), Type::kBreakLine, 4, 5);
  ExpectNode(code->GetLastChild(), Type::kRawText, 7, 8);

  root = parser.Parse("> $$\n> x_1\n> $$Z");
  auto* p = root->GetFirstChild()->GetFirstChild();
  ExpectNode(p->GetFirstChild(), Type::kFormula, 2, 15);
  ExpectNode(p->GetLastChild(), Type::kRawText, 15, 16);
}

TEST(MarkdownParserDiscountTest, OwnsInlineDataAndCompletesHtmlOnRequest) {
  MarkdownParserDiscount parser(true);
  auto* root = parser.Parse(
      std::string("<span class='red' data-id='7'>[**文**](page \"my title\")"
                  "![*alt*](img width=20 height=10 'cap')"));
  auto* paragraph = root->GetFirstChild();
  ExpectChildren(paragraph, {Type::kInlineHtml});
  auto* html = static_cast<MarkdownDomHtmlNode*>(paragraph->GetFirstChild());
  EXPECT_EQ(html->GetTag(), "span");
  EXPECT_EQ(html->GetClass(), "red");
  ASSERT_EQ(html->GetAttributes().size(), 2u);
  EXPECT_EQ(html->GetAttributes()[1].value, "7");
  ExpectChildren(html, {Type::kLink, Type::kImage});
  auto* link = static_cast<MarkdownDomLink*>(html->GetFirstChild());
  EXPECT_EQ(link->GetUrl(), "page");
  EXPECT_EQ(link->GetTitle(), "my title");
  ExpectChildren(link, {Type::kBold});
  auto* image = static_cast<MarkdownDomImage*>(html->GetLastChild());
  EXPECT_EQ(image->GetUrl(), "img");
  EXPECT_EQ(image->GetAltText(), "*alt*");
  EXPECT_EQ(image->GetWidth(), 20);
  EXPECT_EQ(image->GetHeight(), 10);
  EXPECT_EQ(image->GetCaption(), "cap");
  ExpectChildren(image, {Type::kItalic});

  MarkdownParserDiscount plain;
  ExpectChildren(plain.Parse("<span>unfinished")->GetFirstChild(),
                 {Type::kRawText});
}

TEST(MarkdownParserDiscountTest,
     KeepsCodeLiteralIncludingBlankLinesAndOpenFences) {
  MarkdownParserDiscount parser;
  auto* root = parser.Parse("> ```cpp\n> **x**\n> \n> y\n> ```");
  auto* code = static_cast<MarkdownDomCodeBlock*>(
      root->GetFirstChild()->GetFirstChild());
  ExpectNode(code, Type::kCodeBlock, 2, 29);
  EXPECT_EQ(code->GetInfo(), "cpp");
  ExpectChildren(code, {Type::kRawText, Type::kBreakLine, Type::kBreakLine,
                        Type::kRawText});
  auto* raw = static_cast<MarkdownDomRawText*>(code->GetFirstChild());
  EXPECT_EQ(raw->GetText(), "**x**");
  ExpectNode(raw->GetNext(), Type::kBreakLine, 16, 17);
  ExpectNode(raw->GetNext()->GetNext(), Type::kBreakLine, 19, 20);
  ExpectNode(code->GetLastChild(), Type::kRawText, 22, 23);
  root = parser.Parse("``` text\n*unfinished*");
  ExpectChildren(root->GetFirstChild(), {Type::kRawText});
  EXPECT_EQ(
      static_cast<MarkdownDomRawText*>(root->GetFirstChild()->GetFirstChild())
          ->GetText(),
      "*unfinished*");
}

TEST(MarkdownParserDiscountTest,
     BuildsTableCellsWithInlineContentAndAlignment) {
  MarkdownParserDiscount parser;
  auto* root = parser.Parse(
      "| **名** | B | C |\n| :-- | :-: | --: |\n"
      "| a\\|b | [文](u) |");
  auto* table = static_cast<MarkdownDomTable*>(root->GetFirstChild());
  ExpectNode(table, Type::kTable, 0, 55);
  ExpectChildren(table, {Type::kTableRow, Type::kTableRow});
  EXPECT_EQ(table->GetAligns(),
            (std::vector<MarkdownTextAlign>{MarkdownTextAlign::kLeft,
                                            MarkdownTextAlign::kCenter,
                                            MarkdownTextAlign::kRight}));
  auto* header = static_cast<MarkdownDomTableCell*>(
      table->GetFirstChild()->GetFirstChild());
  EXPECT_TRUE(header->IsHeader());
  ExpectNode(header->GetFirstChild(), Type::kBold, 2, 7);
  auto* row = table->GetLastChild();
  ExpectNode(row, Type::kTableRow, 38, 55);
  ASSERT_EQ(row->GetChildCount(), 3);
  auto* cell = static_cast<MarkdownDomTableCell*>(row->GetFirstChild());
  EXPECT_FALSE(cell->IsHeader());
  ExpectChildren(cell, {Type::kRawText, Type::kEscape, Type::kRawText});
  auto* second = static_cast<MarkdownDomTableCell*>(cell->GetNext());
  EXPECT_EQ(second->GetAlign(), MarkdownTextAlign::kCenter);
  ExpectNode(second->GetFirstChild(), Type::kLink, 47, 53);
  EXPECT_EQ(row->GetLastChild()->GetChildCount(), 0);
}

TEST(MarkdownParserDiscountTest, PreservesTextAndRangesAroundEmbeddedTable) {
  MarkdownParserDiscount parser;
  auto* root = parser.Parse("前\n文\n|a|\n|-|\n|值|\n后\n文\n# H  \nend");
  ExpectChildren(root, {Type::kParagraph, Type::kTable, Type::kParagraph,
                        Type::kHeader, Type::kParagraph});
  auto* before = root->GetFirstChild();
  auto* table = before->GetNext();
  auto* after = table->GetNext();
  auto* header = after->GetNext();
  ExpectNode(before, Type::kParagraph, 0, 3);
  ExpectNode(table, Type::kTable, 4, 15);
  ExpectNode(after, Type::kParagraph, 16, 19);
  ExpectNode(header, Type::kHeader, 20, 25);
  ExpectNode(header->GetNext(), Type::kParagraph, 26, 29);
  auto* cell = table->GetLastChild()->GetFirstChild();
  EXPECT_EQ(static_cast<MarkdownDomRawText*>(cell->GetFirstChild())->GetText(),
            "值");
  EXPECT_EQ(static_cast<MarkdownDomRawText*>(after->GetFirstChild())->GetText(),
            "后");
}

TEST(MarkdownParserDiscountTest, FeedsLayoutTreeBuilderThroughParserInterface) {
  MarkdownParserDiscount parser;
  MarkdownParser& base = parser;
  auto* root = base.Parse(
      "$$x+y$$\n\n[**文**](url) $z$\n\n"
      "[[ref]]{{tag}}\n***both*** ~~gone~~ `a`",
      nullptr);
  ExpectChildren(root, {Type::kFormula, Type::kParagraph, Type::kParagraph});
  ExpectChildren(root->GetLastChild(),
                 {Type::kDoubleBracket, Type::kDoubleBraces, Type::kBreakLine,
                  Type::kBoldItalic, Type::kRawText, Type::kDelete,
                  Type::kRawText, Type::kInlineCode});
  MarkdownStyle style{};
  MarkdownStyleInitializer::InitialNormalTextStyle(&style);
  MarkdownStyleInitializer::InitialOtherStyleByNormalTextStyle(&style);
  auto tree = MarkdownLayoutTreeBuilder::Build(root, style);
  parser.Parse("");
  auto* first = tree->GetRoot()->GetFirstChild();
  const auto* formula =
      static_cast<const LayoutPlaceholder*>(first->GetFirstChild());
  const auto& display = std::get<LayoutPlaceholder::Formula>(formula->payload_);
  EXPECT_TRUE(display.display_);
  EXPECT_EQ(display.text_, "x+y");
  const auto* p = static_cast<const LayoutParagraph*>(first->GetNext());
  ASSERT_EQ(p->links_.size(), 1u);
  EXPECT_EQ(p->links_[0].url_, "url");
  EXPECT_EQ(p->links_[0].range_.end_, 1);
  const auto* last = static_cast<const LayoutPlaceholder*>(p->GetLastChild());
  const auto& in_text = std::get<LayoutPlaceholder::Formula>(last->payload_);
  EXPECT_FALSE(in_text.display_);
  EXPECT_EQ(in_text.text_, "z");
}

}  // namespace
}  // namespace serval::markdown::testing
