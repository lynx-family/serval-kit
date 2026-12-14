// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/parser/builder/markdown_layout_tree_builder.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/element/markdown_attachments.h"
#include "markdown/style/markdown_style_initializer.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_canvas.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"

namespace serval::markdown::testing {
namespace {

using Type = MarkdownDomType;

MarkdownStyle MakeStyle() {
  MarkdownStyle style{};
  MarkdownStyleInitializer::InitialNormalTextStyle(&style);
  MarkdownStyleInitializer::InitialOtherStyleByNormalTextStyle(&style);
  MarkdownStyleInitializer::InitialBoldStyle(&style);
  MarkdownStyleInitializer::InitialItalicStyle(&style);
  return style;
}

TEST(MarkdownLayoutTreeBuilderTest, OwnsContentAcrossLayoutAndPrefixDrawing) {
  auto context = CreateTestMarkdownSharedContext();
  std::unique_ptr<MarkdownLayoutTree> tree;
  {
    auto style = MakeStyle();
    style.normal_text_.block_.padding_left_ = 5;
    style.h2_.base_.font_size_ = 22;
    style.h2_.block_.margin_bottom_ = 6;
    style.code_block_.scroll_.scroll_x_ = true;
    MarkdownDomNode source(Type::kSource);
    source.SetSourceRange({0, 19});
    MarkdownDomHeader heading;
    heading.SetHN(2);
    heading.SetSourceRange({0, 5});
    MarkdownDomRawText title(Type::kRawText);
    title.SetText("甲乙");
    title.SetSourceRange({3, 5});
    heading.AppendChild(&title);
    MarkdownDomNode split(Type::kSplit);
    MarkdownDomCodeBlock code;
    MarkdownDomRawText body(Type::kRawText);
    body.SetText("x");
    code.AppendChild(&body);
    source.AppendChild(&heading);
    source.AppendChild(&split);
    source.AppendChild(&code);
    tree = MarkdownLayoutTreeBuilder::Build(&source, style);
  }
  const auto* root = tree->GetRoot();
  EXPECT_EQ(root->GetSourceRange().end_, 19);
  EXPECT_EQ(root->box_style_.padding_.left_, 0);
  ASSERT_EQ(root->GetChildCount(), 3);
  const auto* heading =
      static_cast<const LayoutParagraph*>(root->GetFirstChild());
  EXPECT_EQ(heading->box_style_.margin_.bottom_, 6);
  EXPECT_EQ(heading->box_style_.padding_.left_, 0);
  EXPECT_EQ(heading->GetSourceRange().end_, 5);
  const auto* title = static_cast<const LayoutText*>(heading->GetFirstChild());
  EXPECT_EQ(title->GetSourceRange().start_, 3);
  EXPECT_EQ(title->style_.GetTextSize(), 22);
  EXPECT_TRUE(title->style_.GetBold());
  EXPECT_EQ(heading->GetNext()->GetType(), LayoutNodeType::kSplit);
  const auto* code = static_cast<const LayoutParagraph*>(root->GetLastChild());
  EXPECT_EQ(code->GetSyntaxType(), MarkdownSyntaxType::kCodeBlock);
  EXPECT_TRUE(code->scroll_x_);
  EXPECT_GT(code->box_style_.border_width_.left_, 0);

  tree->Layout({300, 300, -1, context.get()});
  EXPECT_EQ(root->GetCharRange().end_, 3);
  auto render = tree->BuildRenderTree();
  tree->Layout({300, 300, 1, context.get()});
  EXPECT_EQ(root->GetCharRange().end_, 2);
  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  render->Draw(&canvas, context.get(), 2);
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 2u);
  EXPECT_STREQ(ops[0]["text"].GetString(), "甲乙");
  EXPECT_STREQ(ops[1]["op"].GetString(), "line");
}

TEST(MarkdownLayoutTreeBuilderTest, FlattensStylesAndKeepsLocalLinkOffsets) {
  auto style = MakeStyle();
  style.link_.base_.color_ = 0xff123456;
  style.inline_code_.block_.padding_left_ = 2;
  style.inline_code_.block_.padding_right_ = 3;
  MarkdownDomNode paragraph(Type::kParagraph);
  MarkdownDomRawText lead(Type::kRawText);
  lead.SetText("甲");
  MarkdownDomRawText escaped(Type::kEscape);
  escaped.SetText("*");
  MarkdownDomLink link;
  link.SetUrl("url");
  link.SetTitle("title");
  MarkdownDomNode bold(Type::kBold);
  MarkdownDomNode italic(Type::kItalic);
  MarkdownDomRawText word(Type::kRawText);
  word.SetText("乙");
  italic.AppendChild(&word);
  bold.AppendChild(&italic);
  link.AppendChild(&bold);
  MarkdownDomImage image;
  image.SetUrl("img");
  image.SetAltText("pic");
  image.SetCaption("caption");
  image.SetWidth(16);
  link.AppendChild(&image);
  MarkdownDomNode code(Type::kInlineCode);
  MarkdownDomRawText code_text(Type::kRawText);
  code_text.SetText("C");
  code.AppendChild(&code_text);
  MarkdownDomNode newline(Type::kBreakLine);
  MarkdownDomRawText tail(Type::kHtmlEntity);
  tail.SetText("&");
  paragraph.AppendChild(&lead);
  paragraph.AppendChild(&escaped);
  paragraph.AppendChild(&link);
  paragraph.AppendChild(&code);
  paragraph.AppendChild(&newline);
  paragraph.AppendChild(&tail);

  auto tree = MarkdownLayoutTreeBuilder::Build(&paragraph, style);
  const auto* p =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  ASSERT_EQ(p->GetChildCount(), 7);
  const auto* prefix = static_cast<const LayoutText*>(p->GetFirstChild());
  EXPECT_EQ(prefix->text_, "甲*");
  const auto* text = static_cast<const LayoutText*>(prefix->GetNext());
  EXPECT_TRUE(text->style_.GetBold());
  EXPECT_TRUE(text->style_.GetItalic());
  EXPECT_EQ(text->style_.GetForegroundColor(), 0xff123456u);
  const auto* pic = static_cast<const LayoutPlaceholder*>(text->GetNext());
  EXPECT_EQ(pic->alt_text_, "pic");
  const auto& request = std::get<LayoutPlaceholder::Image>(pic->payload_);
  EXPECT_EQ(request.url_, "img");
  EXPECT_EQ(request.width_, 16);
  ASSERT_TRUE(request.caption_);
  EXPECT_EQ(request.caption_->text_, "caption");
  ASSERT_EQ(p->links_.size(), 1u);
  EXPECT_EQ(p->links_[0].url_, "url");
  EXPECT_EQ(p->links_[0].title_, "title");
  EXPECT_EQ(p->links_[0].range_.start_, 2);
  EXPECT_EQ(p->links_[0].range_.end_, 4);
  ASSERT_EQ(p->inline_attachments_.size(), 1u);
  EXPECT_EQ(p->inline_attachments_[0]->start_index_, 4);
  EXPECT_EQ(p->inline_attachments_[0]->end_index_, 5);
  const auto* last = static_cast<const LayoutText*>(p->GetLastChild());
  EXPECT_FALSE(last->style_.GetBold());
  EXPECT_FALSE(last->style_.GetItalic());
  EXPECT_EQ(last->text_, "\n&");
  auto context = CreateTestMarkdownSharedContext();
  tree->Layout({300, 300, -1, context.get()});
  EXPECT_EQ(p->GetCharRange().end_, 7);
}

TEST(MarkdownLayoutTreeBuilderTest, RestoresTextStyleAfterNestedInlines) {
  auto style = MakeStyle();
  style.normal_text_.base_.color_ = 0xff112233;
  style.link_.base_.color_ = 0xff445566;
  MarkdownDomNode paragraph(Type::kParagraph);
  MarkdownDomLink link;
  MarkdownDomNode ref(Type::kDoubleBracket);
  MarkdownDomRawText label(Type::kRawText);
  label.SetText("ref");
  ref.AppendChild(&label);
  MarkdownDomNode bold(Type::kBold);
  MarkdownDomRawText first(Type::kRawText);
  first.SetText("甲");
  bold.AppendChild(&first);
  MarkdownDomRawText second(Type::kRawText);
  second.SetText("乙");
  link.AppendChild(&ref);
  link.AppendChild(&bold);
  link.AppendChild(&second);
  MarkdownDomRawText tail(Type::kRawText);
  tail.SetText("丙");
  paragraph.AppendChild(&link);
  paragraph.AppendChild(&tail);

  auto tree = MarkdownLayoutTreeBuilder::Build(&paragraph, style);
  const auto* p =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  ASSERT_EQ(p->links_.size(), 1u);
  EXPECT_EQ(p->links_[0].range_.start_, 0);
  EXPECT_EQ(p->links_[0].range_.end_, 2);
  ASSERT_EQ(p->GetChildCount(), 4);
  const auto* strong =
      static_cast<const LayoutText*>(p->GetFirstChild()->GetNext());
  EXPECT_TRUE(strong->style_.GetBold());
  const auto* linked = static_cast<const LayoutText*>(strong->GetNext());
  EXPECT_EQ(linked->text_, "乙");
  EXPECT_FALSE(linked->style_.GetBold());
  EXPECT_EQ(linked->style_.GetForegroundColor(), 0xff445566u);
  const auto* plain = static_cast<const LayoutText*>(linked->GetNext());
  EXPECT_EQ(plain->text_, "丙");
  EXPECT_EQ(plain->style_.GetForegroundColor(), 0xff112233u);
}

TEST(MarkdownLayoutTreeBuilderTest, ResolvesNestedListMarkersAndQuoteStyles) {
  auto style = MakeStyle();
  style.quote_.base_.font_size_ = 19;
  style.quote_.indent_.indent_ = 8;
  style.ordered_list_.ordered_list_.number_type_ = MarkdownNumberType::kNumber;
  style.unordered_list_marker_.marker_.mark_type_ = MarkdownMarkType::kMixed;
  MarkdownDomNode quote(Type::kQuote);
  MarkdownDomList list(Type::kOrderedList);
  list.SetStart(3);
  list.SetDelimiter(')');
  MarkdownDomListItem item;
  MarkdownDomNode paragraph(Type::kParagraph);
  MarkdownDomRawText text(Type::kRawText);
  text.SetText("body");
  paragraph.AppendChild(&text);
  item.AppendChild(&paragraph);
  MarkdownDomList nested(Type::kUnorderedList);
  MarkdownDomListItem bullet;
  nested.AppendChild(&bullet);
  item.AppendChild(&nested);
  MarkdownDomListItem task;
  task.SetTaskState(MarkdownTaskState::kChecked);
  list.AppendChild(&item);
  list.AppendChild(&task);
  quote.AppendChild(&list);

  auto tree = MarkdownLayoutTreeBuilder::Build(&quote, style);
  const auto* q =
      static_cast<const LayoutQuote*>(tree->GetRoot()->GetFirstChild());
  EXPECT_EQ(q->indent_, 8);
  auto* group = q->GetFirstChild();
  EXPECT_EQ(group->GetSyntaxType(), MarkdownSyntaxType::kOrderedList);
  auto* first = static_cast<const LayoutListItem*>(group->GetFirstChild());
  ASSERT_TRUE(first->marker_);
  EXPECT_EQ(std::get<LayoutListMarker::Ordered>(first->marker_->content_).text_,
            "3)");
  auto* run =
      static_cast<const LayoutText*>(first->GetFirstChild()->GetFirstChild());
  EXPECT_EQ(run->style_.GetTextSize(), 19);
  auto* inner = static_cast<const LayoutListItem*>(
      first->GetLastChild()->GetFirstChild());
  ASSERT_TRUE(inner->marker_);
  EXPECT_EQ(std::get<MarkdownUnorderedListMarkerStyle>(inner->marker_->content_)
                .marker_.mark_type_,
            MarkdownMarkType::kRing);
  auto* last = static_cast<const LayoutListItem*>(first->GetNext());
  ASSERT_TRUE(last->marker_);
  EXPECT_EQ(std::get<LayoutListMarker::Task>(last->marker_->content_).state_,
            MarkdownTaskState::kChecked);
  auto context = CreateTestMarkdownSharedContext();
  tree->Layout({300, 300, -1, context.get()});
  EXPECT_EQ(q->GetCharRange().end_, 4);
  EXPECT_TRUE(last->GetLayoutBox().placed_);
}

TEST(MarkdownLayoutTreeBuilderTest, PreservesTableStructureAndCellOverrides) {
  auto style = MakeStyle();
  style.table_header_.base_.font_size_ = 21;
  style.table_header_.base_.background_color_ = 0xff123456;
  style.table_header_.block_.padding_left_ = 17;
  style.table_cell_.base_.background_color_ = 0;
  MarkdownDomTable table;
  table.SetAligns({MarkdownTextAlign::kRight});
  MarkdownDomNode header(Type::kTableRow);
  MarkdownDomTableCell th;
  th.SetHeader(true);
  th.SetSourceRange({1, 3});
  MarkdownDomRawText label(Type::kRawText);
  label.SetText("AB");
  th.AppendChild(&label);
  header.AppendChild(&th);
  MarkdownDomNode row(Type::kTableRow);
  MarkdownDomTableCell cell;
  cell.SetAlign(MarkdownTextAlign::kCenter);
  MarkdownDomRawText value(Type::kRawText);
  value.SetText("丙");
  cell.AppendChild(&value);
  row.AppendChild(&cell);
  MarkdownDomTableCell side_header;
  side_header.SetHeader(true);
  row.AppendChild(&side_header);
  table.AppendChild(&header);
  table.AppendChild(&row);
  auto tree = MarkdownLayoutTreeBuilder::Build(&table, style);
  auto* grid = tree->GetRoot()->GetFirstChild();
  ASSERT_EQ(grid->GetType(), LayoutNodeType::kTable);
  auto* first = static_cast<const LayoutTableRow*>(grid->GetFirstChild());
  EXPECT_TRUE(first->IsHeader());
  auto* head = static_cast<const LayoutTableCell*>(first->GetFirstChild());
  EXPECT_EQ(head->GetSourceRange().start_, 1);
  EXPECT_EQ(head->align_, MarkdownTextAlign::kRight);
  auto* title = static_cast<const LayoutParagraph*>(head->GetFirstChild());
  EXPECT_EQ(title->paragraph_style_.GetDefaultStyle().GetTextSize(), 21);
  auto* body = static_cast<const LayoutParagraph*>(
      grid->GetLastChild()->GetFirstChild()->GetFirstChild());
  EXPECT_EQ(body->paragraph_style_.GetHorizontalAlign(),
            tttext::ParagraphHorizontalAlignment::kCenter);
  const auto* side =
      static_cast<const LayoutTableCell*>(grid->GetLastChild()->GetLastChild());
  EXPECT_EQ(side->box_style_.padding_.left_, 17);
  EXPECT_EQ(side->background_color_, 0xff123456u);
  auto context = CreateTestMarkdownSharedContext();
  tree->Layout({300, 300, -1, context.get()});
  EXPECT_EQ(body->GetCharRange().start_, 2);
  EXPECT_EQ(body->GetCharRange().end_, 3);
}

TEST(MarkdownLayoutTreeBuilderTest, ResolvesInlineStylesInListParagraph) {
  auto style = MakeStyle();
  style.normal_text_.block_.padding_left_ = 5;
  style.unordered_list_.base_.paragraph_space_ = 8;
  auto& red = style.span_styles_["red"];
  MarkdownStyleInitializer::InitializeSpanStyle(&red);
  red.base_.color_ = 0xffee0000;
  red.base_.font_size_ = 18;
  auto& large = style.span_styles_["large"];
  MarkdownStyleInitializer::InitializeSpanStyle(&large);
  large.base_.font_size_ = 24;
  MarkdownDomList list(Type::kUnorderedList);
  list.SetTight(true);
  MarkdownDomListItem item;
  list.AppendChild(&item);
  MarkdownDomNode paragraph(Type::kParagraph);
  item.AppendChild(&paragraph);
  MarkdownDomHtmlNode span;
  span.SetTag("span");
  span.AddAttribute("class", " \tred  unknown\tlarge \t");
  MarkdownDomRawText text(Type::kRawText);
  text.SetText("文");
  span.AppendChild(&text);
  paragraph.AppendChild(&span);
  MarkdownDomNode ref(Type::kDoubleBracket);
  MarkdownDomRawText label(Type::kRawText);
  label.SetText("1");
  ref.AppendChild(&label);
  paragraph.AppendChild(&ref);
  MarkdownDomImage view;
  view.SetUrl("inlineview://badge");
  paragraph.AppendChild(&view);
  MarkdownDomLink link;
  MarkdownDomFormula formula;
  formula.SetText("x+y");
  link.AppendChild(&formula);
  paragraph.AppendChild(&link);

  auto tree = MarkdownLayoutTreeBuilder::Build(&list, style);
  const auto* entry = tree->GetRoot()->GetFirstChild()->GetFirstChild();
  ASSERT_EQ(entry->GetChildCount(), 1);
  EXPECT_EQ(static_cast<const LayoutListItem*>(entry)->space_after_, 0);
  auto* p = static_cast<const LayoutParagraph*>(entry->GetFirstChild());
  EXPECT_EQ(p->space_after_, 8);
  EXPECT_EQ(p->box_style_.padding_.left_, 0);
  ASSERT_EQ(p->GetChildCount(), 4);
  auto* word = static_cast<const LayoutText*>(p->GetFirstChild());
  EXPECT_EQ(word->style_.GetForegroundColor(), 0xffee0000u);
  EXPECT_EQ(word->style_.GetTextSize(), 24);
  auto* badge = static_cast<const LayoutPlaceholder*>(word->GetNext());
  EXPECT_EQ(
      std::get<LayoutPlaceholder::DoubleBracketRef>(badge->payload_).text_,
      "1");
  auto* icon = static_cast<const LayoutPlaceholder*>(badge->GetNext());
  EXPECT_EQ(std::get<LayoutPlaceholder::InlineView>(icon->payload_).id_,
            "badge");
  auto* equation = static_cast<const LayoutPlaceholder*>(icon->GetNext());
  const auto& payload =
      std::get<LayoutPlaceholder::Formula>(equation->payload_);
  EXPECT_EQ(payload.text_, "x+y");
  EXPECT_FALSE(payload.display_);
  ASSERT_EQ(p->links_.size(), 1u);
  EXPECT_EQ(p->links_[0].range_.start_, 2);
  EXPECT_EQ(p->links_[0].range_.end_, 3);
}

TEST(MarkdownLayoutTreeBuilderTest, KeepsBlockFormulaInItsOwnParagraph) {
  MarkdownDomNode root(Type::kSource);
  MarkdownDomFormula formula;
  formula.SetText("x+y");
  formula.SetSourceRange({0, 7});
  root.AppendChild(&formula);
  MarkdownDomNode paragraph(Type::kParagraph);
  MarkdownDomRawText text(Type::kRawText);
  text.SetText("next");
  paragraph.AppendChild(&text);
  root.AppendChild(&paragraph);

  auto tree = MarkdownLayoutTreeBuilder::Build(&root, MakeStyle());
  ASSERT_EQ(tree->GetRoot()->GetChildCount(), 2);
  const auto* first = tree->GetRoot()->GetFirstChild();
  ASSERT_EQ(first->GetType(), LayoutNodeType::kParagraph);
  EXPECT_EQ(first->GetSourceRange().end_, 7);
  ASSERT_EQ(first->GetChildCount(), 1);
  const auto* run =
      static_cast<const LayoutPlaceholder*>(first->GetFirstChild());
  EXPECT_TRUE(std::get<LayoutPlaceholder::Formula>(run->payload_).display_);
  EXPECT_EQ(first->GetNext()->GetChildCount(), 1);
}

TEST(MarkdownLayoutTreeBuilderTest, BorrowsReplacementsAcrossLayoutPasses) {
  class Loader : public MockMarkdownResourceLoader {
   public:
    MarkdownReplacementView LoadReplacementView(void* data, int32_t id, float,
                                                float) override {
      calls.emplace_back(data, id);
      return {};
    }
    std::vector<std::pair<void*, int32_t>> calls;
  } loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  int data = 42;
  MarkdownDomNode root(Type::kSource);
  MarkdownDomPlaceHolder block;
  MarkdownDomNode paragraph(Type::kParagraph);
  MarkdownDomPlaceHolder replacement;
  replacement.SetData(&data);
  root.AppendChild(&block);
  root.AppendChild(&paragraph);
  paragraph.AppendChild(&replacement);

  auto tree =
      MarkdownLayoutTreeBuilder::Build(&root, MakeStyle(), context.get());
  EXPECT_TRUE(loader.calls.empty());
  for (float width : {300.f, 200.f}) {
    loader.calls.clear();
    tree->Layout({width, 300, -1, context.get()});
    ASSERT_EQ(loader.calls.size(), 2u);
    EXPECT_EQ(loader.calls[0].first, &block);
    EXPECT_EQ(loader.calls[0].second, 2);
    EXPECT_EQ(loader.calls[1].first, &data);
    EXPECT_EQ(loader.calls[1].second, 4);
  }
}

}  // namespace
}  // namespace serval::markdown::testing
