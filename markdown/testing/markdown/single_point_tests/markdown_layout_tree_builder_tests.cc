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
#include "markdown/parser/embed/markdown_parser_discount.h"
#include "markdown/style/markdown_style_initializer.h"
#include "markdown/utils/markdown_screen_metrics.h"
#include "markdown/view/markdown_view_measurer.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_canvas.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"
#include "testing/markdown/mock_platform/mock_run_delegate.h"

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
  style.image_caption_.base_.background_color_ = 0x80334455;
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
  EXPECT_EQ(request.caption_->style_.GetDefaultStyle().GetBackgroundColor(),
            0x80334455u);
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

TEST(MarkdownLayoutTreeBuilderTest, ScalesOnlyExplicitImageDimensions) {
  class Loader final : public MockMarkdownResourceLoader {
   public:
    std::vector<std::pair<float, float>> sizes_;
    std::shared_ptr<MarkdownDrawable> LoadImage(const char* src, float width,
                                                float height, float max_width,
                                                float max_height,
                                                float radius) override {
      sizes_.emplace_back(width, height);
      return MockMarkdownResourceLoader::LoadImage(
          src, width, height, max_width, max_height, radius);
    }
  } loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = MakeStyle();
  style.image_.size_.width_ = 13;
  style.image_.size_.height_ = 7;
  MarkdownParserDiscount parser;
  auto* source = parser.Parse(
      "![alt](img width=20 height=10) "
      "![b](img width=12.5) ![c](img)");
  const float density = MarkdownScreenMetrics::GetDensity();
  MarkdownScreenMetrics::SetDensity(2);
  auto tree = MarkdownLayoutTreeBuilder::Build(source, style, context.get());
  tree->Layout({300, 1000, -1, context.get()});
  MarkdownScreenMetrics::SetDensity(density);

  EXPECT_EQ(loader.sizes_,
            (std::vector<std::pair<float, float>>{{40, 20}, {25, 7}, {13, 7}}));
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
  style.quote_.base_.background_color_ = 0x80112233;
  style.ordered_list_.base_.background_color_ = 0x80445566;
  style.unordered_list_.base_.background_color_ = 0x80778899;
  MarkdownStyleInitializer::InitialOrderedListNumberStyle(&style);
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
  EXPECT_EQ(q->background_color_, 0x80112233u);
  auto* group = static_cast<const LayoutBlock*>(q->GetFirstChild());
  EXPECT_EQ(group->background_color_, 0x80445566u);
  EXPECT_EQ(group->GetSyntaxType(), MarkdownSyntaxType::kOrderedList);
  auto* first = static_cast<const LayoutListItem*>(group->GetFirstChild());
  ASSERT_TRUE(first->marker_);
  const auto& number =
      std::get<LayoutListMarker::Ordered>(first->marker_->content_);
  EXPECT_EQ(number.text_, "3)");
  EXPECT_EQ(number.style_.GetBackgroundColor(), group->background_color_);
  auto* p = static_cast<const LayoutParagraph*>(first->GetFirstChild());
  EXPECT_EQ(p->background_color_, 0u);
  auto* run = static_cast<const LayoutText*>(p->GetFirstChild());
  EXPECT_EQ(run->style_.GetBackgroundColor(), 0u);
  EXPECT_EQ(run->style_.GetTextSize(), 19);
  EXPECT_EQ(
      static_cast<const LayoutBlock*>(first->GetLastChild())->background_color_,
      0x80778899u);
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
  style.table_header_.base_.text_overflow_ = MarkdownTextOverflow::kEllipsis;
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
  EXPECT_EQ(title->text_overflow_, MarkdownTextOverflow::kEllipsis);
  EXPECT_EQ(title->paragraph_style_.GetDefaultStyle().GetTextSize(), 21);
  EXPECT_EQ(first->background_color_, 0xff123456u);
  EXPECT_EQ(title->paragraph_style_.GetDefaultStyle().GetBackgroundColor(), 0u);
  EXPECT_EQ(static_cast<const LayoutText*>(title->GetFirstChild())
                ->style_.GetBackgroundColor(),
            0u);
  auto* body = static_cast<const LayoutParagraph*>(
      grid->GetLastChild()->GetFirstChild()->GetFirstChild());
  EXPECT_EQ(body->text_overflow_, MarkdownTextOverflow::kClip);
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

TEST(MarkdownLayoutTreeBuilderTest, StandaloneParagraphTagOverridesDefaults) {
  auto style = MakeStyle();
  style.normal_text_.base_.line_space_ = 2;
  style.normal_text_.block_.padding_left_ = 4;
  style.normal_text_.block_.margin_right_ = 5;
  auto& card = style.span_styles_["card"];
  MarkdownStyleInitializer::InitializeSpanStyle(&card);
  card.base_.font_size_ = 24;
  card.base_.line_height_ = 46;
  card.base_.text_align_ = MarkdownTextAlign::kRight;
  card.base_.text_indent_ = 7;
  card.base_.paragraph_space_ = 15;
  card.block_.margin_top_ = 6;
  card.block_.margin_bottom_ = 8;
  card.block_.padding_top_ = 3;
  card.block_.padding_bottom_ = 5;
  card.block_.padding_left_ = 30;
  card.block_.margin_right_ = 40;

  MarkdownParserDiscount parser;
  auto* root =
      parser.Parse("<p class='card'>Hi **bold**<br>[go](url)</p>\n\nnext");
  auto tree = MarkdownLayoutTreeBuilder::Build(root, style);
  ASSERT_EQ(tree->GetRoot()->GetChildCount(), 2);
  const auto* first =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  const auto& metrics = first->paragraph_style_;
  EXPECT_EQ(metrics.GetLineHeightInPx(), 46);
  EXPECT_EQ(metrics.GetLineSpaceAfterPx(), 2);
  EXPECT_EQ(metrics.GetHorizontalAlign(),
            tttext::ParagraphHorizontalAlignment::kRight);
  EXPECT_EQ(metrics.GetFirstLineIndentInPx(), 7);
  EXPECT_EQ(metrics.GetDefaultStyle().GetTextSize(), 24);
  EXPECT_EQ(first->space_after_, 15);
  const auto& box = first->box_style_;
  EXPECT_EQ(box.margin_.top_, 6);
  EXPECT_EQ(box.margin_.bottom_, 8);
  EXPECT_EQ(box.padding_.top_, 3);
  EXPECT_EQ(box.padding_.bottom_, 5);
  EXPECT_EQ(box.padding_.left_, 30);
  EXPECT_EQ(box.margin_.right_, 40);

  const auto* text = static_cast<const LayoutText*>(first->GetFirstChild());
  EXPECT_EQ(text->style_.GetTextSize(), style.normal_text_.base_.font_size_);
  EXPECT_TRUE(
      static_cast<const LayoutText*>(text->GetNext())->style_.GetBold());
  ASSERT_EQ(first->links_.size(), 1u);
  EXPECT_EQ(first->links_[0].range_.start_, 8);
  EXPECT_EQ(first->links_[0].range_.end_, 10);
  const auto* next = static_cast<const LayoutParagraph*>(first->GetNext());
  EXPECT_EQ(next->paragraph_style_.GetLineHeightInPx(),
            style.normal_text_.base_.line_height_);
  EXPECT_EQ(next->space_after_, style.normal_text_.base_.paragraph_space_);
  EXPECT_EQ(next->box_style_.padding_.left_, 4);
  EXPECT_EQ(next->box_style_.margin_.right_, 5);
}

TEST(MarkdownLayoutTreeBuilderTest, ParagraphTagAppliesAllBoxEdges) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  style.normal_text_.block_.max_width_ = 100;
  auto& card = style.span_styles_["card"];
  MarkdownStyleInitializer::InitializeSpanStyle(&card);
  card.base_.line_height_ = 30;
  card.base_.paragraph_space_ = 0;
  card.block_.margin_top_ = 6;
  card.block_.margin_right_ = 13;
  card.block_.margin_bottom_ = 8;
  card.block_.margin_left_ = 11;
  card.block_.padding_top_ = 3;
  card.block_.padding_right_ = 7;
  card.block_.padding_bottom_ = 5;
  card.block_.padding_left_ = 9;

  MarkdownParserDiscount parser;
  auto* root = parser.Parse("<p class='card'>abc</p>\n\nnext");
  auto tree = MarkdownLayoutTreeBuilder::Build(root, style, context.get());
  tree->Layout({200, 300, -1, context.get()});
  const auto* first =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  const auto* next = static_cast<const LayoutParagraph*>(first->GetNext());
  EXPECT_EQ(first->box_style_.max_width_, 0);
  EXPECT_EQ(next->GetLayoutBox().border_rect_.GetWidth(), 68);
  EXPECT_EQ(first->GetLayoutBox().border_rect_, RectF(11, 6, 67, 38));
  EXPECT_EQ(first->GetLayoutBox().content_rect_, RectF(9, 3, 51, 30));
  EXPECT_EQ(tree->GetRoot()->GetLayoutBox().border_rect_.GetWidth(), 91);
  EXPECT_EQ(next->GetLayoutBox().border_rect_.GetTop(), 52);
  auto render = tree->BuildRenderTree();
  const auto* card_text =
      static_cast<const RenderParagraph*>(render->GetNode(1));
  const auto* next_text =
      static_cast<const RenderParagraph*>(render->GetNode(2));
  EXPECT_EQ(card_text->GetRect(), RectF(20, 9, 51, 30));
  EXPECT_EQ(card_text->GetRegion()->GetPageWidth(), 160);
  EXPECT_EQ(next_text->GetRegion()->GetPageWidth(), 100);
}

TEST(MarkdownLayoutTreeBuilderTest, ParagraphTagRequiresSingleMatchingChild) {
  auto style = MakeStyle();
  auto& card = style.span_styles_["card"];
  MarkdownStyleInitializer::InitializeSpanStyle(&card);
  card.base_.line_height_ = 46;
  card.block_.margin_top_ = 6;
  MarkdownParserDiscount parser;
  for (auto* source :
       {"before<p class='card'>a</p>", "<p class='card'>a</p>b",
        "<p class='card'>a</p><p class='card'>b</p>", "<p>a</p>",
        "<p class='unknown'>a</p>", "<p class='card other'>a</p>",
        "**<p class='card'>a</p>**"}) {
    SCOPED_TRACE(source);
    auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse(source), style);
    const auto* p =
        static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
    EXPECT_EQ(p->paragraph_style_.GetLineHeightInPx(),
              style.normal_text_.base_.line_height_);
    EXPECT_EQ(p->box_style_.margin_.top_, 0);
  }
}

TEST(MarkdownLayoutTreeBuilderTest,
     ParagraphTagPreservesObjectAndSpacingRules) {
  auto style = MakeStyle();
  auto& card = style.span_styles_["card"];
  MarkdownStyleInitializer::InitializeSpanStyle(&card);
  card.base_.line_height_ = 40;
  MarkdownParserDiscount parser;
  auto* root = parser.Parse("<p class='card'>![alt](img)</p>");
  auto* node = static_cast<MarkdownDomNode*>(root->GetFirstChild());
  auto tree = MarkdownLayoutTreeBuilder::Build(root, style);
  const auto* p =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  EXPECT_EQ(p->paragraph_style_.GetLineHeightRule(),
            tttext::RulerType::kAtLeast);
  EXPECT_EQ(p->paragraph_style_.GetLineHeightInPx(), 40);
  EXPECT_EQ(p->space_after_, style.normal_text_.base_.paragraph_space_);
  card.base_.paragraph_space_ = 0;
  tree = MarkdownLayoutTreeBuilder::Build(root, style);
  p = static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  EXPECT_EQ(p->space_after_, 0);
  card.base_.paragraph_space_ = 15;
  node->SetTight(true);
  tree = MarkdownLayoutTreeBuilder::Build(root, style);
  p = static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  EXPECT_EQ(p->space_after_, 0);
}

TEST(MarkdownLayoutTreeBuilderTest, InlineHtmlReusesBoldAndItalicStyles) {
  auto style = MakeStyle();
  style.bold_.base_.color_ = 0xff123456;
  style.italic_.base_.font_size_ = 23;
  MarkdownParserDiscount parser;
  auto* root = parser.Parse("<strong>A<em>B</em>C</strong><i>D<b>E</b></i>F");
  auto tree = MarkdownLayoutTreeBuilder::Build(root, style);
  const auto* p =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  ASSERT_EQ(p->GetChildCount(), 6);
  auto* node = p->GetFirstChild();
  auto expect_run = [&](const char* text, bool bold, bool italic) {
    SCOPED_TRACE(text);
    const auto* run = static_cast<const LayoutText*>(node);
    EXPECT_EQ(run->text_, text);
    EXPECT_EQ(run->style_.GetBold(), bold);
    EXPECT_EQ(run->style_.GetItalic(), italic);
    EXPECT_EQ(
        run->style_.GetForegroundColor().GetPlainColor(),
        bold ? style.bold_.base_.color_ : style.normal_text_.base_.color_);
    EXPECT_EQ(run->style_.GetTextSize(),
              italic ? style.italic_.base_.font_size_
                     : style.normal_text_.base_.font_size_);
    node = node->GetNext();
  };
  expect_run("A", true, false);
  expect_run("B", true, true);
  expect_run("C", true, false);
  expect_run("D", false, true);
  expect_run("E", true, true);
  expect_run("F", false, false);
}

TEST(MarkdownLayoutTreeBuilderTest, InlineHtmlDecorationsUseCurrentColor) {
  auto style = MakeStyle();
  style.bold_.base_.color_ = 0xff123456;
  MarkdownParserDiscount parser;
  auto* root = parser.Parse(
      "**<s>A</s><del>B</del><strike>C</strike>"
      "<u>D</u><ins>E</ins>F**");
  auto tree = MarkdownLayoutTreeBuilder::Build(root, style);
  const auto* p =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  ASSERT_EQ(p->GetChildCount(), 6);
  auto* node = p->GetFirstChild();
  for (int i = 0; i < 5; ++i) {
    const auto& text = static_cast<const LayoutText*>(node)->style_;
    EXPECT_EQ(text.GetDecorationType(),
              i < 3 ? tttext::DecorationType::kLineThrough
                    : tttext::DecorationType::kUnderLine);
    EXPECT_EQ(text.GetDecorationStyle(), tttext::LineType::kSolid);
    EXPECT_EQ(text.GetDecorationColor().GetPlainColor(), 0xff123456u);
    node = node->GetNext();
  }
  EXPECT_EQ(static_cast<const LayoutText*>(node)->style_.GetDecorationType(),
            tttext::DecorationType::kNone);
}

TEST(MarkdownLayoutTreeBuilderTest, InlineHtmlCodeUsesInlineCodeBox) {
  auto style = MakeStyle();
  style.inline_code_.base_.color_ = 0xff123456;
  style.inline_code_.block_.padding_left_ = 2;
  style.inline_code_.block_.padding_right_ = 3;
  MarkdownParserDiscount parser;
  auto* root = parser.Parse("前<code>甲&amp;乙</code>[go](url)");
  auto tree = MarkdownLayoutTreeBuilder::Build(root, style);
  const auto* p =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  ASSERT_EQ(p->GetChildCount(), 5);
  const auto* code =
      static_cast<const LayoutText*>(p->GetFirstChild()->GetNext()->GetNext());
  EXPECT_EQ(code->text_, "甲&乙");
  EXPECT_EQ(code->style_.GetForegroundColor().GetPlainColor(), 0xff123456u);
  ASSERT_EQ(p->inline_attachments_.size(), 1u);
  EXPECT_EQ(p->inline_attachments_[0]->start_index_, 1);
  EXPECT_EQ(p->inline_attachments_[0]->end_index_, 4);
  ASSERT_EQ(p->links_.size(), 1u);
  EXPECT_EQ(p->links_[0].range_.start_, 4);
  EXPECT_EQ(p->links_[0].range_.end_, 6);
}

TEST(MarkdownLayoutTreeBuilderTest, InlineHtmlStylesOnlyApplyToParsedTags) {
  const auto style = MakeStyle();
  const std::string source = "<i>**bold**</i>`<b>code</b>`";
  MarkdownParserDiscount parser;
  auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse(source), style);
  const auto* p =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  ASSERT_EQ(p->GetChildCount(), 2);
  const auto* mixed = static_cast<const LayoutText*>(p->GetFirstChild());
  EXPECT_EQ(mixed->text_, "bold");
  EXPECT_TRUE(mixed->style_.GetBold());
  EXPECT_TRUE(mixed->style_.GetItalic());
  const auto* code = static_cast<const LayoutText*>(p->GetLastChild());
  EXPECT_EQ(code->text_, "<b>code</b>");
  EXPECT_FALSE(code->style_.GetBold());
  EXPECT_FALSE(code->style_.GetItalic());

  MarkdownParserDiscount plain(SourceType::kPlainText);
  tree = MarkdownLayoutTreeBuilder::Build(plain.Parse(source), style);
  p = static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  ASSERT_EQ(p->GetChildCount(), 1);
  EXPECT_EQ(static_cast<const LayoutText*>(p->GetFirstChild())->text_, source);
}

TEST(MarkdownLayoutTreeBuilderTest, ParagraphTagSizesAndPaintsBorderBox) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  style.normal_text_.block_.max_width_ = 160;
  auto& card = style.span_styles_["card"];
  MarkdownStyleInitializer::InitializeSpanStyle(&card);
  card.base_.background_color_ = 0xff112233;
  card.block_.margin_left_ = 11;
  card.block_.padding_left_ = 5;
  card.block_.padding_bottom_ = 3;
  card.block_.min_width_ = 50;
  card.block_.max_width_ = 90;
  card.border_.border_type_ = MarkdownBorderType::kSolid;
  card.border_.border_width_ = 2;
  card.border_.border_color_ = 0xff445566;
  card.border_.border_radius_ = 6;

  MarkdownParserDiscount parser;
  auto* root = parser.Parse("<p class='card'>abc</p>");
  auto tree = MarkdownLayoutTreeBuilder::Build(root, style, context.get());
  tree->Layout({200, 300, -1, context.get()});
  const auto* p =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  EXPECT_EQ(p->box_style_.min_width_, 50);
  EXPECT_EQ(p->paragraph_style_.GetDefaultStyle().GetBackgroundColor(), 0u);
  EXPECT_EQ(static_cast<const LayoutText*>(p->GetFirstChild())
                ->style_.GetBackgroundColor(),
            0u);
  EXPECT_EQ(p->GetLayoutBox().border_rect_, RectF(11, 0, 99, 37));
  EXPECT_EQ(p->GetLayoutBox().content_rect_, RectF(7, 2, 51, 30));
  auto render = tree->BuildRenderTree();
  const auto* child = render->GetRoot()->GetFirstChild();
  ASSERT_EQ(child->GetType(), RenderNodeType::kBlock);
  const auto* block = static_cast<const RenderBlock*>(child);
  EXPECT_EQ(block->GetRect(), p->GetLayoutBox().border_rect_);
  EXPECT_EQ(block->GetFirstChild()->GetRect(), p->GetLayoutBox().content_rect_);
  EXPECT_EQ(block->background_color_, 0xff112233u);
  EXPECT_EQ(block->border_color_, 0xff445566u);
  EXPECT_EQ(block->border_width_.top_, 2);

  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  render->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 4u);
  EXPECT_STREQ(ops[0]["op"].GetString(), "clip path");
  EXPECT_STREQ(ops[1]["op"].GetString(), "round rect");
  EXPECT_EQ(ops[1]["radius"].GetFloat(), 6);
  EXPECT_STREQ(ops[2]["op"].GetString(), "round rect");
  EXPECT_EQ(ops[2]["radius"].GetFloat(), 5);
  EXPECT_STREQ(ops[3]["text"].GetString(), "abc");
}

TEST(MarkdownLayoutTreeBuilderTest, ParagraphTagRetainsBackgroundsAndClipping) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = MakeStyle();
  for (auto* name : {"gradient", "image", "rounded"}) {
    MarkdownStyleInitializer::InitializeSpanStyle(&style.span_styles_[name]);
  }
  style.span_styles_["gradient"].background_.background_image_ =
      "linear-gradient(to right, red, blue)";
  style.span_styles_["image"].background_.background_image_ = "url(card.png)";
  style.span_styles_["rounded"].border_.border_radius_ = 6;
  MarkdownParserDiscount parser;
  auto* root = parser.Parse(
      "<p class='gradient'>a</p>\n\n"
      "<p class='image'>b</p>\n\n"
      "<p class='rounded'>c</p>");
  auto tree = MarkdownLayoutTreeBuilder::Build(root, style, context.get());
  tree->Layout({200, 300, -1, context.get()});
  auto render = tree->BuildRenderTree();
  tree.reset();
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  render->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 6u);
  ASSERT_STREQ(ops[0]["op"].GetString(), "gradient rect");
  EXPECT_EQ(ops[0]["rect"]["right"].GetFloat(), 200);
  EXPECT_STREQ(ops[1]["text"].GetString(), "a");
  ASSERT_STREQ(ops[2]["op"].GetString(), "image");
  EXPECT_STREQ(ops[2]["src"].GetString(), "card.png");
  EXPECT_EQ(ops[2]["rect"]["right"].GetFloat(), 200);
  EXPECT_STREQ(ops[3]["text"].GetString(), "b");
  EXPECT_STREQ(ops[4]["op"].GetString(), "clip path");
  EXPECT_STREQ(ops[5]["text"].GetString(), "c");
}

TEST(MarkdownLayoutTreeBuilderTest, StandaloneDoubleBracesUseParagraphBox) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  auto& braces = style.double_braces_;
  braces.base_.color_ = 0xff123456;
  braces.base_.background_color_ = 0x80445566;
  braces.base_.font_size_ = 20;
  braces.base_.line_height_ = 32;
  braces.base_.paragraph_space_ = 9;
  braces.block_.margin_top_ = 6;
  braces.block_.margin_bottom_ = 8;
  braces.block_.margin_left_ = 11;
  braces.block_.padding_left_ = 5;
  braces.block_.padding_right_ = 7;
  braces.block_.padding_top_ = 3;
  braces.block_.padding_bottom_ = 5;
  braces.block_.max_width_ = 96;
  braces.border_.border_type_ = MarkdownBorderType::kSolid;
  braces.border_.border_width_ = 2;
  braces.border_.border_color_ = 0xff112233;
  braces.border_.border_radius_ = 4;

  MarkdownParserDiscount parser;
  auto* root = parser.Parse("{{A **B**<br>[C](url)}}\n\nnext");
  auto tree = MarkdownLayoutTreeBuilder::Build(root, style, context.get());
  const auto* p =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  ASSERT_EQ(p->GetChildCount(), 4);
  EXPECT_TRUE(p->inline_attachments_.empty());
  EXPECT_EQ(p->GetSourceRange().start_, 0);
  EXPECT_EQ(p->GetSourceRange().end_, 23);
  const auto* first = static_cast<const LayoutText*>(p->GetFirstChild());
  EXPECT_EQ(first->text_, "A ");
  EXPECT_EQ(first->GetSourceRange().start_, 2);
  EXPECT_EQ(first->style_.GetForegroundColor(), 0xff123456u);
  EXPECT_EQ(first->style_.GetBackgroundColor(), 0u);
  EXPECT_EQ(first->style_.GetTextSize(), 20);
  EXPECT_TRUE(
      static_cast<const LayoutText*>(first->GetNext())->style_.GetBold());
  ASSERT_EQ(p->links_.size(), 1u);
  EXPECT_EQ(p->links_[0].range_.start_, 4);
  EXPECT_EQ(p->links_[0].range_.end_, 5);
  tree->Layout({200, 300, -1, context.get()});
  EXPECT_EQ(p->GetCharRange().end_, 5);
  EXPECT_EQ(p->GetLayoutBox().line_count_, 2);
  EXPECT_EQ(p->GetLayoutBox().border_rect_, RectF(11, 6, 112, 76));
  EXPECT_EQ(p->GetLayoutBox().content_rect_, RectF(7, 5, 60, 64));
  const auto* next = static_cast<const LayoutParagraph*>(p->GetNext());
  EXPECT_EQ(next->GetLayoutBox().border_rect_.GetTop(), 99);
  auto render = tree->BuildRenderTree();
  const auto* child = render->GetRoot()->GetFirstChild();
  ASSERT_EQ(child->GetType(), RenderNodeType::kBlock);
  const auto* block = static_cast<const RenderBlock*>(child);
  EXPECT_EQ(block->background_color_, braces.base_.background_color_);
  EXPECT_EQ(block->border_color_, braces.border_.border_color_);
  EXPECT_EQ(block->border_radius_, 4);

  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  render->Draw(&canvas, context.get());
  canvas.EndPaint();
  int boxes = 0;
  for (const auto& op : canvas.GetJson()[0].GetArray()) {
    if (std::string(op["op"].GetString()) == "round rect") {
      ++boxes;
    }
  }
  EXPECT_EQ(boxes, 2);  // One fill and one stroke across both lines.
}

TEST(MarkdownLayoutTreeBuilderTest, MixedDoubleBracesStayInline) {
  auto style = MakeStyle();
  style.double_braces_.block_.margin_top_ = 6;
  style.double_braces_.block_.padding_left_ = 3;
  MarkdownParserDiscount parser;
  auto expect_inline = [&](const char* source, size_t count) {
    SCOPED_TRACE(source);
    auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse(source), style);
    const auto* p =
        static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
    EXPECT_EQ(p->box_style_.margin_.top_, 0);
    EXPECT_EQ(p->box_style_.padding_.left_, 0);
    EXPECT_EQ(p->inline_attachments_.size(), count);
  };
  expect_inline("a{{b}}", 1);
  expect_inline("{{a}}b", 1);
  expect_inline("{{a}}{{b}}", 2);
  expect_inline("**{{a}}**", 1);
  expect_inline("# {{a}}", 1);
}

TEST(MarkdownLayoutTreeBuilderTest, DoubleBracesRespectTightAndReplacementIds) {
  auto style = MakeStyle();
  style.double_braces_.block_.padding_top_ = 5;
  style.double_braces_.base_.paragraph_space_ = 12;
  MarkdownDomNode paragraph(Type::kParagraph);
  paragraph.SetTight(true);
  MarkdownDomNode braces(Type::kDoubleBraces);
  MarkdownDomPlaceHolder replacement;
  paragraph.AppendChild(&braces);
  braces.AppendChild(&replacement);
  auto tree = MarkdownLayoutTreeBuilder::Build(&paragraph, style);
  const auto* p =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  EXPECT_EQ(p->box_style_.padding_.top_, 5);
  EXPECT_EQ(p->space_after_, 0);
  const auto* run = static_cast<const LayoutPlaceholder*>(p->GetFirstChild());
  const auto& payload = std::get<LayoutPlaceholder::Replacement>(run->payload_);
  EXPECT_EQ(payload.node_id_, 3);
  EXPECT_FALSE(payload.is_block_);
}

TEST(MarkdownLayoutTreeBuilderTest, ReadsPunctuationBreaksOnEachLayout) {
  auto style = MakeStyle();
  style.normal_text_.base_.font_size_ = 10;
  style.normal_text_.base_.line_height_ = 12;
  for (auto type : {SourceType::kMarkdown, SourceType::kPlainText}) {
    auto context = CreateTestMarkdownSharedContext();
    MarkdownParserDiscount parser(type);
    auto tree =
        MarkdownLayoutTreeBuilder::Build(parser.Parse("甲乙，丙"), style);
    const auto* paragraph =
        static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
    for (bool allow : {false, true, false}) {
      context->SetAllowBreakAroundPunctuation(allow);
      tree->Layout({20, 100, -1, context.get()});
      ASSERT_NE(paragraph->GetFirstLine(), nullptr);
      EXPECT_EQ(paragraph->GetFirstLine()->GetCharCount(), allow ? 2u : 1u);
    }
  }
}

TEST(MarkdownLayoutTreeBuilderTest, AlignsLastVisibleLineOfJustifiedParagraph) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  auto& base = style.normal_text_.base_;
  base.font_size_ = 10;
  base.line_height_ = 12;
  base.text_align_ = MarkdownTextAlign::kJustify;
  base.last_line_alignment_ = MarkdownTextAlign::kRight;
  MarkdownParserDiscount parser;
  auto tree =
      MarkdownLayoutTreeBuilder::Build(parser.Parse("甲**乙**丙丁"), style);
  tree->Layout({35, 100, -1, context.get()});
  auto render = tree->BuildRenderTree();
  const auto* region =
      static_cast<const RenderParagraph*>(render->GetNode(1))->GetRegion();
  ASSERT_EQ(region->GetLineCount(), 2u);
  EXPECT_FLOAT_EQ(region->GetLine(0)->GetLineLeft(), 0);
  EXPECT_FLOAT_EQ(region->GetLine(0)->GetLineRight(), 35);
  EXPECT_FLOAT_EQ(region->GetLine(1)->GetLineRight(), 35);

  tree->Layout({60, 100, -1, context.get()});
  const auto* paragraph =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  ASSERT_EQ(paragraph->GetLayoutBox().line_count_, 1);
  EXPECT_FLOAT_EQ(paragraph->GetFirstLine()->GetLineLeft(), 20);
  EXPECT_FLOAT_EQ(paragraph->GetFirstLine()->GetLineRight(), 60);
  EXPECT_FLOAT_EQ(region->GetLine(1)->GetLineRight(), 35);

  tree->Layout({35, 100, 1, context.get()});
  ASSERT_EQ(paragraph->GetLayoutBox().line_count_, 1);
  EXPECT_TRUE(paragraph->GetLayoutBox().overflow_);
  EXPECT_GT(paragraph->GetFirstLine()->GetLineLeft(), 0);
  EXPECT_FLOAT_EQ(paragraph->GetFirstLine()->GetLineRight(), 35);
}

TEST(MarkdownLayoutTreeBuilderTest,
     StandaloneParagraphInheritsLastLineAlignment) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  style.normal_text_.base_.last_line_alignment_ = MarkdownTextAlign::kEnd;
  auto& card = style.span_styles_["card"];
  MarkdownStyleInitializer::InitializeSpanStyle(&card);
  MarkdownParserDiscount parser;
  auto* root = parser.Parse("<p class='card'>Hi</p>");
  for (const auto& [align, offset] :
       {std::pair{MarkdownTextAlign::kUndefined, 1.f},
        std::pair{MarkdownTextAlign::kCenter, 0.5f}}) {
    card.base_.last_line_alignment_ = align;
    auto tree = MarkdownLayoutTreeBuilder::Build(root, style);
    tree->Layout({100, 100, -1, context.get()});
    const auto* paragraph =
        static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
    const auto* line = paragraph->GetFirstLine();
    EXPECT_FLOAT_EQ(line->GetLineLeft(), (100 - line->GetLineWidth()) * offset);
  }
}

TEST(MarkdownLayoutTreeBuilderTest, MatchesDocumentWidthForParagraphAlignment) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownViewMeasurer measurer(context);
  auto style = MakeStyle();
  for (auto type : {SourceType::kMarkdown, SourceType::kPlainText}) {
    MarkdownParserDiscount parser(type);
    measurer.SetSourceType(type);
    for (auto align : {MarkdownTextAlign::kLeft, MarkdownTextAlign::kStart,
                       MarkdownTextAlign::kRight, MarkdownTextAlign::kCenter,
                       MarkdownTextAlign::kEnd, MarkdownTextAlign::kJustify}) {
      style.normal_text_.base_.text_align_ = align;
      measurer.SetStyle(style);
      measurer.SetContent("abc");
      const auto size = measurer.Measure(
          {.width_ = 300, .width_mode_ = tttext::LayoutMode::kAtMost});
      auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse("abc"), style);
      const auto& box = tree->Layout({300, 100, -1, context.get()});
      const bool fits = align == MarkdownTextAlign::kLeft ||
                        align == MarkdownTextAlign::kStart;
      EXPECT_EQ(size.width_, fits ? 51 : 300);
      EXPECT_EQ(box.border_rect_.GetWidth(), size.width_);
      auto render = tree->BuildRenderTree();
      EXPECT_EQ(render->GetRoot()->GetRect(), box.border_rect_);
      EXPECT_EQ(render->GetNode(1)->GetRect().GetWidth(), size.width_);
    }
  }
}

TEST(MarkdownLayoutTreeBuilderTest, MeasuresOnlyVisibleParagraphsOnRelayout) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownParserDiscount parser;
  auto style = MakeStyle();
  auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse(""), style);
  EXPECT_EQ(tree->Layout({300, 100, -1, context.get()}).border_rect_,
            RectF::MakeEmpty());
  tree = MarkdownLayoutTreeBuilder::Build(parser.Parse("a\n\nabc"), style);
  EXPECT_EQ(tree->Layout({300, 100, -1, context.get()}).border_rect_.GetWidth(),
            51);
  // The first line now includes the document ellipsis.
  EXPECT_EQ(tree->Layout({300, 100, 1, context.get()}).border_rect_.GetWidth(),
            34);
  EXPECT_EQ(tree->Layout({35, 200, -1, context.get()}).border_rect_.GetWidth(),
            34);
}

TEST(MarkdownLayoutTreeBuilderTest, AppliesViewPaddingOnceAroundParagraphs) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  style.normal_text_.base_.paragraph_space_ = 0;
  style.normal_text_.block_.padding_left_ = 5;
  style.normal_text_.block_.padding_right_ = 4;
  style.normal_text_.block_.padding_top_ = 2;
  style.normal_text_.block_.padding_bottom_ = 3;
  for (auto type : {SourceType::kMarkdown, SourceType::kPlainText}) {
    const auto* text = type == SourceType::kMarkdown ? "abc\n\na" : "abc\na";
    MarkdownViewMeasurer measurer(context);
    measurer.SetSourceType(type);
    measurer.SetContent(text);
    measurer.SetPaddings({7, 11, 13, 17});
    measurer.SetStyle(style);
    const auto size = measurer.Measure(
        {300, tttext::LayoutMode::kAtMost, 98, tttext::LayoutMode::kAtMost});
    auto document = measurer.GetDocument();
    auto page = document->GetPage();
    ASSERT_EQ(page->GetRegionCount(), 2u);
    EXPECT_EQ(page->GetRegionRect(0), RectF(12, 13, 51, 30));
    EXPECT_EQ(page->GetRegionRect(1), RectF(12, 48, 17, 30));
    EXPECT_EQ(size.width_, 80);
    EXPECT_EQ(size.height_, 98);

    MarkdownParserDiscount parser(type);
    auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse(text),
                                                 document->GetStyle());
    const auto& box = tree->Layout({300, 98, -1, context.get()});
    EXPECT_EQ(box.border_rect_, RectF::MakeWH(size.width_, size.height_));
    EXPECT_EQ(box.content_rect_, RectF(7, 11, 60, 70));
    auto render = tree->BuildRenderTree();
    EXPECT_EQ(render->GetNode(1)->GetRect(), page->GetRegionRect(0));
    EXPECT_EQ(render->GetNode(2)->GetRect(), page->GetRegionRect(1));
  }
}

TEST(MarkdownLayoutTreeBuilderTest, ReadsRootStyleAndOverridesOnlyPadding) {
  auto context = CreateTestMarkdownSharedContext();
  ValueMap root;
  root.emplace("paddingLeft", Value::MakeInt(2));
  root.emplace("paddingTop", Value::MakeInt(3));
  root.emplace("paddingRight", Value::MakeInt(5));
  root.emplace("paddingBottom", Value::MakeInt(7));
  root.emplace("maxWidth", Value::MakeInt(100));
  ValueMap style;
  style.emplace("root", Value::MakeMap(std::move(root)));
  MarkdownViewMeasurer measurer(context);
  measurer.SetStyle(style);
  MarkdownParserDiscount parser;
  auto* source = parser.Parse("");
  for (bool clear : {false, true}) {
    if (clear) {
      measurer.SetPaddings({});
    }
    const auto size = measurer.Measure({});
    EXPECT_EQ(size.width_, clear ? 0 : 7);
    EXPECT_EQ(size.height_, clear ? 0 : 10);
    auto tree = MarkdownLayoutTreeBuilder::Build(
        source, measurer.GetDocument()->GetStyle());
    EXPECT_EQ(tree->GetRoot()->box_style_.max_width_, 100);
    const auto& box = tree->Layout({300, 300, -1, context.get()});
    EXPECT_EQ(box.border_rect_, RectF::MakeWH(size.width_, size.height_));
    EXPECT_EQ(box.content_rect_, RectF(clear ? 0 : 2, clear ? 0 : 3, 0, 0));
  }
}

TEST(MarkdownLayoutTreeBuilderTest, TrimsOnlyOuterParagraphEdgesAtBuildTime) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownViewMeasurer measurer(context);
  auto style = MakeStyle();
  style.root_.SetPaddings({1, 7, 2, 9});
  auto& block = style.normal_text_.block_;
  block.margin_top_ = 3;
  block.margin_bottom_ = 5;
  block.padding_top_ = 4;
  block.padding_bottom_ = 6;
  block.margin_left_ = 8;
  block.padding_right_ = 10;
  style.normal_text_.base_.paragraph_space_ = 12;
  measurer.SetStyle(style);
  const char* text = "a\n\nb\n\nc";
  measurer.SetContent(text);
  MarkdownParserDiscount parser;
  auto* source = parser.Parse(text);
  for (bool trim : {false, true, false}) {
    measurer.SetTrimParagraphSpaces(trim);
    const auto size = measurer.Measure({});
    auto tree = MarkdownLayoutTreeBuilder::Build(source, style, context.get());
    auto* root = tree->GetRoot();
    ASSERT_EQ(root->GetChildCount(), 3);
    const auto* first = static_cast<const LayoutBlock*>(root->GetFirstChild());
    const auto* middle = static_cast<const LayoutBlock*>(first->GetNext());
    const auto* last = static_cast<const LayoutBlock*>(root->GetLastChild());
    EXPECT_EQ(first->box_style_.margin_.top_, trim ? 0 : 3);
    EXPECT_EQ(first->box_style_.padding_.top_, trim ? 0 : 4);
    EXPECT_EQ(last->box_style_.margin_.bottom_, trim ? 0 : 5);
    EXPECT_EQ(last->box_style_.padding_.bottom_, trim ? 0 : 6);
    EXPECT_EQ(last->space_after_, trim ? 0 : 12);
    for (const auto* p : {first, middle}) {
      EXPECT_EQ(p->box_style_.margin_.bottom_, 5);
      EXPECT_EQ(p->box_style_.padding_.bottom_, 6);
      EXPECT_EQ(p->space_after_, 12);
    }
    for (const auto* p : {middle, last}) {
      EXPECT_EQ(p->box_style_.margin_.top_, 3);
      EXPECT_EQ(p->box_style_.padding_.top_, 4);
    }
    EXPECT_EQ(first->box_style_.margin_.left_, 8);
    EXPECT_EQ(last->box_style_.padding_.right_, 10);
    const auto& box = tree->Layout({300, 300, -1, context.get()});
    EXPECT_EQ(box.border_rect_.GetHeight(), size.height_);
    EXPECT_EQ(box.content_rect_.GetTop(), 7);
    EXPECT_EQ(box.border_rect_.GetHeight() - box.content_rect_.GetBottom(), 9);
    auto render = tree->BuildRenderTree();
    auto page = measurer.GetDocument()->GetPage();
    for (int i = 0; i < 3; ++i) {
      EXPECT_EQ(render->GetNode(i + 1)->GetRect(), page->GetRegionRect(i));
    }
  }
}

TEST(MarkdownLayoutTreeBuilderTest, TrimsPastEmptyBlocksWithoutTrimmingText) {
  auto context = CreateTestMarkdownSharedContext();
  context->SetTrimParagraphSpaces(true);
  auto style = MakeStyle();
  auto& block = style.quote_.block_;
  block.margin_top_ = 3;
  block.margin_bottom_ = 4;
  block.padding_top_ = 5;
  block.padding_bottom_ = 6;
  style.quote_border_line_.line_.width_ = 0;
  style.normal_text_.block_ = block;
  style.split_.block_ = block;
  style.split_.border_.border_type_ = MarkdownBorderType::kNone;
  MarkdownDomNode source(Type::kSource);
  MarkdownDomNode empty(Type::kParagraph);
  MarkdownDomNode quote(Type::kQuote);
  MarkdownDomCodeBlock code;
  MarkdownDomRawText text(Type::kRawText);
  text.SetText("  a  ");
  code.AppendChild(&text);
  quote.AppendChild(&code);
  MarkdownDomNode tail(Type::kQuote);
  MarkdownDomNode split(Type::kSplit);
  tail.AppendChild(&split);
  source.AppendChild(&empty);
  source.AppendChild(&quote);
  source.AppendChild(&tail);

  auto tree = MarkdownLayoutTreeBuilder::Build(&source, style, context.get());
  ASSERT_EQ(tree->GetNodeCount(), 7u);
  for (size_t i = 1; i < tree->GetNodeCount(); ++i) {
    const auto* node = tree->GetNode(i);
    if (node->IsInline()) {
      EXPECT_EQ(static_cast<const LayoutText*>(node)->text_, "  a  ");
      continue;
    }
    const auto* item = static_cast<const LayoutBlock*>(node);
    EXPECT_EQ(item->box_style_.margin_.top_, 0);
    EXPECT_EQ(item->box_style_.margin_.bottom_, 0);
    EXPECT_EQ(item->box_style_.padding_.top_, 0);
    EXPECT_EQ(item->box_style_.padding_.bottom_, 0);
    EXPECT_EQ(item->space_after_, 0);
  }
}

TEST(MarkdownLayoutTreeBuilderTest, StopsAtQuoteDecorationOrListMarker) {
  auto context = CreateTestMarkdownSharedContext();
  context->SetTrimParagraphSpaces(true);
  auto style = MakeStyle();
  style.quote_.block_.padding_top_ = 5;
  style.quote_.block_.padding_bottom_ = 7;
  style.unordered_list_.block_ = style.quote_.block_;
  style.list_item_.block_ = style.quote_.block_;
  style.h1_.block_ = style.quote_.block_;
  MarkdownDomNode quote(Type::kQuote);
  MarkdownDomList list(Type::kUnorderedList);
  MarkdownDomListItem item;
  MarkdownDomHeader heading;
  heading.SetHN(1);
  MarkdownDomRawText text(Type::kRawText);
  text.SetText("a");
  heading.AppendChild(&text);
  item.AppendChild(&heading);
  list.AppendChild(&item);
  quote.AppendChild(&list);
  enum class Decoration { kLine, kBackground, kBullet, kNone };
  for (auto decoration : {Decoration::kLine, Decoration::kBackground,
                          Decoration::kBullet, Decoration::kNone}) {
    style.quote_border_line_.line_.width_ =
        decoration == Decoration::kLine ? 2 : 0;
    style.quote_.base_.background_color_ =
        decoration == Decoration::kBackground ? 0xff123456 : 0;
    style.unordered_list_marker_.size_.width_ =
        decoration == Decoration::kNone ? 0 : 4;
    auto tree = MarkdownLayoutTreeBuilder::Build(&quote, style, context.get());
    const auto* q =
        static_cast<const LayoutQuote*>(tree->GetRoot()->GetFirstChild());
    const auto* group = static_cast<const LayoutBlock*>(q->GetFirstChild());
    const auto* entry = static_cast<const LayoutBlock*>(group->GetFirstChild());
    const auto* title =
        static_cast<const LayoutParagraph*>(entry->GetFirstChild());
    EXPECT_EQ(q->box_style_.padding_.top_, 0);
    EXPECT_EQ(q->box_style_.padding_.bottom_, 0);
    const bool draws_quote = decoration == Decoration::kLine ||
                             decoration == Decoration::kBackground;
    for (const auto* node : {group, entry}) {
      EXPECT_EQ(node->box_style_.padding_.top_, draws_quote ? 5 : 0);
      EXPECT_EQ(node->box_style_.padding_.bottom_, draws_quote ? 7 : 0);
    }
    EXPECT_EQ(entry->space_after_,
              draws_quote ? style.quote_.base_.paragraph_space_ : 0);
    EXPECT_EQ(title->box_style_.padding_.top_,
              decoration == Decoration::kNone ? 0 : 5);
    EXPECT_EQ(title->box_style_.padding_.bottom_,
              decoration == Decoration::kNone ? 0 : 7);
  }
}

TEST(MarkdownLayoutTreeBuilderTest,
     TrimsSeparatorAndTableWithoutEnteringCells) {
  auto context = CreateTestMarkdownSharedContext();
  context->SetTrimParagraphSpaces(true);
  auto style = MakeStyle();
  style.split_.block_.padding_top_ = 3;
  style.split_.block_.padding_bottom_ = 4;
  style.table_.block_.padding_top_ = 5;
  style.table_.block_.padding_bottom_ = 6;
  style.table_.table_.table_border_ = MarkdownTableBorder::kNone;
  style.table_cell_.block_.padding_bottom_ = 8;
  MarkdownParserDiscount parser;
  auto* source = parser.Parse("---\n\n| A |\n| --- |\n| B |");
  auto tree = MarkdownLayoutTreeBuilder::Build(source, style, context.get());
  auto* root = tree->GetRoot();
  ASSERT_EQ(root->GetChildCount(), 2);
  const auto* split = static_cast<const LayoutBlock*>(root->GetFirstChild());
  const auto* table = static_cast<const LayoutBlock*>(root->GetLastChild());
  ASSERT_EQ(split->GetType(), LayoutNodeType::kSplit);
  ASSERT_EQ(table->GetType(), LayoutNodeType::kTable);
  EXPECT_EQ(split->box_style_.padding_.top_, 0);
  EXPECT_EQ(split->box_style_.padding_.bottom_, 4);
  EXPECT_EQ(split->space_after_, style.normal_text_.base_.paragraph_space_);
  EXPECT_EQ(table->box_style_.padding_.top_, 5);
  EXPECT_EQ(table->box_style_.padding_.bottom_, 0);
  const auto* cell = static_cast<const LayoutTableCell*>(
      table->GetLastChild()->GetLastChild());
  EXPECT_EQ(cell->box_style_.padding_.bottom_, 8);
}

TEST(MarkdownLayoutTreeBuilderTest, NestedHeadingsAndCodeUseContainerMetrics) {
  auto style = MakeStyle();
  style.quote_.base_.font_size_ = 19;
  style.quote_.base_.line_height_ = 41;
  style.quote_.base_.text_align_ = MarkdownTextAlign::kRight;
  style.quote_.base_.paragraph_space_ = 13;
  style.ordered_list_.base_.font_size_ = 16;
  style.ordered_list_.base_.line_height_ = 32;
  style.ordered_list_.base_.text_align_ = MarkdownTextAlign::kCenter;
  style.ordered_list_.base_.paragraph_space_ = 9;
  style.h2_.base_.font_size_ = 22;
  style.h2_.base_.color_ = 0xff112233;
  style.h2_.base_.background_color_ = 0x80112233;
  style.h2_.block_.padding_top_ = 5;
  style.code_block_.base_.font_size_ = 15;
  style.code_block_.base_.color_ = 0xff445566;
  style.code_block_.base_.background_color_ = 0x80445566;
  style.code_block_.block_.padding_top_ = 7;

  MarkdownDomNode quote(Type::kQuote);
  MarkdownDomList list(Type::kOrderedList);
  MarkdownDomListItem item;
  MarkdownDomHeader heading;
  heading.SetHN(2);
  MarkdownDomRawText title(Type::kRawText);
  title.SetText("title");
  heading.AppendChild(&title);
  MarkdownDomCodeBlock code;
  MarkdownDomRawText body(Type::kRawText);
  body.SetText("body");
  code.AppendChild(&body);
  item.AppendChild(&heading);
  item.AppendChild(&code);
  list.AppendChild(&item);
  quote.AppendChild(&list);

  for (bool quoted : {false, true}) {
    auto tree =
        MarkdownLayoutTreeBuilder::Build(quoted ? &quote : &list, style);
    const auto* group = tree->GetRoot()->GetFirstChild();
    if (quoted) {
      group = group->GetFirstChild();
    }
    const auto* entry = group->GetFirstChild();
    ASSERT_EQ(entry->GetChildCount(), 2);
    for (auto* node = entry->GetFirstChild(); node; node = node->GetNext()) {
      const auto* p = static_cast<const LayoutParagraph*>(node);
      const auto& metrics = p->paragraph_style_;
      EXPECT_EQ(metrics.GetDefaultStyle().GetTextSize(), quoted ? 19 : 16);
      EXPECT_EQ(metrics.GetLineHeightInPx(), quoted ? 41 : 32);
      EXPECT_EQ(metrics.GetHorizontalAlign(),
                quoted ? tttext::ParagraphHorizontalAlignment::kRight
                       : tttext::ParagraphHorizontalAlignment::kCenter);
      EXPECT_EQ(p->space_after_, quoted ? 13 : 9);
      const bool is_code =
          node->GetSyntaxType() == MarkdownSyntaxType::kCodeBlock;
      EXPECT_EQ(p->box_style_.padding_.top_, is_code ? 7 : 5);
      EXPECT_EQ(p->background_color_, is_code ? 0x80445566u : 0x80112233u);
      const auto* run = static_cast<const LayoutText*>(p->GetFirstChild());
      EXPECT_EQ(run->style_.GetBackgroundColor(), 0u);
      EXPECT_EQ(run->style_.GetTextSize(), is_code ? 15 : 22);
      EXPECT_EQ(run->style_.GetForegroundColor(),
                is_code ? 0xff445566u : 0xff112233u);
    }
  }
}

TEST(MarkdownLayoutTreeBuilderTest, BlockFillsPreserveInlineColorInheritance) {
  auto style = MakeStyle();
  style.normal_text_.base_.background_color_ = 0x80112233;
  MarkdownStyleInitializer::InitialOtherStyleByNormalTextStyle(&style);
  style.bold_.base_.background_color_ = 0x80abcdef;
  style.h1_.base_.background_color_ = 0x80445566;
  style.code_block_.base_.background_color_ = 0x80778899;
  MarkdownParserDiscount parser;
  auto* root =
      parser.Parse("a [link](url) **bold**\n\n# Header\n\n```\nx\ny\n```");
  auto tree = MarkdownLayoutTreeBuilder::Build(root, style);
  ASSERT_EQ(tree->GetRoot()->GetChildCount(), 3);
  auto context = CreateTestMarkdownSharedContext();
  tree->Layout({300, 500, -1, context.get()});
  auto render = tree->BuildRenderTree();
  const auto* rendered = render->GetRoot()->GetFirstChild();
  const auto* node = tree->GetRoot()->GetFirstChild();
  ASSERT_EQ(static_cast<const LayoutParagraph*>(node)->links_.size(), 1u);
  ASSERT_EQ(static_cast<const LayoutText*>(node->GetLastChild())->text_,
            "bold");
  for (auto color : {0x80112233u, 0x80445566u, 0x80778899u}) {
    const auto* p = static_cast<const LayoutParagraph*>(node);
    EXPECT_EQ(p->background_color_, color);
    EXPECT_EQ(p->paragraph_style_.GetDefaultStyle().GetBackgroundColor(), 0u);
    ASSERT_NE(rendered, nullptr);
    ASSERT_EQ(rendered->GetType(), RenderNodeType::kBlock);
    EXPECT_EQ(static_cast<const RenderBlock*>(rendered)->background_color_,
              color);
    EXPECT_EQ(rendered->GetRect(), p->GetLayoutBox().border_rect_);
    for (auto* child = p->GetFirstChild(); child; child = child->GetNext()) {
      const auto* run = static_cast<const LayoutText*>(child);
      uint32_t expected = 0;
      if (run->text_ == "link") {
        expected = style.normal_text_.base_.background_color_;
      } else if (run->text_ == "bold") {
        expected = style.bold_.base_.background_color_;
      }
      EXPECT_EQ(run->style_.GetBackgroundColor(), expected);
    }
    rendered = rendered->GetNext();
    node = node->GetNext();
  }
}

TEST(MarkdownLayoutTreeBuilderTest, ScrollingCodeUsesNaturalWidthOrMaxWidth) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  style.code_block_.scroll_.scroll_x_ = true;
  const char* text =
      "```\nabcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ\n```";
  MarkdownParserDiscount parser;
  auto* source = parser.Parse(text);
  for (float max_width : {0.f, 140.f}) {
    style.code_block_.block_.max_width_ = max_width;
    MarkdownViewMeasurer measurer(context);
    measurer.SetContent(text);
    measurer.SetStyle(style);
    const auto size = measurer.Measure(
        {100, tttext::LayoutMode::kAtMost, 1000, tttext::LayoutMode::kAtMost});
    auto page = measurer.GetDocument()->GetPage();
    ASSERT_EQ(page->GetRegionCount(), 1u);
    ASSERT_TRUE(page->GetRegion(0)->scroll_x_);

    auto tree = MarkdownLayoutTreeBuilder::Build(source, style, context.get());
    const auto& root = tree->Layout({100, 1000, -1, context.get()});
    const auto* code =
        static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
    const auto& box = code->GetLayoutBox();
    EXPECT_FALSE(root.overflow_);
    EXPECT_EQ(root.border_rect_, RectF::MakeWH(size.width_, size.height_));
    EXPECT_EQ(box.line_count_, page->GetLineCount());
    EXPECT_EQ(box.line_count_, max_width > 0 ? 6 : 1);
    EXPECT_EQ(box.char_range_.end_, 52);
    EXPECT_EQ(box.border_rect_.GetWidth(), 100);
    EXPECT_EQ(box.content_rect_.GetWidth(),
              max_width > 0 ? max_width : 52 * 14);
    EXPECT_EQ(box.scroll_width_, page->GetRegionRect(0).GetWidth());
    EXPECT_EQ(box.scroll_width_,
              box.content_rect_.GetWidth() + code->HorizontalInsets());

    auto render = tree->BuildRenderTree();
    const auto* block =
        static_cast<const RenderBlock*>(render->GetRoot()->GetFirstChild());
    EXPECT_TRUE(block->scroll_x_);
    EXPECT_EQ(block->viewport_rect_.GetWidth(), 100);
    EXPECT_EQ(block->content_width_, box.scroll_width_);
    EXPECT_EQ(block->GetFirstChild()->GetRect(), box.content_rect_);
  }
}

TEST(MarkdownLayoutTreeBuilderTest, ScrollingCodeKeepsHardBreaksAndAlignment) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  style.code_block_.scroll_.scroll_x_ = true;
  style.code_block_.base_.text_align_ = MarkdownTextAlign::kRight;
  MarkdownParserDiscount parser;
  auto* source = parser.Parse("```\nabc\nabcdefgh\n```\n\nend");
  auto tree = MarkdownLayoutTreeBuilder::Build(source, style, context.get());
  auto* code = static_cast<LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  const auto& root = tree->Layout({82, 500, 3, context.get()});
  EXPECT_FALSE(root.overflow_);
  EXPECT_EQ(root.line_count_, 3);
  EXPECT_EQ(code->GetLayoutBox().line_count_, 2);
  EXPECT_EQ(code->GetLayoutBox().scroll_width_, 138);
  ASSERT_NE(code->GetFirstLine(), nullptr);
  EXPECT_EQ(code->GetFirstLine()->GetLineLeft(), 70);
  EXPECT_TRUE(
      static_cast<const LayoutBlock*>(code->GetNext())->GetLayoutBox().placed_);

  tree->Layout({200, 500, -1, context.get()});
  EXPECT_EQ(code->GetLayoutBox().scroll_width_, 200);
  EXPECT_EQ(code->GetFirstLine()->GetLineLeft(), 132);
  code->scroll_x_ = false;
  tree->Layout({82, 500, -1, context.get()});
  EXPECT_EQ(code->GetLayoutBox().line_count_, 3);
  EXPECT_EQ(code->GetLayoutBox().scroll_width_, 82);
}

TEST(MarkdownLayoutTreeBuilderTest, ScrollingParagraphSizesViewsToViewport) {
  class Loader final : public MockMarkdownResourceLoader {
   public:
    std::vector<float> widths_;
    std::shared_ptr<MarkdownDrawable> LoadInlineView(const char* id,
                                                     float width,
                                                     float height) override {
      widths_.push_back(width);
      return LoadImage(id, 18, 10, width, height, 0);
    }
  } loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree tree;
  auto* p = tree.AppendChild<LayoutParagraph>(tree.GetRoot());
  p->scroll_x_ = true;
  p->box_style_.padding_ = {0, 5, 0, 3};
  MarkdownLayoutTreeBuilder::AppendText(tree, p, "abcdefgh");
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, p, LayoutPlaceholder::InlineView{"badge"});

  for (float max_width : {0.f, 200.f}) {
    loader.widths_.clear();
    p->box_style_.max_width_ = max_width;
    tree.Layout({80, 200, -1, context.get()});
    EXPECT_EQ(loader.widths_, (std::vector<float>{72}));
    EXPECT_EQ(p->GetLayoutBox().line_count_, 1);
    EXPECT_GT(p->GetLayoutBox().scroll_width_, 80);
  }

  // Resolving start to the right edge must reuse the measured inline view.
  loader.widths_.clear();
  p->paragraph_style_.SetHorizontalAlign(
      tttext::ParagraphHorizontalAlignment::kStart);
  p->paragraph_style_.SetWriteDirection(tttext::WriteDirection::kRTL);
  tree.Layout({80, 200, -1, context.get()});
  EXPECT_EQ(loader.widths_, (std::vector<float>{72}));
  EXPECT_EQ(p->GetLayoutBox().scroll_width_, 208);
}

TEST(MarkdownLayoutTreeBuilderTest, ImageCaptionInheritsInlineStyle) {
  auto style = MakeStyle();
  style.normal_text_.base_.color_ = 0xff123456;
  style.image_caption_.base_.color_ = 0xff654321;
  style.image_caption_.base_.font_size_ = 12;
  MarkdownParserDiscount parser;
  auto* source = parser.Parse("***![alt](img 'caption')***");
  auto tree = MarkdownLayoutTreeBuilder::Build(source, style);
  const auto* paragraph = tree->GetRoot()->GetFirstChild();
  const auto* image =
      static_cast<const LayoutPlaceholder*>(paragraph->GetFirstChild());
  const auto& caption =
      std::get<LayoutPlaceholder::Image>(image->payload_).caption_;
  ASSERT_TRUE(caption);
  const auto& text = caption->style_.GetDefaultStyle();
  EXPECT_TRUE(text.GetBold());
  EXPECT_TRUE(text.GetItalic());
  EXPECT_EQ(text.GetForegroundColor(), 0xff654321u);
  EXPECT_EQ(text.GetTextSize(), 12);
  EXPECT_EQ(image->style_.GetForegroundColor(), 0xff123456u);
}

TEST(MarkdownLayoutTreeBuilderTest, CentersSingleImageParagraphAtBuildTime) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = MakeStyle();
  style.normal_text_.base_.text_align_ = MarkdownTextAlign::kJustify;
  style.normal_text_.base_.last_line_alignment_ = MarkdownTextAlign::kRight;
  style.image_.size_.width_ = 20;
  style.image_.size_.height_ = 10;
  MarkdownParserDiscount parser;
  auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse("![alt](img)"),
                                               style, context.get());
  const auto* paragraph =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  EXPECT_EQ(paragraph->paragraph_style_.GetHorizontalAlign(),
            tttext::ParagraphHorizontalAlignment::kCenter);
  EXPECT_EQ(paragraph->paragraph_style_.GetVerticalAlign(),
            tttext::ParagraphVerticalAlignment::kCenter);
  for (float width : {100.f, 200.f}) {
    tree->Layout({width, 100, -1, context.get()});
    const auto* line = paragraph->GetFirstLine();
    ASSERT_NE(line, nullptr);
    EXPECT_FLOAT_EQ(line->GetLineLeft(), (width - 20) / 2);
  }
}

TEST(MarkdownLayoutTreeBuilderTest, KeepsAlignmentUnlessOnlyChildIsAnImage) {
  auto style = MakeStyle();
  style.normal_text_.base_.text_align_ = MarkdownTextAlign::kRight;
  style.h1_.base_.text_align_ = MarkdownTextAlign::kRight;
  for (const auto* input :
       {"text ![a](img)", "![a](img)![b](img)", "[![a](img)](url)",
        "# ![a](img)", "![a](inlineview://badge)", "![a](blockview://card)"}) {
    SCOPED_TRACE(input);
    MarkdownParserDiscount parser;
    auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse(input), style);
    const auto* paragraph =
        static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
    EXPECT_EQ(paragraph->paragraph_style_.GetHorizontalAlign(),
              tttext::ParagraphHorizontalAlignment::kRight);
  }
}

TEST(MarkdownLayoutTreeBuilderTest, ImageAltTextRespectsStyleOnLoadFailure) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownParserDiscount parser;
  auto* source = parser.Parse("a![alt](invalid)b");
  auto style = MakeStyle();
  for (bool enabled : {false, true}) {
    style.image_.image_.enable_alt_text_ = enabled;
    auto tree = MarkdownLayoutTreeBuilder::Build(source, style, context.get());
    tree->Layout({300, 100, -1, context.get()});
    const auto* paragraph =
        static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
    const auto* image = static_cast<const LayoutPlaceholder*>(
        paragraph->GetFirstChild()->GetNext());
    EXPECT_EQ(image->alt_text_, "alt");
    EXPECT_EQ(paragraph->GetCharRange().end_, 3);

    auto render = tree->BuildRenderTree();
    const auto* text_node =
        static_cast<const RenderParagraph*>(render->GetNode(1));
    EXPECT_EQ(text_node->GetText({0, 3}), "aaltb");
    MockMarkdownCanvas canvas(&loader);
    canvas.StartPaint();
    render->Draw(&canvas, context.get());
    canvas.EndPaint();
    std::string text;
    for (const auto& op : canvas.GetJson()[0].GetArray()) {
      if (op.HasMember("text")) {
        text += op["text"].GetString();
      }
    }
    EXPECT_EQ(text, enabled ? "aaltb" : "ab");
  }
}

class AlignedObject final : public MockImage {
 public:
  AlignedObject(const char* id, float width)
      : MockImage(id, 12, 20, width, 100, 0), load_width_(width) {}

  void Align(float x, float y) override { origins_.push_back({x, y}); }
  void SetBounds(RectF bounds) override {
    ++bounds_count_;
    bounds_ = bounds;
  }
  MeasureResult OnMeasure(MeasureSpec spec) override {
    ++measure_count_;
    spec_ = spec;
    if (spec.width_mode_ == tttext::LayoutMode::kDefinite) {
      width_ = spec.width_;
    }
    return {.width_ = width_, .height_ = height_, .baseline_ = 13};
  }

  float load_width_;
  int measure_count_{0};
  int bounds_count_{0};
  MeasureSpec spec_;
  std::vector<PointF> origins_;
  RectF bounds_;
};

class AligningLoader final : public MockMarkdownResourceLoader {
 public:
  std::shared_ptr<MarkdownDrawable> LoadInlineView(const char* id, float width,
                                                   float height) override {
    objects_.push_back(std::make_shared<AlignedObject>(id, width));
    return objects_.back();
  }
  std::shared_ptr<MarkdownDrawable> LoadImage(const char* src, float, float,
                                              float width, float height,
                                              float) override {
    return LoadInlineView(src, width, height);
  }
  std::shared_ptr<MarkdownDrawable> LoadFormula(const char* text, float,
                                                uint32_t, float width,
                                                bool) override {
    return LoadInlineView(text, width, -1);
  }
  MarkdownReplacementView LoadReplacementView(void*, int32_t, float width,
                                              float height) override {
    return {LoadInlineView("replacement", width, height), "替换"};
  }
  std::vector<std::shared_ptr<AlignedObject>> objects_;
};

TEST(MarkdownLayoutTreeBuilderTest, AlignsBlockViewAcrossNestedListColumns) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  root->box_style_.margin_ = {4, 7, 0, 3};
  root->box_style_.padding_ = {5, 24, 0, 16};
  auto* quote = tree.AppendChild<LayoutQuote>(root);
  quote->box_style_.padding_ = {6, 8, 0, 12};
  LayoutBlock* parent = quote;
  for (float gap : {0.f, 4.f}) {
    auto* item = tree.AppendChild<LayoutListItem>(parent);
    tttext::Style number;
    number.SetTextSize(10);
    item->marker_.emplace(LayoutListMarker::Ordered{"1.", number});
    item->marker_->margin_.right_ = gap;
    parent = item;
  }
  auto* first = tree.AppendChild<LayoutParagraph>(parent);
  MarkdownLayoutTreeBuilder::AppendText(tree, first, "A");
  auto* p = tree.AppendChild<LayoutParagraph>(parent);
  p->box_style_.padding_.top_ = 7;
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, p, LayoutPlaceholder::InlineView{"card", true}, "card text");

  tree.Layout({370, 300, -1, context.get()});
  ASSERT_EQ(loader.objects_.size(), 1u);
  const auto view = loader.objects_.front();
  EXPECT_EQ(view->load_width_, 370);
  EXPECT_EQ(view->spec_.width_, 370);
  EXPECT_EQ(view->spec_.width_mode_, tttext::LayoutMode::kDefinite);
  EXPECT_TRUE(view->origins_.empty());
  ASSERT_NE(p->GetFirstLine(), nullptr);
  EXPECT_EQ(p->GetFirstLine()->GetLineWidth(), 256);
  tree.Align({100, 50});
  auto render = tree.BuildRenderTree();
  const auto* para = static_cast<const RenderParagraph*>(
      render->GetNode(render->GetNodeCount() - 1));
  const float y =
      para->GetPageOrigin().y_ + p->GetFirstLine()->GetLineBaseLine() - 13;
  EXPECT_EQ(root->GetOrigin(), (PointF{103, 54}));
  EXPECT_EQ(root->GetContentOrigin(), (PointF{119, 59}));
  EXPECT_EQ(quote->GetOrigin(), root->GetContentOrigin());
  EXPECT_EQ(quote->GetContentOrigin(), (PointF{131, 65}));
  EXPECT_EQ(parent->GetOrigin().x_, 151);
  EXPECT_EQ(p->GetOrigin().x_, 175);
  EXPECT_EQ(p->GetContentOrigin(), (para->GetPageOrigin() + PointF{100, 50}));
  EXPECT_EQ(para->GetOrigin(), p->GetContentOrigin());
  ASSERT_EQ(view->origins_.size(), 1u);
  EXPECT_EQ(view->origins_[0], (PointF{100, 50 + y}));
  ASSERT_EQ(para->GetBlockViews().size(), 1u);
  EXPECT_EQ(para->GetText({0, 1}), "card text");
  EXPECT_TRUE(para->GetLineRects(0, 1).empty());
  EXPECT_TRUE(render->GetTextCharBoundingRect({1, 2}).empty());
  EXPECT_TRUE(render->GetTextLineBoundingRect({1, 2}).empty());
  EXPECT_EQ(render->GetTextBoundingRect({0, 2}),
            render->GetTextBoundingRect({0, 1}));
  const auto& placement = para->GetBlockViews().front();
  EXPECT_EQ(placement.char_index_, 1);
  EXPECT_EQ(placement.rect_, RectF(100, 50 + y, 370, 20));
  tree.Align({20, 10});
  EXPECT_EQ(p->GetContentOrigin(), (para->GetPageOrigin() + PointF{20, 10}));
  EXPECT_EQ(para->GetOrigin(), (para->GetPageOrigin() + PointF{100, 50}));
  ASSERT_EQ(view->origins_.size(), 2u);
  EXPECT_EQ(view->origins_.back(), (PointF{20, 10 + y}));
  EXPECT_EQ(p->GetBlockViews().front().rect_, RectF(20, 10 + y, 370, 20));
  EXPECT_EQ(placement.rect_, RectF(100, 50 + y, 370, 20));

  tree.Layout({330, 300, -1, context.get()});
  tree.Align();
  EXPECT_EQ(loader.objects_.back()->load_width_, 330);
  EXPECT_EQ(p->GetBlockViews().front().rect_.GetWidth(), 330);
  tree.Layout({330, 300, 1, context.get()});
  tree.Align();
  EXPECT_EQ(p->GetOrigin(), PointF{});
  EXPECT_TRUE(p->GetBlockViews().empty());
  for (int prefix : {1, 2}) {
    MockMarkdownCanvas canvas(&loader);
    canvas.StartPaint();
    render->Draw(&canvas, context.get(), prefix);
    canvas.EndPaint();
    int images = 0;
    for (const auto& op : canvas.GetJson()[0].GetArray()) {
      if (op.HasMember("src")) {
        ++images;
        EXPECT_EQ(op["rect"]["left"].GetFloat(), 0);
        EXPECT_EQ(op["rect"]["right"].GetFloat(), 370);
        EXPECT_EQ(op["rect"]["top"].GetFloat(), y);
      }
    }
    EXPECT_EQ(images, prefix - 1);
  }
}

TEST(MarkdownLayoutTreeBuilderTest, ListMarkerSharesFirstLineWithInlineView) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree tree;
  tree.GetRoot()->box_style_.margin_ = {0, 7, 0, 3};
  tree.GetRoot()->box_style_.padding_ = {0, 4, 0, 6};
  auto* item = tree.AppendChild<LayoutListItem>(tree.GetRoot());
  tttext::Style number;
  number.SetTextSize(10);
  item->marker_.emplace(LayoutListMarker::Ordered{"1.", number});
  auto* p = tree.AppendChild<LayoutParagraph>(item);
  for (const char* id : {"first", "second"}) {
    MarkdownLayoutTreeBuilder::AppendPlaceholder(
        tree, p, LayoutPlaceholder::InlineView{id, true});
  }
  for (auto direction :
       {tttext::WriteDirection::kLTR, tttext::WriteDirection::kRTL}) {
    loader.objects_.clear();
    item->write_direction_ = direction;
    const auto& box = tree.Layout({140, 200, -1, context.get()});
    EXPECT_EQ(box.line_count_, 2);
    ASSERT_EQ(loader.objects_.size(), 2u);
    const auto& first = loader.objects_[0];
    EXPECT_EQ(first->load_width_, 100);
    EXPECT_EQ(first->spec_.width_mode_, tttext::LayoutMode::kAtMost);
    EXPECT_EQ(first->GetAdvance(), 12);
    tree.Align({5, 6});
    ASSERT_EQ(first->origins_.size(), 1u);
    EXPECT_EQ(first->origins_[0].x_,
              direction == tttext::WriteDirection::kLTR ? 34 : 14);
    ASSERT_EQ(p->GetBlockViews().size(), 1u);
    const auto& second = p->GetBlockViews().front();
    EXPECT_EQ(second.char_index_, 1);
    EXPECT_EQ(second.rect_.GetLeft(), 5);
    EXPECT_EQ(second.rect_.GetWidth(), 140);
    const auto render = tree.BuildRenderTree();
    EXPECT_FALSE(render->GetTextBoundingRect({0, 1}).IsEmpty());
    EXPECT_EQ(render->GetTextLineBoundingRect({0, 2}),
              render->GetTextLineBoundingRect({0, 1}));
  }

  loader.objects_.clear();
  tree.Layout({140, 200, 1, context.get()});
  tree.Align();
  ASSERT_EQ(loader.objects_.size(), 2u);
  EXPECT_TRUE(loader.objects_[1]->origins_.empty());
  EXPECT_TRUE(p->GetBlockViews().empty());
}

TEST(MarkdownLayoutTreeBuilderTest, TableBlockViewUsesInlineCellConstraints) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree tree;
  auto* table = tree.AppendChild<LayoutTable>(tree.GetRoot());
  auto* row = tree.AppendChild<LayoutTableRow>(table);
  auto* cell = tree.AppendChild<LayoutTableCell>(row);
  cell->box_style_.max_width_ = 40;
  cell->box_style_.padding_.left_ = 3;
  auto* p = tree.AppendChild<LayoutParagraph>(cell);
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, p, LayoutPlaceholder::InlineView{"cell", true});
  tree.Layout({300, 200, -1, context.get()});
  tree.Align({10, 20});
  ASSERT_EQ(loader.objects_.size(), 2u);
  EXPECT_EQ(loader.objects_[0]->load_width_, 40);
  EXPECT_TRUE(loader.objects_[0]->origins_.empty());
  const auto& view = loader.objects_[1];
  EXPECT_EQ(view->load_width_, 12);
  EXPECT_EQ(view->spec_.width_mode_, tttext::LayoutMode::kAtMost);
  ASSERT_EQ(view->origins_.size(), 1u);
  EXPECT_EQ(view->origins_[0].x_, 13);
  EXPECT_EQ(table->GetOrigin(), (PointF{10, 20}));
  EXPECT_EQ(row->GetOrigin(), (PointF{10, 20}));
  EXPECT_EQ(cell->GetOrigin(), (PointF{10, 20}));
  EXPECT_EQ(cell->GetContentOrigin(), (PointF{13, 20}));
  EXPECT_EQ(p->GetOrigin(), cell->GetContentOrigin());
  EXPECT_TRUE(p->GetBlockViews().empty());
  EXPECT_FALSE(tree.BuildRenderTree()->GetTextCharBoundingRect({0, 1}).empty());
}

TEST(MarkdownLayoutTreeBuilderTest,
     BlockViewUsesExternalWidthBeyondRootMaxWidth) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = MakeStyle();
  style.root_.block_.padding_left_ = 5;
  style.root_.block_.max_width_ = 200;
  style.normal_text_.block_.padding_left_ = 10;
  style.normal_text_.block_.max_width_ = 65;
  MarkdownParserDiscount parser;
  auto tree = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("![](blockview://card)"), style, context.get());
  for (const auto& [width, root_width] :
       {std::pair{120.f, 120.f}, std::pair{240.f, 205.f},
        std::pair{300.f, 205.f}}) {
    const auto& box = tree->Layout({width, 100, -1, context.get()});
    EXPECT_EQ(box.border_rect_.GetWidth(), root_width);
    const auto& view = loader.objects_.back();
    EXPECT_EQ(view->load_width_, width);
    EXPECT_EQ(view->spec_.width_, width);
    tree->Align({12, 13});
    auto render = tree->BuildRenderTree();
    MockMarkdownCanvas canvas(&loader);
    canvas.StartPaint();
    render->Draw(&canvas, context.get());
    canvas.EndPaint();
    const auto& ops = canvas.GetJson()[0];
    ASSERT_EQ(ops.Size(), 1u);
    EXPECT_EQ(ops[0]["rect"]["left"].GetFloat(), 0);
    EXPECT_EQ(ops[0]["rect"]["right"].GetFloat(), width);
    ASSERT_EQ(view->origins_.size(), 1u);
    EXPECT_EQ(view->origins_.front().x_, 12);
  }
}

TEST(MarkdownLayoutTreeBuilderTest, AlignsVisibleObjectsAtTheirDrawnPositions) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownParserDiscount parser;
  auto style = MakeStyle();
  style.normal_text_.base_.text_align_ = MarkdownTextAlign::kRight;
  style.image_caption_.image_caption_.caption_position_ =
      MarkdownCaptionPosition::kTop;
  auto* source = parser.Parse(
      "A![](inlineview://badge)![x](pic 'caption')\n\n![](blockview://card)");
  auto tree = MarkdownLayoutTreeBuilder::Build(source, style, context.get());
  tree->Layout({300, 200, 1, context.get()});
  tree->Align({12, 13});
  ASSERT_EQ(loader.objects_.size(), 2u);
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree->BuildRenderTree()->Draw(&canvas, context.get());
  canvas.EndPaint();
  size_t images = 0;
  for (const auto& op : canvas.GetJson()[0].GetArray()) {
    if (op.HasMember("src")) {
      const auto& obj = loader.objects_[images++];
      ASSERT_EQ(obj->origins_.size(), 1u);
      EXPECT_EQ(obj->spec_.width_mode_, tttext::LayoutMode::kAtMost);
      EXPECT_EQ(obj->origins_[0], (PointF{op["rect"]["left"].GetFloat() + 12,
                                          op["rect"]["top"].GetFloat() + 13}));
    }
  }
  EXPECT_EQ(images, 2u);
}

TEST(MarkdownLayoutTreeBuilderTest, ResolvesBlockViewsBeforeLayout) {
  MarkdownParserDiscount parser;
  auto* source = parser.Parse(
      "- ![](blockview://first)![](blockview://second)\n"
      "- A![](blockview://after-text)\n"
      "- [[1]]![](blockview://after-ref)\n"
      "- > ![](blockview://quoted)\n\n"
      "| ![](blockview://header) |\n"
      "| --- |\n"
      "| A![](blockview://body) |\n\n"
      "![](blockview://outside)");
  auto tree = MarkdownLayoutTreeBuilder::Build(source, MakeStyle());
  std::vector<std::pair<std::string, bool>> views;
  for (size_t i = 0; i < tree->GetNodeCount(); ++i) {
    const auto* node = tree->GetNode(i);
    if (node->GetType() != LayoutNodeType::kPlaceholder) {
      continue;
    }
    const auto& payload = static_cast<const LayoutPlaceholder*>(node)->payload_;
    if (const auto* view =
            std::get_if<LayoutPlaceholder::InlineView>(&payload)) {
      views.emplace_back(view->id_, view->is_block_);
    }
  }
  const std::vector<std::pair<std::string, bool>> expected = {
      {"first", false},     {"second", true},  {"after-text", true},
      {"after-ref", false}, {"quoted", false}, {"header", false},
      {"body", false},      {"outside", true}};
  EXPECT_EQ(views, expected);
}

TEST(MarkdownLayoutTreeBuilderTest, AlignsVisibleViewsAfterTextAndSpacing) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  root->box_style_.padding_ = {3, 0, 0, 4};
  auto* split = tree.AppendChild<LayoutSplit>(root);
  split->line_style_.width_ = 2;
  auto* p = tree.AppendChild<LayoutParagraph>(root);
  p->box_style_.margin_.left_ = 6;
  p->box_style_.border_width_ = {2, 0, 0, 3};
  p->box_style_.padding_.top_ = 5;
  MarkdownLayoutTreeBuilder::AppendText(tree, p, "甲");
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, p, LayoutPlaceholder::InlineSpace{7});
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, p, LayoutPlaceholder::InlineView{"first"});
  MarkdownLayoutTreeBuilder::AppendText(tree, p, "\n");
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, p, LayoutPlaceholder::InlineView{"second"});
  tree.Layout({200, 200, -1, context.get()});
  tree.Align({10, 20});
  EXPECT_EQ(split->GetOrigin(), (PointF{14, 23}));
  EXPECT_EQ(p->GetOrigin(), (PointF{20, 25}));
  EXPECT_EQ(p->GetContentOrigin(), (PointF{23, 32}));
  auto render = tree.BuildRenderTree();
  const auto* para = static_cast<const RenderParagraph*>(
      render->GetNode(render->GetNodeCount() - 1));
  const auto* region = para->GetRegion();
  ASSERT_EQ(region->GetLineCount(), 2u);
  ASSERT_EQ(loader.objects_.size(), 2u);
  for (uint32_t i = 0; i < 2; ++i) {
    float rect[4];
    region->GetLine(i)->GetCharBoundingRect(rect, i == 0 ? 1 : 3);
    const auto& origins = loader.objects_[i]->origins_;
    ASSERT_EQ(origins.size(), 1u);
    EXPECT_EQ(origins.front(), (PointF{23 + rect[0], 32 + rect[1]}));
  }

  loader.objects_.clear();
  tree.Layout({200, 200, 1, context.get()});
  tree.Align({10, 20});
  ASSERT_EQ(loader.objects_.size(), 2u);
  EXPECT_EQ(loader.objects_[0]->origins_.size(), 1u);
  EXPECT_TRUE(loader.objects_[1]->origins_.empty());
}

std::string DrawnText(const MarkdownRenderTree& tree,
                      MarkdownContext* context) {
  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree.Draw(&canvas, context);
  canvas.EndPaint();
  std::string text;
  for (const auto& op : canvas.GetJson()[0].GetArray()) {
    if (op.HasMember("text")) {
      text += op["text"].GetString();
    }
  }
  return text;
}

TEST(MarkdownLayoutTreeBuilderTest, AppendsTruncationAtParagraphBoundary) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  style.normal_text_.base_.font_size_ = 10;
  style.normal_text_.base_.paragraph_space_ = 0;
  style.normal_text_.block_.padding_left_ = 4;
  style.truncation_.truncation_.content_ = "续";
  MarkdownParserDiscount parser;
  auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse("甲\n\n乙"), style);
  const auto* first =
      static_cast<const LayoutParagraph*>(tree->GetRoot()->GetFirstChild());
  const auto& box = tree->Layout({100, 100, 1, context.get()});
  EXPECT_TRUE(box.overflow_);
  EXPECT_EQ(box.char_range_.end_, 1);
  EXPECT_FLOAT_EQ(first->GetLayoutBox().content_rect_.GetWidth(), 20);
  EXPECT_FLOAT_EQ(box.border_rect_.GetWidth(), 24);
  auto truncated = tree->BuildRenderTree();

  const float height = box.border_rect_.GetHeight() + 1;
  for (int lines : {-1, 2}) {
    EXPECT_TRUE(tree->Layout({100, height, lines, context.get()}).overflow_);
    EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "甲续");
  }
  EXPECT_FALSE(tree->Layout({100, 100, 2, context.get()}).overflow_);
  EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "甲乙");
  EXPECT_EQ(DrawnText(*truncated, context.get()), "甲续");
  EXPECT_LE(tree->Layout({9, 100, 1, context.get()}).border_rect_.GetWidth(),
            9);
}

TEST(MarkdownLayoutTreeBuilderTest, TruncationUpdatesNestedCharacterRanges) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  auto* first = tree.AppendChild<LayoutParagraph>(root);
  MarkdownLayoutTreeBuilder::AppendText(tree, first, "前")
      ->style_.SetTextSize(10);
  auto* group = tree.AppendChild<LayoutBlock>(root);
  auto* paragraph = tree.AppendChild<LayoutParagraph>(group);
  paragraph->paragraph_style_.SetEllipsis("续");
  paragraph->paragraph_style_.SetHorizontalAlign(
      tttext::ParagraphHorizontalAlignment::kJustify);
  paragraph->last_line_alignment_ =
      tttext::ParagraphHorizontalAlignment::kRight;
  MarkdownLayoutTreeBuilder::AppendText(tree, paragraph, "甲乙丙")
      ->style_.SetTextSize(10);
  auto* next = tree.AppendChild<LayoutParagraph>(root);
  MarkdownLayoutTreeBuilder::AppendText(tree, next, "丁");
  ASSERT_TRUE(tree.Layout({32, 100, 2, context.get()}).overflow_);
  EXPECT_EQ(root->GetLayoutBox().text_overflow_,
            MarkdownTextOverflow::kEllipsis);
  EXPECT_FLOAT_EQ(paragraph->GetFirstLine()->GetLineRight(), 32);
  EXPECT_EQ(paragraph->GetCharRange().start_, 1);
  EXPECT_EQ(paragraph->GetCharRange().end_, 3);
  EXPECT_EQ(group->GetCharRange().end_, 3);
  EXPECT_EQ(root->GetCharRange().end_, 3);
  auto render = tree.BuildRenderTree();
  EXPECT_EQ(render->GetRoot()->GetCharRange().end_, 3);
  EXPECT_EQ(DrawnText(*render, context.get()), "前甲乙续");
}

TEST(MarkdownLayoutTreeBuilderTest, TruncatesOnlyTheLastVisibleBlock) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownParserDiscount parser;
  auto style = MakeStyle();
  auto tree =
      MarkdownLayoutTreeBuilder::Build(parser.Parse("abc\n\ndef"), style);
  for (const auto& limits : {LayoutConstraints{300, 1000, 1, context.get()},
                             LayoutConstraints{300, 30, -1, context.get()}}) {
    ASSERT_TRUE(tree->Layout(limits).overflow_);
    EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "abc…");
  }
  const auto& empty = tree->Layout({300, 1, -1, context.get()});
  EXPECT_TRUE(empty.overflow_);
  EXPECT_EQ(empty.line_count_, 0);
  EXPECT_FALSE(empty.text_overflow_);
  EXPECT_EQ(tree->BuildRenderTree()->GetNodeCount(), 1u);

  tree = MarkdownLayoutTreeBuilder::Build(parser.Parse("abc\n\n---\n\ndef"),
                                          style);
  tree->Layout({300, 1000, -1, context.get()});
  const auto* split = static_cast<const LayoutBlock*>(
      tree->GetRoot()->GetFirstChild()->GetNext());
  ASSERT_EQ(split->GetType(), LayoutNodeType::kSplit);
  const auto height = split->GetLayoutBox().border_rect_.GetBottom();
  ASSERT_TRUE(tree->Layout({300, height, -1, context.get()}).overflow_);
  EXPECT_EQ(tree->GetRoot()->GetLayoutBox().text_overflow_,
            MarkdownTextOverflow::kClip);
  EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "abc");
}

TEST(MarkdownLayoutTreeBuilderTest, ReportsOverflowOfLastPlacedElement) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  style.normal_text_.base_.text_overflow_ = MarkdownTextOverflow::kEllipsis;
  style.code_block_.base_.text_overflow_ = MarkdownTextOverflow::kClip;
  MarkdownParserDiscount parser;
  auto tree = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("甲\n\n```\ncode\n```\n\n乙"), style);
  const auto& full = tree->Layout({300, 500, -1, context.get()});
  ASSERT_EQ(full.line_count_, 3);
  EXPECT_FALSE(full.text_overflow_);
  const auto* code = static_cast<const LayoutBlock*>(
      tree->GetRoot()->GetFirstChild()->GetNext());
  const float code_bottom = code->GetLayoutBox().border_rect_.GetBottom();
  EXPECT_EQ(tree->Layout({300, 500, 1, context.get()}).text_overflow_,
            MarkdownTextOverflow::kEllipsis);
  EXPECT_EQ(tree->Layout({300, 500, 2, context.get()}).text_overflow_,
            MarkdownTextOverflow::kClip);
  EXPECT_EQ(tree->Layout({300, code_bottom, -1, context.get()}).text_overflow_,
            MarkdownTextOverflow::kClip);
  EXPECT_FALSE(tree->Layout({300, 500, 3, context.get()}).text_overflow_);
}

TEST(MarkdownLayoutTreeBuilderTest, ReportsTableBodyOverflowForHeaderOnly) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownParserDiscount parser;
  auto style = MakeStyle();
  for (auto policy :
       {MarkdownTextOverflow::kClip, MarkdownTextOverflow::kEllipsis}) {
    style.table_cell_.base_.text_overflow_ = policy;
    style.table_header_.base_.text_overflow_ =
        policy == MarkdownTextOverflow::kClip ? MarkdownTextOverflow::kEllipsis
                                              : MarkdownTextOverflow::kClip;
    auto tree = MarkdownLayoutTreeBuilder::Build(
        parser.Parse("|甲|乙|\n|-|-|\n|丙|丁|\n\n后"), style);
    const auto& header = tree->Layout({300, 300, 1, context.get()});
    EXPECT_EQ(header.text_overflow_, policy);
    const auto* table =
        static_cast<const LayoutTable*>(tree->GetRoot()->GetFirstChild());
    EXPECT_EQ(table->GetLayoutBox().text_overflow_, policy);
    EXPECT_EQ(tree->Layout({300, 300, 2, context.get()}).text_overflow_,
              policy);
    EXPECT_FALSE(table->GetLayoutBox().text_overflow_);
  }
}

TEST(MarkdownLayoutTreeBuilderTest, PreservesParagraphTruncationAndClip) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  style.truncation_.truncation_.content_ = "续";
  MarkdownParserDiscount parser;
  auto tree =
      MarkdownLayoutTreeBuilder::Build(parser.Parse("甲  \n乙\n\n丙"), style);
  ASSERT_TRUE(tree->Layout({100, 100, 1, context.get()}).overflow_);
  EXPECT_EQ(tree->GetRoot()->GetLayoutBox().text_overflow_,
            MarkdownTextOverflow::kEllipsis);
  EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "甲续");

  style.normal_text_.base_.text_overflow_ = MarkdownTextOverflow::kClip;
  tree = MarkdownLayoutTreeBuilder::Build(parser.Parse("甲\n\n乙"), style);
  ASSERT_TRUE(tree->Layout({100, 100, 1, context.get()}).overflow_);
  EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "甲");
}

TEST(MarkdownLayoutTreeBuilderTest, ClipsPartiallyVisibleLastLineAtPageBounds) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  auto& base = style.normal_text_.base_;
  base.font_size_ = 10;
  base.line_height_ = 14;
  base.text_overflow_ = MarkdownTextOverflow::kClip;
  MarkdownParserDiscount parser;
  auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse("甲乙丙丁"), style);
  const auto& box = tree->Layout({20, 18, -1, context.get()});
  EXPECT_TRUE(box.overflow_);
  EXPECT_EQ(box.text_overflow_, MarkdownTextOverflow::kClip);
  EXPECT_EQ(box.line_count_, 2);
  EXPECT_EQ(box.char_range_.end_, 4);
  EXPECT_EQ(box.border_rect_, RectF::MakeWH(20, 18));
  EXPECT_EQ(tree->GetHeightByCharCount(2), 14);
  EXPECT_EQ(tree->GetHeightByCharCount(3), 18);
  EXPECT_EQ(tree->GetHeightByCharCount(4), 18);
  tree->Align({50, 60});
  auto render = tree->BuildRenderTree();
  const auto cursor = render->PrepareTypewriterFrame(context.get(), 2, true);
  ASSERT_TRUE(cursor.cursor_);
  EXPECT_GT(cursor.cursor_rect_.GetBottom(), 18);
  EXPECT_EQ(tree->GetTypewriterHeight(cursor), 18);
  const auto* paragraph =
      static_cast<const RenderParagraph*>(render->GetNode(1));
  EXPECT_EQ(paragraph->GetRegion()->GetLayoutedHeight(), 28);

  // The line limit must not include a line that starts at the bottom edge.
  EXPECT_EQ(tree->Layout({20, 14, 2, context.get()}).line_count_, 1);
  EXPECT_EQ(tree->GetRoot()->GetCharRange().end_, 2);
  EXPECT_FALSE(tree->Layout({20, 28, -1, context.get()}).overflow_);
  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  for (int count : {3, 4}) {
    canvas.StartPaint();
    canvas.Save();
    canvas.Translate(3, 5);
    render->Draw(&canvas, context.get(), count);
    canvas.Restore();
    canvas.EndPaint();
    const auto& ops = canvas.GetJson()[0];
    ASSERT_EQ(ops.Size(), 3u);
    ASSERT_STREQ(ops[0]["op"].GetString(), "clip");
    const auto& clip = ops[0]["rect"];
    EXPECT_EQ(clip["left"].GetFloat(), 3);
    EXPECT_EQ(clip["top"].GetFloat(), 5);
    EXPECT_EQ(clip["right"].GetFloat(), 23);
    EXPECT_EQ(clip["bottom"].GetFloat(), 23);
    EXPECT_STREQ(ops[1]["text"].GetString(), "甲乙");
    EXPECT_STREQ(ops[2]["text"].GetString(), count == 3 ? "丙" : "丙丁");
  }
}

TEST(MarkdownLayoutTreeBuilderTest, StandaloneClipOverridesParagraphEllipsis) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  auto& card = style.span_styles_["card"];
  MarkdownStyleInitializer::InitializeSpanStyle(&card);
  card.base_.text_overflow_ = MarkdownTextOverflow::kClip;
  MarkdownParserDiscount parser;
  auto tree = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("<p class='card'>甲</p>\n\n乙"), style);
  ASSERT_TRUE(tree->Layout({100, 100, 1, context.get()}).overflow_);
  EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "甲");
  ASSERT_EQ(tree->Layout({100, 5, -1, context.get()}).line_count_, 1);
  EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "甲");

  // An empty marker alone does not enable partial lines.
  style.truncation_.truncation_.content_.clear();
  tree = MarkdownLayoutTreeBuilder::Build(parser.Parse("甲"), style);
  EXPECT_EQ(tree->Layout({100, 5, -1, context.get()}).line_count_, 0);
}

TEST(MarkdownLayoutTreeBuilderTest, ClipsWideGlyphWithoutStoppingLayout) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MakeStyle();
  style.normal_text_.base_.font_size_ = 10;
  style.normal_text_.base_.text_overflow_ = MarkdownTextOverflow::kClip;
  MarkdownParserDiscount parser;
  auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse("甲\n\n乙"), style);
  const auto& box = tree->Layout({6, 100, -1, context.get()});
  ASSERT_EQ(box.line_count_, 2);
  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree->BuildRenderTree()->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 3u);
  ASSERT_STREQ(ops[0]["op"].GetString(), "clip");
  EXPECT_EQ(ops[0]["rect"]["right"].GetFloat(), 6);
  EXPECT_EQ(ops[0]["rect"]["bottom"].GetFloat(), box.border_rect_.GetHeight());
  EXPECT_STREQ(ops[1]["text"].GetString(), "甲");
  EXPECT_STREQ(ops[2]["text"].GetString(), "乙");
}

TEST(MarkdownLayoutTreeBuilderTest, PageClipPreservesFullWidthBlockView) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = MakeStyle();
  style.root_.block_.margin_left_ = 5;
  style.root_.block_.margin_top_ = 2;
  style.root_.block_.max_width_ = 60;
  style.normal_text_.base_.text_overflow_ = MarkdownTextOverflow::kClip;
  MarkdownParserDiscount parser;
  auto tree = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("![](blockview://card)"), style, context.get());
  ASSERT_TRUE(tree->Layout({100, 12, -1, context.get()}).overflow_);
  tree->Align({30, 40});
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree->BuildRenderTree()->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 2u);
  ASSERT_STREQ(ops[0]["op"].GetString(), "clip");
  EXPECT_EQ(ops[0]["rect"]["left"].GetFloat(), 0);
  EXPECT_EQ(ops[0]["rect"]["right"].GetFloat(), 100);
  EXPECT_EQ(ops[0]["rect"]["bottom"].GetFloat(), 12);
  EXPECT_EQ(ops[1]["rect"]["left"].GetFloat(), 0);
  EXPECT_EQ(ops[1]["rect"]["right"].GetFloat(), 100);
  EXPECT_GT(ops[1]["rect"]["bottom"].GetFloat(), 12);
}

MarkdownStyle TruncationViewStyle() {
  auto style = MakeStyle();
  style.normal_text_.base_.font_size_ = 10;
  style.normal_text_.base_.line_height_ = 24;
  style.truncation_.truncation_.truncation_type_ =
      MarkdownTruncationType::kView;
  style.truncation_.truncation_.content_ = "more";
  return style;
}

TEST(MarkdownLayoutTreeBuilderTest, PlacesTruncationViewAtLastParagraphWidth) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = TruncationViewStyle();
  style.root_.block_.padding_left_ = 5;
  style.normal_text_.block_.padding_left_ = 3;
  style.normal_text_.block_.padding_right_ = 2;
  style.normal_text_.base_.paragraph_space_ = 4;
  MarkdownParserDiscount parser;
  auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse("甲\n\n乙丙\n\n丁"),
                                               style, context.get());
  EXPECT_FALSE(tree->Layout({100, 200, -1, context.get()}).overflow_);
  EXPECT_TRUE(loader.objects_.empty());

  const auto& box = tree->Layout({100, 200, 2, context.get()});
  ASSERT_TRUE(box.overflow_);
  ASSERT_EQ(loader.objects_.size(), 1u);
  const auto view = loader.objects_.front();
  EXPECT_EQ(view->src_, "more");
  EXPECT_EQ(view->load_width_, 90);
  EXPECT_EQ(view->spec_.width_, 90);
  EXPECT_EQ(view->spec_.width_mode_, tttext::LayoutMode::kAtMost);
  EXPECT_EQ(box.border_rect_.GetWidth(), 42);
  EXPECT_EQ(box.char_range_.end_, 3);
  const auto* last = static_cast<const LayoutParagraph*>(
      tree->GetRoot()->GetFirstChild()->GetNext());
  const auto* line = last->GetFirstLine();
  const float top = 28 + line->GetLineBaseLine() - 13;
  EXPECT_EQ(line->GetLineRight(), 32);

  auto render = tree->BuildRenderTree();
  render->UpdateTruncationBounds();
  EXPECT_EQ(view->bounds_, RectF(28, top, 12, 20));
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  render->Draw(&canvas, context.get());
  canvas.EndPaint();
  EXPECT_TRUE(view->origins_.empty());
  EXPECT_EQ(view->bounds_, RectF(28, top, 12, 20));
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 4u);
  EXPECT_STREQ(ops[3]["src"].GetString(), "more");
  EXPECT_EQ(ops[3]["rect"]["left"].GetFloat(), 28);
  EXPECT_EQ(ops[3]["rect"]["top"].GetFloat(), top);
  canvas.StartPaint();
  render->Draw(&canvas, context.get(), 1);
  canvas.EndPaint();
  EXPECT_TRUE(view->bounds_.IsEmpty());
  tree->Align({10, 20});
  ASSERT_EQ(view->origins_.size(), 1u);
  EXPECT_EQ(view->origins_.front(), (PointF{38, top + 20}));
  tree->Layout({100, 200, -1, context.get()});
  tree->Align();
  EXPECT_EQ(view->origins_.size(), 1u);
  EXPECT_EQ(loader.objects_.size(), 1u);
  EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "甲乙丙丁");
  render->UpdateTruncationBounds();
  EXPECT_EQ(view->bounds_, RectF(28, top, 12, 20));
}

TEST(MarkdownLayoutTreeBuilderTest, TruncationViewReservesSpaceOnlyAtEnd) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = TruncationViewStyle();
  style.normal_text_.base_.text_align_ = MarkdownTextAlign::kJustify;
  style.normal_text_.base_.last_line_alignment_ = MarkdownTextAlign::kRight;
  MarkdownParserDiscount parser;
  auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse("甲乙丙丁戊己"),
                                               style, context.get());
  const auto& box = tree->Layout({42, 100, 1, context.get()});
  EXPECT_TRUE(box.overflow_);
  ASSERT_EQ(loader.objects_.size(), 1u);
  EXPECT_EQ(box.char_range_.end_, 3);
  tree->Align();
  const auto view = loader.objects_.front();
  ASSERT_EQ(view->origins_.size(), 1u);
  EXPECT_EQ(view->origins_.front().x_, 30);
  auto render = tree->BuildRenderTree();
  tree.reset();
  MockMarkdownCanvas canvas(&loader);
  for (int count : {2, 3}) {
    canvas.StartPaint();
    render->Draw(&canvas, context.get(), count);
    canvas.EndPaint();
    std::string text;
    int views = 0;
    for (const auto& op : canvas.GetJson()[0].GetArray()) {
      if (op.HasMember("text")) {
        text += op["text"].GetString();
      } else if (op.HasMember("src")) {
        EXPECT_STREQ(op["src"].GetString(), "more");
        ++views;
      }
    }
    EXPECT_EQ(text, count == 2 ? "甲乙" : "甲乙丙");
    EXPECT_EQ(views, count == 3 ? 1 : 0);
  }
}

TEST(MarkdownLayoutTreeBuilderTest, SkipsUnavailableOrHiddenTruncationView) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  auto style = TruncationViewStyle();
  MarkdownParserDiscount parser;
  auto* source = parser.Parse("甲\n\n乙");
  auto tree = MarkdownLayoutTreeBuilder::Build(source, style);
  ASSERT_TRUE(tree->Layout({100, 100, 1, context.get()}).overflow_);
  EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "甲");
  MockMarkdownResourceLoader unavailable;
  context->SetResourceLoader(&unavailable);
  ASSERT_TRUE(tree->Layout({100, 100, 1, context.get()}).overflow_);
  EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "甲");
  context->SetResourceLoader(&loader);
  tree->Layout({100, 100, 0, context.get()});
  EXPECT_TRUE(loader.objects_.empty());
  tree->Layout({10, 100, 1, context.get()});
  tree->Align();
  ASSERT_EQ(loader.objects_.size(), 1u);
  EXPECT_TRUE(loader.objects_[0]->origins_.empty());
  EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "甲");
  style.normal_text_.base_.text_overflow_ = MarkdownTextOverflow::kClip;
  tree = MarkdownLayoutTreeBuilder::Build(source, style);
  tree->Layout({100, 100, 1, context.get()});
  EXPECT_EQ(loader.objects_.size(), 1u);
  EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), "甲");
}

TEST(MarkdownLayoutTreeBuilderTest, TruncationViewReplacesClippedInlineView) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = TruncationViewStyle();
  MarkdownParserDiscount parser;
  auto tree = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("甲![标签](inlineview://badge)\n\n乙"), style,
      context.get());
  const auto& box = tree->Layout({22, 25, -1, context.get()});
  ASSERT_TRUE(box.overflow_);
  ASSERT_EQ(loader.objects_.size(), 2u);
  EXPECT_EQ(box.char_range_.end_, 1);
  tree->Align({7, 9});
  const auto& badge = loader.objects_[0];
  const auto& more = loader.objects_[1];
  EXPECT_TRUE(badge->origins_.empty());
  ASSERT_EQ(more->origins_.size(), 1u);
  EXPECT_EQ(more->origins_[0].x_, 17);
  auto render = tree->BuildRenderTree();
  EXPECT_TRUE(render->GetInlineViews().empty());
  const auto* last = static_cast<const RenderParagraph*>(render->GetNode(1));
  EXPECT_EQ(last->GetText({0, 2}), "甲");
  const auto* placement = last->GetTruncationView();
  ASSERT_NE(placement, nullptr);
  EXPECT_EQ(placement->drawable_, more);
  EXPECT_EQ(placement->rect_.GetLeft(), 10);
  render->UpdateTruncationBounds();
  EXPECT_EQ(more->bounds_, placement->rect_);
}

TEST(MarkdownLayoutTreeBuilderTest, FormulaFallbackDrawsOriginalDelimiters) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownParserDiscount parser;
  for (const auto* source : {"a $x$ b $$z$$", "$$x+y$$", R"(\[x+y\])"}) {
    auto tree = MarkdownLayoutTreeBuilder::Build(parser.Parse(source),
                                                 MakeStyle(), context.get());
    tree->Layout({300, 100, -1, context.get()});
    EXPECT_EQ(DrawnText(*tree->BuildRenderTree(), context.get()), source);
  }
}

TEST(MarkdownLayoutTreeBuilderTest, PrefetchesHeightWithoutMovingTheCursor) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = MakeStyle();
  style.normal_text_.base_.font_size_ = 10;
  style.normal_text_.base_.line_height_ = 14;
  style.root_.block_.padding_bottom_ = 5;
  style.typewriter_cursor_.typewriter_cursor_ = {"cursor",
                                                 MarkdownVerticalAlign::kTop};
  MarkdownParserDiscount parser;
  auto layout = MarkdownLayoutTreeBuilder::Build(parser.Parse("甲乙丙丁"),
                                                 style, context.get());
  layout->Layout({20, 200, -1, context.get()});
  auto render = layout->BuildRenderTree();
  const auto frame = [&](int count) {
    return render->PrepareTypewriterFrame(context.get(), count, false);
  };
  ASSERT_EQ(loader.objects_.size(), 1u);
  const auto& cursor = loader.objects_.front();
  const auto current = frame(1);
  EXPECT_EQ(layout->GetTypewriterHeight(frame(0)), 0);
  // The 20px cursor extends below the 14px line.
  EXPECT_EQ(current.cursor_rect_.GetBottom(), 20);
  EXPECT_EQ(layout->GetTypewriterHeight(current), 14);
  // The last visible character is on line one, the cursor is on line two.
  EXPECT_EQ(layout->GetHeightByCharCount(2), 14);
  EXPECT_EQ(layout->GetTypewriterHeight(MarkdownRenderTree::TypewriterFrame{2}),
            14);
  EXPECT_EQ(layout->GetHeightByCharCount(2, /*has_cursor=*/true), 28);
  const auto wrapped = frame(2);
  EXPECT_EQ(wrapped.cursor_rect_.GetBottom(), 34);
  EXPECT_EQ(layout->GetTypewriterHeight(wrapped), 28);
  // Only a completed prefix includes the root's bottom padding.
  EXPECT_EQ(layout->GetTypewriterHeight(frame(3)), 28);
  EXPECT_EQ(layout->GetTypewriterHeight(frame(4)), 33);
  EXPECT_EQ(layout->GetTypewriterHeight(current), 14);
  EXPECT_TRUE(cursor->origins_.empty());
  EXPECT_TRUE(cursor->bounds_.IsEmpty());
  EXPECT_EQ(cursor->measure_count_, 1);
}

TEST(MarkdownLayoutTreeBuilderTest, TypewriterUsesNextCharacterThenFinalRight) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = MakeStyle();
  style.normal_text_.base_.font_size_ = 10;
  style.normal_text_.base_.line_height_ = 24;
  style.root_.block_.padding_left_ = 3;
  style.typewriter_cursor_.typewriter_cursor_ = {"cursor",
                                                 MarkdownVerticalAlign::kTop};
  MarkdownParserDiscount parser;
  auto layout = MarkdownLayoutTreeBuilder::Build(parser.Parse("甲乙丙丁"),
                                                 style, context.get());
  layout->Layout({23, 200, -1, context.get()});
  layout->Align({30, 40});
  auto tree = layout->BuildRenderTree();
  ASSERT_EQ(loader.objects_.size(), 1u);
  const auto& cursor = loader.objects_.front();
  EXPECT_EQ(cursor->src_, "cursor");
  EXPECT_EQ(cursor->load_width_, 23);
  EXPECT_EQ(cursor->spec_.width_, 23);
  EXPECT_EQ(cursor->spec_.width_mode_, tttext::LayoutMode::kAtMost);
  EXPECT_EQ(cursor->spec_.height_mode_, tttext::LayoutMode::kIndefinite);
  MockMarkdownCanvas canvas(&loader);
  auto draw = [&](int step, bool complete) {
    auto frame = tree->PrepareTypewriterFrame(context.get(), step, complete);
    frame.AlignCursor({30, 40});
    canvas.StartPaint();
    tree->Draw(&canvas, context.get(), frame);
    canvas.EndPaint();
    EXPECT_EQ(cursor->bounds_, frame.cursor_rect_);
    return frame.cursor_rect_;
  };
  EXPECT_TRUE(draw(0, false).IsEmpty());
  // Only 10px remain on line one. A 12px cursor still starts at 乙.
  EXPECT_EQ(draw(1, true), RectF(13, 0, 12, 20));
  EXPECT_EQ(draw(2, true), RectF(3, 24, 12, 20));
  const auto& ops = canvas.GetJson()[0];
  const auto& last = ops[ops.Size() - 1];
  ASSERT_STREQ(last["op"].GetString(), "image");
  EXPECT_STREQ(last["src"].GetString(), "cursor");
  EXPECT_EQ(last["rect"]["left"].GetFloat(), 3);
  EXPECT_EQ(last["rect"]["top"].GetFloat(), 24);
  EXPECT_EQ(draw(4, false), RectF(23, 24, 12, 20));
  EXPECT_EQ(draw(10, false), RectF(23, 24, 12, 20));
  EXPECT_TRUE(draw(4, true).IsEmpty());
  EXPECT_EQ(cursor->origins_,
            (std::vector<PointF>{{43, 40}, {33, 64}, {53, 64}, {53, 64}}));
  EXPECT_EQ(cursor->measure_count_, 1);
  EXPECT_EQ(loader.objects_.size(), 1u);
  draw(1, false);
  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), 1);
  canvas.EndPaint();
  EXPECT_TRUE(cursor->bounds_.IsEmpty());
  EXPECT_EQ(canvas.GetResult().find("cursor"), std::string::npos);
}

TEST(MarkdownLayoutTreeBuilderTest, AlignsCursorInNextParagraphAndTableCell) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = MakeStyle();
  style.normal_text_.base_.line_height_ = 32;
  style.normal_text_.base_.paragraph_space_ = 6;
  auto& cursor_style = style.typewriter_cursor_.typewriter_cursor_;
  cursor_style.custom_cursor_ = "cursor";
  MarkdownParserDiscount parser;
  auto layout = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("甲\n\n乙\n\n|a|b|\n|-|-|\n|c|d|"), style, context.get());
  layout->Layout({300, 500, -1, context.get()});
  auto tree = layout->BuildRenderTree();
  ASSERT_EQ(loader.objects_.size(), 1u);
  EXPECT_TRUE(tree->GetInlineViews().empty());
  const auto* second = static_cast<const LayoutParagraph*>(
      layout->GetRoot()->GetFirstChild()->GetNext());
  const auto* line = second->GetFirstLine();
  const auto rect = tree->GetTextBoundingRect({1, 2});
  auto cursor_top = [&](MarkdownVerticalAlign align) {
    cursor_style.vertical_align_ = align;
    tree->SetTypewriterCursor(cursor_style, loader.objects_.front());
    auto frame = tree->PrepareTypewriterFrame(context.get(), 1, true);
    EXPECT_EQ(frame.cursor_rect_.GetLeft(), rect.GetLeft());
    EXPECT_EQ(layout->GetTypewriterHeight(frame), rect.GetBottom());
    return frame.cursor_rect_.GetTop();
  };
  EXPECT_EQ(cursor_top(MarkdownVerticalAlign::kBaseline),
            rect.GetTop() + line->GetLineBaseLine() - 13);
  EXPECT_EQ(cursor_top(MarkdownVerticalAlign::kCenter),
            rect.GetTop() + (rect.GetHeight() - 20) / 2);
  EXPECT_EQ(cursor_top(MarkdownVerticalAlign::kBottom), rect.GetBottom() - 20);
  EXPECT_EQ(cursor_top(MarkdownVerticalAlign::kTop), rect.GetTop());
  const auto cell = tree->PrepareTypewriterFrame(context.get(), 3, true);
  const auto next = tree->GetTextBoundingRect({3, 4});
  EXPECT_EQ(cell.cursor_rect_, RectF(next.GetLeft(), next.GetTop(), 12, 20));

  const auto* table = static_cast<const LayoutTable*>(second->GetNext());
  const auto* header =
      static_cast<const LayoutTableRow*>(table->GetFirstChild());
  const float header_bottom = table->GetLayoutBox().border_rect_.GetTop() +
                              header->GetLayoutBox().border_rect_.GetBottom();
  EXPECT_EQ(layout->GetHeightByCharCount(2), rect.GetBottom());
  EXPECT_EQ(layout->GetHeightByCharCount(3), header_bottom);
  EXPECT_EQ(layout->GetHeightByCharCount(4), header_bottom);
  const auto body = tree->PrepareTypewriterFrame(context.get(), 4, true);
  ASSERT_GT(body.cursor_rect_.GetBottom(), header_bottom);
  EXPECT_EQ(layout->GetTypewriterHeight(body), layout->GetHeightByCharCount(5));
}

TEST(MarkdownLayoutTreeBuilderTest, ScrollUpdatesOnlyDescendantViewBounds) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = MakeStyle();
  style.table_.scroll_.scroll_x_ = true;
  style.table_.block_.min_width_ = 300;
  MarkdownParserDiscount parser;
  auto layout = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("| a | b |\n|---|---|\n| ![](inlineview://cell) | x |\n\n"
                   "![](inlineview://after)"),
      style, context.get());
  layout->GetRoot()->scroll_x_ = true;
  layout->GetRoot()->box_style_.min_width_ = 400;
  layout->Layout({160, 500, -1, context.get()});
  layout->Align({50, 30});
  auto tree = layout->BuildRenderTree();
  ASSERT_EQ(tree->GetScrollableRegions().size(), 2u);
  const auto origin = tree->GetScrollableRegions()[1]->GetPageOrigin();
  auto* table = tree->GetScrollableRegionByPoint(origin);
  ASSERT_EQ(table, tree->GetScrollableRegions()[1]);
  // Column measurement may load a provisional view before final layout.
  std::shared_ptr<AlignedObject> cell;
  for (const auto& object : loader.objects_) {
    if (object->src_ == "cell" && !object->origins_.empty()) {
      cell = object;
    }
  }
  ASSERT_NE(cell, nullptr);
  const auto after = loader.objects_.back();
  ASSERT_EQ(after->src_, "after");
  ASSERT_EQ(cell->origins_.size(), 1u);
  const auto pos = cell->origins_.front() - PointF{50, 30};
  const int measures = cell->measure_count_;
  ASSERT_TRUE(table->SetScrollXOffset(-30));
  EXPECT_EQ(cell->bounds_, RectF(pos.x_ - 30, pos.y_, 12, 20));
  EXPECT_FALSE(table->SetScrollXOffset(-30));
  EXPECT_EQ(cell->bounds_count_, 1);
  EXPECT_EQ(after->bounds_count_, 0);

  ASSERT_TRUE(tree->GetRoot()->SetScrollXOffset(-10));
  EXPECT_EQ(cell->bounds_, RectF(pos.x_ - 40, pos.y_, 12, 20));
  EXPECT_EQ(after->bounds_count_, 1);
  ASSERT_TRUE(table->StartScrollInertia(-500));
  ASSERT_TRUE(table->AdvanceScrollInertia(16));
  EXPECT_FLOAT_EQ(cell->bounds_.GetLeft(),
                  pos.x_ - 10 + table->GetScrollXOffset());
  EXPECT_EQ(cell->bounds_count_, 3);
  EXPECT_EQ(after->bounds_count_, 1);
  const auto cell_bounds = cell->bounds_;
  const auto after_bounds = after->bounds_;
  tree->UpdateDrawableBounds();
  EXPECT_EQ(cell->bounds_, cell_bounds);
  EXPECT_EQ(after->bounds_, after_bounds);
  EXPECT_EQ(cell->bounds_count_, 4);
  EXPECT_EQ(after->bounds_count_, 2);
  EXPECT_EQ(cell->measure_count_, measures);
  EXPECT_EQ(cell->origins_.size(), 1u);
  for (const auto& object : loader.objects_) {
    if (object->origins_.empty()) {
      EXPECT_EQ(object->bounds_count_, 0);
    }
  }
}

TEST(MarkdownLayoutTreeBuilderTest, InheritedScrollPositionsViewsWithoutAlign) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->scroll_x_ = true;
  root->box_style_.min_width_ = 160;
  root->box_style_.padding_.left_ = 5;
  auto* p = layout.AppendChild<LayoutParagraph>(root);
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, p, LayoutPlaceholder::InlineView{"view"});
  layout.Layout({80, 100, -1, context.get()});
  auto old = layout.BuildRenderTree();
  ASSERT_TRUE(old->GetRoot()->SetScrollXOffset(-60));
  const auto previous = loader.objects_.back();
  EXPECT_EQ(previous->bounds_.GetLeft(), -55);

  layout.Layout({120, 100, -1, context.get()});
  auto next = layout.BuildRenderTree();
  const auto current = loader.objects_.back();
  ASSERT_NE(current, previous);
  next->InheritScrollState(*old);
  EXPECT_EQ(next->GetRoot()->GetScrollXOffset(), -45);
  EXPECT_EQ(current->bounds_, RectF(-40, previous->bounds_.GetTop(), 12, 20));
  EXPECT_TRUE(current->origins_.empty());
  EXPECT_EQ(previous->bounds_count_, 1);
}

TEST(MarkdownLayoutTreeBuilderTest, ScrollKeepsTruncationBoundsInSyncWithDraw) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownParserDiscount parser;
  auto layout = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("甲乙\n\n丙"), TruncationViewStyle(), context.get());
  layout->GetRoot()->scroll_x_ = true;
  layout->GetRoot()->box_style_.min_width_ = 180;
  layout->Layout({100, 200, 1, context.get()});
  auto tree = layout->BuildRenderTree();
  ASSERT_EQ(loader.objects_.size(), 1u);
  const auto view = loader.objects_.front();
  tree->UpdateTruncationBounds();
  auto bounds = view->bounds_;
  ASSERT_FALSE(bounds.IsEmpty());
  ASSERT_TRUE(tree->GetRoot()->SetScrollXOffset(-10));
  bounds.Offset(-10, 0);
  EXPECT_EQ(view->bounds_, bounds);
  EXPECT_EQ(view->bounds_count_, 2);
  tree->UpdateDrawableBounds();
  EXPECT_EQ(view->bounds_, bounds);
  EXPECT_EQ(view->bounds_count_, 3);
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree->Draw(&canvas, context.get());
  canvas.EndPaint();
  EXPECT_EQ(view->bounds_, bounds);
  tree->UpdateTruncationBounds(1);
  EXPECT_TRUE(view->bounds_.IsEmpty());
  const auto hidden_count = view->bounds_count_;
  ASSERT_TRUE(tree->GetRoot()->SetScrollXOffset(-20));
  EXPECT_TRUE(view->bounds_.IsEmpty());
  EXPECT_EQ(view->bounds_count_, hidden_count);
  tree->UpdateTruncationBounds();
  bounds.Offset(-10, 0);
  EXPECT_EQ(view->bounds_, bounds);
}

TEST(MarkdownLayoutTreeBuilderTest, ScrollUpdatesImageAndFormulaBounds) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->scroll_x_ = true;
  root->box_style_.min_width_ = 400;
  auto* p = layout.AppendChild<LayoutParagraph>(root);
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, p, LayoutPlaceholder::Image{"plain"});
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, p,
      LayoutPlaceholder::Image{
          "pic", -1, -1,
          LayoutPlaceholder::ImageCaption{
              "caption", {}, MarkdownCaptionPosition::kTop}});
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, p, LayoutPlaceholder::Formula{"x+1"});
  layout.Layout({300, 200, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  const PointF origin{12, 13};
  ASSERT_EQ(loader.objects_.size(), 3u);
  auto check_bounds = [&](float offset) {
    for (const auto& object : loader.objects_) {
      ASSERT_EQ(object->origins_.size(), 1u);
      const auto pos = object->origins_.front() - origin;
      EXPECT_EQ(object->bounds_, RectF(pos.x_ + offset, pos.y_, 12, 20));
    }
  };
  tree->UpdateDrawableBounds();
  layout.Align(origin);
  check_bounds(0);
  for (float offset : {-30.f, -10.f, 0.f}) {
    ASSERT_TRUE(tree->GetRoot()->SetScrollXOffset(offset));
    check_bounds(offset);
  }
}

std::unique_ptr<MarkdownRenderTree> RenderSlice(MarkdownDomNode* root,
                                                const std::string& source,
                                                MarkdownContext* context,
                                                Range range) {
  auto layout =
      MarkdownLayoutTreeBuilder::Build(root, MakeStyle(), context, range);
  layout->Layout({500, 1000, -1, context});
  return layout->BuildRenderTree(source);
}

TEST(MarkdownLayoutTreeBuilderTest, SourceSliceKeepsStylesAndSourceOffsets) {
  auto context = CreateTestMarkdownSharedContext();
  const std::string source = "前**甲😀乙**[丙丁](url)后";
  MarkdownParserDiscount parser;
  auto* root = parser.Parse(source);
  auto layout = MarkdownLayoutTreeBuilder::Build(root, MakeStyle(),
                                                 context.get(), {4, 10});
  const auto* paragraph = layout->GetRoot()->GetFirstChild();
  ASSERT_NE(paragraph, nullptr);
  const auto* first =
      static_cast<const LayoutText*>(paragraph->GetFirstChild());
  ASSERT_NE(first, nullptr);
  EXPECT_TRUE(first->style_.GetBold());
  EXPECT_EQ(first->GetSourceRange().start_, 4);
  EXPECT_EQ(first->GetSourceRange().end_, 6);
  layout->Layout({500, 1000, -1, context.get()});
  auto render = layout->BuildRenderTree(source);
  EXPECT_EQ(render->GetSourceContent(), source);
  EXPECT_EQ(render->GetText({0, 3}), "😀乙丙\n");
  ASSERT_EQ(render->GetLinks().size(), 1u);
  const auto& link = render->GetLinks().front();
  EXPECT_EQ(link.url_, "url");
  EXPECT_EQ(link.GetContent(), "丙");
  EXPECT_EQ(link.range_.start_, 2);
  EXPECT_EQ(link.range_.end_, 3);
  const auto mapped = render->CharRangeToSourceRange({0, 3});
  EXPECT_EQ(mapped.start_, 4);
  EXPECT_EQ(mapped.end_, 10);
  const auto chars = render->SourceRangeToCharRange({4, 10});
  EXPECT_EQ(chars.start_, 0);
  EXPECT_EQ(chars.end_, 3);

  // Delimiters alone, empty ranges and ranges beyond the end add no blocks.
  for (Range range : {Range{6, 9}, Range{4, 4}, Range{18, 30}}) {
    auto empty = MarkdownLayoutTreeBuilder::Build(root, MakeStyle(),
                                                  context.get(), range);
    EXPECT_EQ(empty->GetRoot()->GetFirstChild(), nullptr);
  }
  auto full =
      MarkdownLayoutTreeBuilder::Build(root, MakeStyle(), context.get());
  full->Layout({500, 1000, -1, context.get()});
  EXPECT_EQ(full->BuildRenderTree(source)->GetText({0, 7}), "前甲😀乙丙丁后\n");
}

TEST(MarkdownLayoutTreeBuilderTest, SourceSliceHandlesPlainTextAndQuotedCode) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownParserDiscount plain(SourceType::kPlainText);
  const std::string text = "前😀\n甲乙\n\n丙";
  auto render = RenderSlice(plain.Parse(text), text, context.get(), {1, 5});
  EXPECT_EQ(render->GetText({0, 4}), "😀\n甲乙\n");
  EXPECT_EQ(render->CharRangeToSourceRange({0, 4}).start_, 1);
  EXPECT_EQ(render->CharRangeToSourceRange({0, 4}).end_, 5);
  const std::string line = "前😀甲乙后";
  render = RenderSlice(plain.Parse(line), line, context.get(), {1, 3});
  EXPECT_EQ(render->GetText({0, 2}), "😀甲\n");

  MarkdownParserDiscount parser;
  const std::string code = "> ```cpp\n> **x**\n> \n> y\n> ```";
  auto* root = parser.Parse(code);
  render = RenderSlice(root, code, context.get(), {13, 23});
  EXPECT_EQ(render->GetText({0, 6}), "x**\n\ny\n");
  EXPECT_EQ(render->CharRangeToSourceRange({5, 6}).start_, 22);
  render = RenderSlice(root, code, context.get(), {13, 16});
  EXPECT_EQ(render->GetRoot()->GetCharRange().end_, 3);
  EXPECT_EQ(render->CharRangeToSourceRange({0, 3}).end_, 16);
}

TEST(MarkdownLayoutTreeBuilderTest, SourceSliceKeepsWholeEntitiesAndImages) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownParserDiscount parser;
  const std::string source = "前&amp;![图](pic)尾";
  auto* root = parser.Parse(source);
  auto render = RenderSlice(root, source, context.get(), {3, 8});
  EXPECT_EQ(render->GetText({0, 2}), "&图\n");
  ASSERT_EQ(render->GetImages().size(), 1u);
  EXPECT_EQ(render->GetImages().front().char_index_, 1);
  EXPECT_EQ(render->CharRangeToSourceRange({0, 1}).start_, 1);
  EXPECT_EQ(render->CharRangeToSourceRange({1, 2}).end_, 15);
  render = RenderSlice(root, source, context.get(), {1, 6});
  EXPECT_EQ(render->GetText({0, 1}), "&\n");
  EXPECT_TRUE(render->GetImages().empty());
}

TEST(MarkdownLayoutTreeBuilderTest, SourceSliceSelectsTablesByStart) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownParserDiscount parser;
  const std::string source = "前\n\n|甲|乙|\n|-|-|\n|丙|丁|\n\n后";
  auto* root = parser.Parse(source);
  auto table = RenderSlice(root, source, context.get(), {3, 4});
  EXPECT_EQ(table->GetText({0, 4}), "甲 乙\n丙 丁\n");
  auto empty = MarkdownLayoutTreeBuilder::Build(root, MakeStyle(),
                                                context.get(), {4, 8});
  EXPECT_EQ(empty->GetRoot()->GetFirstChild(), nullptr);
}

TEST(MarkdownLayoutTreeBuilderTest, SourceSliceSelectsSeparatorByStart) {
  MarkdownParserDiscount parser;
  auto* root = parser.Parse("前\n\n---\n\n后");
  auto layout =
      MarkdownLayoutTreeBuilder::Build(root, MakeStyle(), nullptr, {3, 4});
  auto* split = layout->GetRoot()->GetFirstChild();
  ASSERT_NE(split, nullptr);
  EXPECT_EQ(split->GetType(), LayoutNodeType::kSplit);
  EXPECT_EQ(split->GetNext(), nullptr);
  layout = MarkdownLayoutTreeBuilder::Build(root, MakeStyle(), nullptr, {4, 6});
  EXPECT_EQ(layout->GetRoot()->GetFirstChild(), nullptr);
}

TEST(MarkdownLayoutTreeBuilderTest, SourceSliceKeepsListNumbersAndIndent) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownParserDiscount parser;
  const std::string source = "3. 甲乙\n4. 丙丁\n5. 戊己";
  auto* root = parser.Parse(source);
  auto items = RenderSlice(root, source, context.get(), {6, 17});
  EXPECT_EQ(items->GetText({0, 4}), "4. 丙丁\n5. 戊己\n");
  auto inside = RenderSlice(root, source, context.get(), {10, 17});
  EXPECT_EQ(inside->GetText({0, 3}), "丁\n5. 戊己\n");
  EXPECT_EQ(inside->GetTextBoundingRect({0, 1}).GetLeft(),
            items->GetTextBoundingRect({0, 1}).GetLeft());

  // Only the width of the hidden marker contributes to the layout.
  auto style = MakeStyle();
  style.ordered_list_number_.block_.margin_top_ = 100;
  auto layout =
      MarkdownLayoutTreeBuilder::Build(root, style, context.get(), {10, 11});
  layout->Layout({500, 80, -1, context.get()});
  EXPECT_EQ(layout->BuildRenderTree(source)->GetText({0, 1}), "丁\n");
}

TEST(MarkdownLayoutTreeBuilderTest, SourceSliceNumbersVisitedReplacements) {
  MarkdownDomNode root(Type::kSource);
  MarkdownDomNode paragraph(Type::kParagraph);
  MarkdownDomImage image;
  image.SetSourceRange({0, 9});
  MarkdownDomRawText alt(Type::kRawText);
  alt.SetText("图");
  alt.SetSourceRange({2, 3});
  image.AppendChild(&alt);
  MarkdownDomPlaceHolder replacement;
  replacement.SetSourceRange({9, 10});
  root.AppendChild(&paragraph);
  paragraph.AppendChild(&image);
  paragraph.AppendChild(&replacement);
  auto tree =
      MarkdownLayoutTreeBuilder::Build(&root, MakeStyle(), nullptr, {9, 10});
  const auto* p = tree->GetRoot()->GetFirstChild();
  ASSERT_NE(p, nullptr);
  const auto* run = static_cast<const LayoutPlaceholder*>(p->GetFirstChild());
  ASSERT_NE(run, nullptr);
  EXPECT_EQ(std::get<LayoutPlaceholder::Replacement>(run->payload_).node_id_,
            3);
}

TEST(MarkdownLayoutTreeBuilderTest, SourceSliceDropsEmptyScopesAndBlocks) {
  auto style = MakeStyle();
  style.inline_code_.block_.padding_left_ = 2;
  style.inline_code_.block_.padding_right_ = 3;
  MarkdownParserDiscount parser;
  auto* root = parser.Parse("> - **`甲`**\n\n乙");
  auto empty = MarkdownLayoutTreeBuilder::Build(root, style, nullptr, {4, 7});
  EXPECT_EQ(empty->GetNodeCount(), 1u);
  EXPECT_EQ(empty->GetRoot()->GetChildCount(), 0);

  auto tail = MarkdownLayoutTreeBuilder::Build(root, style, nullptr, {8, 14});
  ASSERT_EQ(tail->GetNodeCount(), 3u);
  auto* paragraph = tail->GetRoot()->GetFirstChild();
  ASSERT_NE(paragraph, nullptr);
  EXPECT_EQ(paragraph->GetIndexInParent(), 0);
  EXPECT_EQ(paragraph->GetId(), 1u);
  EXPECT_EQ(static_cast<const LayoutText*>(paragraph->GetFirstChild())->text_,
            "乙");

  root = parser.Parse("甲`乙`丙");
  auto prefix = MarkdownLayoutTreeBuilder::Build(root, style, nullptr, {0, 2});
  ASSERT_EQ(prefix->GetNodeCount(), 3u);
  EXPECT_EQ(static_cast<const LayoutText*>(prefix->GetNode(2))->text_, "甲");
}

TEST(MarkdownLayoutTreeBuilderTest, UpdatesDrawableBoundsBeforeAlignOrDraw) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->box_style_.margin_ = {4, 7, 0, 3};
  root->box_style_.padding_ = {5, 24, 0, 16};
  auto* p = layout.AppendChild<LayoutParagraph>(root);
  p->box_style_.padding_.left_ = 3;
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, p, LayoutPlaceholder::InlineView{"badge"});
  auto* card = layout.AppendChild<LayoutParagraph>(root);
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, card, LayoutPlaceholder::InlineView{"card", true});
  auto* replacement = layout.AppendChild<LayoutParagraph>(root);
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, replacement, LayoutPlaceholder::Replacement{nullptr, 17, true});
  layout.Layout({300, 500, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  ASSERT_EQ(loader.objects_.size(), 3u);
  tree->UpdateDrawableBounds();
  const auto& badge = loader.objects_[0];
  const auto& view = loader.objects_[1];
  EXPECT_EQ(badge->bounds_.GetLeft(), 22);
  EXPECT_EQ(view->bounds_.GetLeft(), 0);
  EXPECT_EQ(view->bounds_.GetWidth(), 300);
  for (const auto& object : loader.objects_) {
    EXPECT_TRUE(object->origins_.empty());
    EXPECT_EQ(object->bounds_count_, 1);
  }

  const PointF host{37, 51};
  layout.Align(host);
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), 1);
  canvas.EndPaint();
  for (const auto& object : loader.objects_) {
    ASSERT_EQ(object->origins_.size(), 1u);
    const auto pos = object->origins_.front() - host;
    EXPECT_EQ(object->bounds_, RectF(pos.x_, pos.y_, object->GetAdvance(), 20));
    EXPECT_EQ(object->bounds_count_, 1);
  }
}

TEST(MarkdownLayoutTreeBuilderTest, UpdatesTruncationAndCursorWithoutDrawing) {
  AligningLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto style = TruncationViewStyle();
  style.typewriter_cursor_.typewriter_cursor_ = {"cursor",
                                                 MarkdownVerticalAlign::kTop};
  MarkdownParserDiscount parser;
  auto layout = MarkdownLayoutTreeBuilder::Build(parser.Parse("甲乙\n\n丙"),
                                                 style, context.get());
  layout->Layout({100, 200, 1, context.get()});
  auto tree = layout->BuildRenderTree();
  ASSERT_EQ(loader.objects_.size(), 2u);
  const auto& more = loader.objects_[0];
  const auto& cursor = loader.objects_[1];
  ASSERT_EQ(more->src_, "more");
  ASSERT_EQ(cursor->src_, "cursor");
  tree->UpdateDrawableBounds();
  const auto full = more->bounds_;
  EXPECT_FALSE(full.IsEmpty());
  EXPECT_TRUE(cursor->bounds_.IsEmpty());
  const auto frame = tree->PrepareTypewriterFrame(context.get(), 1, false);
  ASSERT_EQ(frame.cursor_, cursor);
  tree->UpdateDrawableBounds(frame);
  EXPECT_EQ(cursor->bounds_, frame.cursor_rect_);
  EXPECT_TRUE(more->bounds_.IsEmpty());
  tree->UpdateDrawableBounds(1);
  EXPECT_TRUE(cursor->bounds_.IsEmpty());
  EXPECT_TRUE(more->bounds_.IsEmpty());
  tree->UpdateDrawableBounds();
  EXPECT_EQ(more->bounds_, full);
  EXPECT_EQ(more->bounds_count_, 4);
  EXPECT_EQ(cursor->bounds_count_, 4);
}

}  // namespace
}  // namespace serval::markdown::testing
