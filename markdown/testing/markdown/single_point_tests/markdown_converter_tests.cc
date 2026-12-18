// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/element/markdown_document.h"
#include "markdown/element/markdown_paragraph.h"
#include "markdown/element/markdown_run_delegates.h"
#include "markdown/element/markdown_table.h"
#include "markdown/layout/markdown_layout.h"
#include "markdown/parser/impl/markdown_parser_impl.h"
#include "markdown/parser/markdown_dom_node.h"
#include "markdown/parser/markdown_parser.h"
#include "markdown/style/markdown_style_initializer.h"
#include "markdown/style/markdown_style_reader.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"

namespace serval::markdown::testing {
namespace {
textra_horizontal_alignment_t TestAlignment(
    const MarkdownTextParagraph* paragraph) {
  textra_horizontal_alignment_t value = TEXTRA_HORIZONTAL_ALIGNMENT_START;
  EXPECT_EQ(textra_paragraph_style_get_horizontal_alignment(paragraph->style(),
                                                            &value),
            TEXTRA_STATUS_OK);
  return value;
}
float TestDefaultTextSize(const MarkdownTextParagraph* paragraph) {
  serval::text::Style style;
  EXPECT_EQ(
      serval::text::CreateHandle(
          style, textra_paragraph_style_get_default_style, paragraph->style()),
      TEXTRA_STATUS_OK);
  return MarkdownTextSize(style.get());
}
float TestHangingIndent(const MarkdownTextParagraph* paragraph) {
  float value = 0;
  EXPECT_EQ(
      textra_paragraph_style_get_hanging_indent(paragraph->style(), &value),
      TEXTRA_STATUS_OK);
  return value;
}
}  // namespace

namespace {

class TestMarkdownParserImpl final : public MarkdownParserImpl {
 public:
  using MarkdownParserImpl::ConvertDomTree;
};

class RecordingResourceLoader final : public MockMarkdownResourceLoader {
 public:
  MarkdownReplacementView LoadReplacementView(void* ud, int32_t id,
                                              float max_width,
                                              float max_height) override {
    replacement_data_.emplace_back(ud);
    replacement_ids_.emplace_back(id);
    replacement_max_widths_.emplace_back(max_width);
    return {
        .view_ = std::make_shared<MockImage>("replacement", 10, 10, max_width,
                                             max_height, 0),
        .alt_text_ = "replacement",
    };
  }

  std::vector<void*> replacement_data_;
  std::vector<int32_t> replacement_ids_;
  std::vector<float> replacement_max_widths_;
};

class RecordingImageResourceLoader final : public MockMarkdownResourceLoader {
 public:
  std::shared_ptr<MarkdownDrawable> LoadImage(const char* src,
                                              float desire_width,
                                              float desire_height,
                                              float max_width, float max_height,
                                              float radius) override {
    desire_width_ = desire_width;
    desire_height_ = desire_height;
    return MockMarkdownResourceLoader::LoadImage(
        src, desire_width, desire_height, max_width, max_height, radius);
  }

  float desire_width_{0};
  float desire_height_{0};
};

class RecordingMeasureDrawable final : public MarkdownDrawable {
 public:
  explicit RecordingMeasureDrawable(SizeF size) : size_(size) {}

  void Draw(MarkdownCanvas* canvas, float x, float y) override {}

  MeasureSpec last_spec_{};

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override {
    last_spec_ = spec;
    return {.width_ = size_.width_,
            .height_ = size_.height_,
            .baseline_ = size_.height_};
  }

 private:
  SizeF size_;
};

MarkdownStyle MakeMarkdownStyle() {
  MarkdownStyle style{};
  MarkdownStyleInitializer::InitialNormalTextStyle(&style);
  MarkdownStyleInitializer::InitialOtherStyleByNormalTextStyle(&style);
  MarkdownStyleInitializer::InitialBoldStyle(&style);
  MarkdownStyleInitializer::InitialItalicStyle(&style);
  return style;
}

std::unique_ptr<MarkdownDocument> MakeDocument(MarkdownResourceLoader* loader) {
  auto document = std::make_unique<MarkdownDocument>(
      CreateTestMarkdownSharedContext(), loader);
  document->SetMaxSize(400, 400);
  document->SetStyle(MakeMarkdownStyle());
  return document;
}

void AppendText(MarkdownDomNode* parent, MarkdownDomRawText* text,
                const char* content) {
  text->SetText(content);
  parent->AppendChild(text);
}

TEST(MarkdownConverterTest, MissingHostFontKeepsNumericWeight) {
  class Loader : public MockMarkdownResourceLoader {
   public:
    serval::text::FontDescriptor LoadFont(const char*,
                                          MarkdownFontWeight) override {
      return nullptr;
    }
  } loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.normal_text_.base_.font_weight_ = MarkdownFontWeight::k600;
  document->SetStyle(style);
  document->SetMarkdownContent("sample");
  MarkdownParserImpl::ParseMarkdown("", document.get());
  ASSERT_EQ(document->GetParagraphs().size(), 1u);
  const auto* element = static_cast<const MarkdownParagraphElement*>(
      document->GetParagraphs().front().get());
  serval::text::Style text_style;
  ASSERT_EQ(serval::text::CreateHandle(text_style,
                                       textra_paragraph_style_get_default_style,
                                       element->GetParagraph()->style()),
            TEXTRA_STATUS_OK);
  serval::text::FontDescriptor descriptor;
  ASSERT_EQ(serval::text::CreateHandle(
                descriptor, textra_style_get_font_descriptor, text_style.get()),
            TEXTRA_STATUS_OK);
  textra_font_style_t font_style{};
  ASSERT_EQ(
      textra_font_descriptor_get_font_style(descriptor.get(), &font_style),
      TEXTRA_STATUS_OK);
  EXPECT_EQ(font_style.weight, 600);
}

TEST(MarkdownConverterTest, SurrogateEntityDoesNotDropFollowingParagraph) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  document->SetMarkdownContent("before &#xD800; after &#57343;\n\ntail");
  MarkdownParserImpl::ParseMarkdown("", document.get());

  MarkdownLayout layout(document.get());
  layout.Layout(300, 400, -1);
  ASSERT_EQ(document->GetPage()->GetRegionCount(), 2u);
  const auto* first = static_cast<const MarkdownParagraphElement*>(
      document->GetParagraphs().front().get());
  auto* paragraph = first->GetParagraph();
  EXPECT_EQ(paragraph->Text(0, paragraph->CharCount()),
            "before \xef\xbf\xbd after \xef\xbf\xbd");
  EXPECT_EQ(document->GetContentByCharPos(0, 100),
            "before \uFFFD after \uFFFD\ntail\n");
}

TEST(MarkdownConverterTest, NegativeInlineCodeMarginsDoNotDropParagraphs) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.inline_code_.block_.margin_left_ = -2;
  style.inline_code_.block_.margin_right_ = -2;
  style.inline_code_.block_.padding_left_ = 0;
  style.inline_code_.block_.padding_right_ = 0;
  style.inline_code_.border_.border_width_ = 0;
  document->SetStyle(style);
  document->SetMarkdownContent("prefix `code` suffix\n\ntail");
  MarkdownParserImpl::ParseMarkdown("", document.get());

  MarkdownLayout layout(document.get());
  layout.Layout(300, 400, -1);
  EXPECT_EQ(document->GetPage()->GetRegionCount(), 2u);
}

TEST(MarkdownConverterTest, DecoratesDomLinkWithInheritedTextSize) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.normal_text_.base_.font_size_ = 18;
  style.link_.decoration_.text_decoration_line_ =
      MarkdownTextDecorationLine::kUnderline;
  style.link_.decoration_.text_decoration_style_ =
      MarkdownTextDecorationStyle::kSolid;
  document->SetStyle(style);

  MarkdownDomNode root(MarkdownDomType::kSource);
  MarkdownDomNode paragraph(MarkdownDomType::kParagraph);
  MarkdownDomLink link;
  link.SetUrl("url");
  MarkdownDomRawText text(MarkdownDomType::kRawText);
  AppendText(&link, &text, "label");
  paragraph.AppendChild(&link);
  root.AppendChild(&paragraph);
  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);
  ASSERT_EQ(document->GetParagraphs().size(), 1u);

  const auto* element = static_cast<const MarkdownParagraphElement*>(
      document->GetParagraphs().front().get());
  serval::text::Style queried;
  ASSERT_EQ(serval::text::CreateHandle(queried, textra_paragraph_query_style,
                                       element->GetParagraph()->get(), 0),
            TEXTRA_STATUS_OK);
  textra_decoration_t decoration = TEXTRA_DECORATION_NONE;
  EXPECT_EQ(textra_style_get_decoration_type(queried.get(), &decoration),
            TEXTRA_STATUS_OK);
  EXPECT_EQ(decoration, TEXTRA_DECORATION_UNDERLINE);
}

TEST(MarkdownConverterTest, AppliesRangeColorWhenTextSizeIsAlsoSpecified) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  document->SetMarkdownContent("label");
  MarkdownParserImpl::ParseMarkdown("", document.get());
  ASSERT_EQ(document->GetParagraphs().size(), 1u);

  const auto* element = static_cast<const MarkdownParagraphElement*>(
      document->GetParagraphs().front().get());
  auto style = document->GetStyle().normal_text_.base_;
  style.font_size_ = 24;
  style.color_ = 0xff112233;
  document->ApplyStyleInRange(style, Range{0, 5});

  serval::text::Style queried;
  ASSERT_EQ(serval::text::CreateHandle(queried, textra_paragraph_query_style,
                                       element->GetParagraph()->get(), 0),
            TEXTRA_STATUS_OK);
  EXPECT_EQ(MarkdownTextColor(queried.get()), 0xff112233u);
  EXPECT_NE(MarkdownTextSize(queried.get()), 24.f);
}

TEST(MarkdownConverterTest, ConvertsLogicalTextAlignments) {
  const auto convert = [](MarkdownTextAlign alignment) {
    MockMarkdownResourceLoader loader;
    auto document = MakeDocument(&loader);
    auto style = document->GetStyle();
    style.normal_text_.base_.text_align_ = alignment;
    document->SetStyle(style);

    MarkdownDomNode root(MarkdownDomType::kSource);
    MarkdownDomNode paragraph(MarkdownDomType::kParagraph);
    MarkdownDomRawText text(MarkdownDomType::kRawText);
    AppendText(&paragraph, &text, "text");
    root.AppendChild(&paragraph);
    TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

    auto* paragraph_element = static_cast<MarkdownParagraphElement*>(
        document->GetParagraphs().front().get());
    return TestAlignment(paragraph_element->GetParagraph());
  };

  EXPECT_EQ(convert(MarkdownTextAlign::kStart),
            TEXTRA_HORIZONTAL_ALIGNMENT_START);
  EXPECT_EQ(convert(MarkdownTextAlign::kEnd), TEXTRA_HORIZONTAL_ALIGNMENT_END);
}

TEST(MarkdownInlineViewWrapperTest, ReplacementUsesCenterAlignment) {
  auto view = std::make_shared<RecordingMeasureDrawable>(SizeF{10, 10});
  MarkdownInlineViewWrapper wrapper(view, 20);

  const auto result = wrapper.Measure({.width_ = 120, .height_ = 80});

  EXPECT_FLOAT_EQ(result.width_, 10);
  EXPECT_FLOAT_EQ(result.height_, 10);
  EXPECT_FLOAT_EQ(result.baseline_, 11.8f);
  EXPECT_FLOAT_EQ(view->last_spec_.width_, 120);
  EXPECT_FLOAT_EQ(view->last_spec_.height_, 80);
}

TEST(MarkdownParagraphElementTest,
     MeasuresShapeAndGhostRunsWithTheLayoutWidth) {
  auto document = MakeDocument(nullptr);
  auto element = std::make_shared<MarkdownParagraphElement>();
  element->SetParagraph(std::make_unique<MarkdownTextParagraph>());
  auto block = element->GetBlockStyle();
  block.padding_left_ = 10;
  block.margin_right_ = 20;
  element->SetBlockStyle(block);
  auto shape = std::make_shared<RecordingMeasureDrawable>(SizeF{15, 20});
  auto ghost = std::make_shared<RecordingMeasureDrawable>(SizeF{10, 15});
  element->AddShapeRun(nullptr, shape);
  element->AddGhostShapeRun(nullptr, ghost);
  element->SetCharCount(element->GetParagraph()->CharCount());
  document->AddParagraph(element);
  EXPECT_FLOAT_EQ(shape->GetAdvance(), 0);
  EXPECT_FLOAT_EQ(ghost->GetAdvance(), 0);

  MarkdownLayout layout(document.get());
  for (float width : {200.f, 120.f}) {
    layout.Layout(width, 400, -1);
    EXPECT_FLOAT_EQ(shape->last_spec_.width_, width - 30);
    EXPECT_FLOAT_EQ(ghost->last_spec_.width_, width - 30);
    shape->Layout();
    EXPECT_FLOAT_EQ(shape->last_spec_.width_, width - 30);
    EXPECT_FLOAT_EQ(shape->GetAdvance(), 15);
    EXPECT_FLOAT_EQ(ghost->GetAdvance(), 10);
  }
}

TEST(MarkdownParagraphElementTest,
     RemeasuresCellDelegateAtTheFinalColumnWidth) {
  class Loader : public MockMarkdownResourceLoader {
   public:
    std::shared_ptr<MarkdownDrawable> LoadInlineView(const char*, float width,
                                                     float) override {
      load_widths.push_back(width);
      return view;
    }
    std::vector<float> load_widths;
    std::shared_ptr<RecordingMeasureDrawable> view =
        std::make_shared<RecordingMeasureDrawable>(SizeF{20, 10});
  } loader;

  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.table_.border_.border_width_ = 0;
  style.table_cell_.block_.max_width_ = 150;
  document->SetStyle(style);
  document->SetMarkdownContent(
      "| A | B |\n| --- | --- |\n| ![](inlineview://v) | B |");
  MarkdownParserImpl::ParseMarkdown("", document.get());
  EXPECT_TRUE(loader.load_widths.empty());
  MarkdownLayout layout(document.get());
  layout.Layout(300, 400, -1);
  ASSERT_EQ(loader.load_widths, (std::vector<float>{150}));
  EXPECT_FLOAT_EQ(loader.view->last_spec_.width_, 20);
  ASSERT_EQ(document->GetInlineViews().size(), 1u);
}

TEST(MarkdownRefDelegateTest, MeasuresItsChildUsingTheRetainedContext) {
  auto document = MakeDocument(nullptr);
  auto paragraph = std::make_shared<MarkdownParagraphElement>();
  paragraph->SetParagraph(std::make_unique<MarkdownTextParagraph>());
  auto child = std::make_shared<RecordingMeasureDrawable>(SizeF{15, 20});
  paragraph->AddShapeRun(nullptr, child);
  auto style = document->GetStyle().ref_;
  style.block_.margin_left_ = 2;
  style.block_.margin_right_ = 3;
  MarkdownRefDelegate ref(document->GetContext(), std::move(paragraph), style,
                          16);
  document.reset();

  for (float width : {120.f, 5.f, 80.f}) {
    const auto size = ref.Measure(
        {.width_ = width, .width_mode_ = TEXTRA_LAYOUT_MODE_AT_MOST});
    EXPECT_FLOAT_EQ(child->last_spec_.width_, width - 5);
    if (width == 5) {
      EXPECT_FLOAT_EQ(size.width_, 0);
      EXPECT_FLOAT_EQ(size.height_, 0);
      EXPECT_FLOAT_EQ(size.baseline_, 0);
      continue;
    }
    EXPECT_GT(size.height_, 0);
  }
}

TEST(MarkdownConverterTest, UsesPerCellHeaderAndAlignmentMetadata) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.table_header_.align_.vertical_align_ = MarkdownVerticalAlign::kTop;
  style.table_cell_.align_.vertical_align_ = MarkdownVerticalAlign::kBottom;
  style.table_header_.base_.font_size_ = 31;
  style.table_cell_.base_.font_size_ = 17;
  document->SetStyle(style);

  MarkdownDomNode root(MarkdownDomType::kSource);
  MarkdownDomTable table;
  table.SetAligns({MarkdownTextAlign::kStart, MarkdownTextAlign::kEnd,
                   MarkdownTextAlign::kJustify});
  MarkdownDomNode first_row(MarkdownDomType::kTableRow);
  MarkdownDomTableCell first_cell;
  MarkdownDomTableCell first_end_cell;
  MarkdownDomTableCell first_justify_cell;
  MarkdownDomRawText first_text(MarkdownDomType::kRawText);
  MarkdownDomRawText first_end_text(MarkdownDomType::kRawText);
  MarkdownDomRawText first_justify_text(MarkdownDomType::kRawText);
  first_cell.SetHeader(false);
  first_cell.SetAlign(MarkdownTextAlign::kRight);
  AppendText(&first_cell, &first_text, "body");
  first_end_cell.SetHeader(false);
  AppendText(&first_end_cell, &first_end_text, "body end");
  first_justify_cell.SetHeader(false);
  AppendText(&first_justify_cell, &first_justify_text, "body justify");
  first_row.AppendChild(&first_cell);
  first_row.AppendChild(&first_end_cell);
  first_row.AppendChild(&first_justify_cell);

  MarkdownDomNode second_row(MarkdownDomType::kTableRow);
  MarkdownDomTableCell second_cell;
  MarkdownDomTableCell second_start_cell;
  MarkdownDomRawText second_text(MarkdownDomType::kRawText);
  MarkdownDomRawText second_start_text(MarkdownDomType::kRawText);
  second_cell.SetHeader(true);
  second_cell.SetAlign(MarkdownTextAlign::kCenter);
  AppendText(&second_cell, &second_text, "header");
  second_start_cell.SetHeader(true);
  second_start_cell.SetAlign(MarkdownTextAlign::kStart);
  AppendText(&second_start_cell, &second_start_text, "header start");
  second_row.AppendChild(&second_cell);
  second_row.AppendChild(&second_start_cell);

  table.AppendChild(&first_row);
  table.AppendChild(&second_row);
  root.AppendChild(&table);

  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

  const auto& elements = document->GetParagraphs();
  ASSERT_EQ(elements.size(), 1u);
  ASSERT_EQ(elements[0]->GetType(), MarkdownElementType::kTable);
  const auto* converted_table =
      static_cast<MarkdownTableElement*>(elements[0].get())->GetTable();
  ASSERT_NE(converted_table, nullptr);
  ASSERT_EQ(converted_table->GetRowCount(), 2);
  ASSERT_EQ(converted_table->GetColumnCount(), 3);

  const auto& body_cell = converted_table->GetCell(0, 0);
  EXPECT_EQ(body_cell.alignment_, TEXTRA_HORIZONTAL_ALIGNMENT_RIGHT);
  EXPECT_EQ(body_cell.vertical_alignment_, MarkdownVerticalAlign::kBottom);
  EXPECT_FLOAT_EQ(TestDefaultTextSize(body_cell.GetParagraph()), 17);

  const auto& header_cell = converted_table->GetCell(1, 0);
  EXPECT_EQ(header_cell.alignment_, TEXTRA_HORIZONTAL_ALIGNMENT_CENTER);
  EXPECT_EQ(header_cell.vertical_alignment_, MarkdownVerticalAlign::kTop);
  EXPECT_FLOAT_EQ(TestDefaultTextSize(header_cell.GetParagraph()), 31);

  EXPECT_EQ(converted_table->GetCell(0, 1).alignment_,
            TEXTRA_HORIZONTAL_ALIGNMENT_END);
  EXPECT_EQ(converted_table->GetCell(1, 1).alignment_,
            TEXTRA_HORIZONTAL_ALIGNMENT_START);
  EXPECT_EQ(converted_table->GetCell(0, 2).alignment_,
            TEXTRA_HORIZONTAL_ALIGNMENT_JUSTIFY);
  const auto& last = converted_table->GetCell(1, 1);
  EXPECT_EQ(converted_table->GetCell(1, 2).char_start_,
            last.char_start_ + last.char_count_);

  for (const auto& position :
       {std::pair{0, 0}, std::pair{0, 1}, std::pair{0, 2}, std::pair{1, 0},
        std::pair{1, 1}}) {
    const auto& cell =
        converted_table->GetCell(position.first, position.second);
    EXPECT_EQ(TestAlignment(cell.GetParagraph()), cell.alignment_);
  }
}

TEST(MarkdownConverterTest, AlignsTableHeaderAndBodyText) {
  const std::pair<MarkdownTextAlign, float> alignments[] = {
      {MarkdownTextAlign::kUndefined, 0},
      {MarkdownTextAlign::kLeft, 0},
      {MarkdownTextAlign::kCenter, 0.5f},
      {MarkdownTextAlign::kRight, 1},
  };
  for (const auto& [alignment, offset_ratio] : alignments) {
    for (float width : {200.0f, 60.0f}) {
      SCOPED_TRACE(static_cast<int>(alignment));
      SCOPED_TRACE(width);
      MockMarkdownResourceLoader loader;
      auto document = MakeDocument(&loader);
      document->SetMaxSize(width, 400);
      auto style = document->GetStyle();
      style.table_.block_.min_width_ = width;
      document->SetStyle(style);

      MarkdownDomNode root(MarkdownDomType::kSource);
      MarkdownDomTable table;
      table.SetAligns({alignment});
      MarkdownDomNode header_row(MarkdownDomType::kTableRow);
      MarkdownDomNode body_row(MarkdownDomType::kTableRow);
      MarkdownDomTableCell header_cell;
      MarkdownDomTableCell body_cell;
      MarkdownDomRawText header_text(MarkdownDomType::kRawText);
      MarkdownDomRawText body_text(MarkdownDomType::kRawText);
      header_cell.SetHeader(true);
      AppendText(&header_cell, &header_text, "HEADER");
      AppendText(&body_cell, &body_text, "X");
      header_row.AppendChild(&header_cell);
      body_row.AppendChild(&body_cell);
      table.AppendChild(&header_row);
      table.AppendChild(&body_row);
      root.AppendChild(&table);

      TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);
      MarkdownLayout layout(document.get());
      layout.Layout(width, 400, -1);

      auto page = document->GetPage();
      ASSERT_EQ(page->GetRegionCount(), 1u);
      const auto* table_region =
          static_cast<MarkdownPageTableRegion*>(page->GetRegion(0));
      ASSERT_NE(table_region->table_, nullptr);
      for (int row = 0; row < 2; ++row) {
        const auto& cell = table_region->table_->GetCell(row, 0);
        ASSERT_NE(cell.region_, nullptr);
        EXPECT_EQ(cell.region_->LineCount() > 1, row == 0 && width == 60);
        for (uint32_t line_index = 0; line_index < cell.region_->LineCount();
             ++line_index) {
          const auto line = cell.region_->Line(line_index);
          const float available_space =
              cell.region_->Width() - (line.right - line.left);
          EXPECT_FLOAT_EQ(line.left, available_space * offset_ratio);
        }
      }
    }
  }
}

TEST(MarkdownConverterTest, AppliesListBlockStyleToEveryListItem) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.unordered_list_.block_.margin_top_ = 13;
  style.unordered_list_.base_.font_size_ = 23;
  style.unordered_list_.base_.paragraph_space_ = 29;
  document->SetStyle(style);

  MarkdownDomNode root(MarkdownDomType::kSource);
  MarkdownDomList list(MarkdownDomType::kUnorderedList);
  MarkdownDomListItem first_item;
  MarkdownDomNode first_paragraph(MarkdownDomType::kParagraph);
  MarkdownDomRawText first_text(MarkdownDomType::kRawText);
  AppendText(&first_paragraph, &first_text, "first");
  first_item.AppendChild(&first_paragraph);

  MarkdownDomListItem second_item;
  MarkdownDomNode second_container(MarkdownDomType::kUndefined);
  MarkdownDomNode second_paragraph(MarkdownDomType::kParagraph);
  MarkdownDomRawText second_text(MarkdownDomType::kRawText);
  AppendText(&second_paragraph, &second_text, "second");
  second_container.AppendChild(&second_paragraph);
  second_item.AppendChild(&second_container);

  list.AppendChild(&first_item);
  list.AppendChild(&second_item);
  root.AppendChild(&list);

  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

  const auto& elements = document->GetParagraphs();
  ASSERT_EQ(elements.size(), 2u);
  EXPECT_FLOAT_EQ(elements[0]->GetBlockStyle().margin_top_, 13);
  EXPECT_FLOAT_EQ(elements[1]->GetBlockStyle().margin_top_, 13);
  EXPECT_FLOAT_EQ(elements[0]->GetSpaceAfter(), 29);
  EXPECT_FLOAT_EQ(elements[1]->GetSpaceAfter(), 29);
  auto* second_paragraph_element =
      static_cast<MarkdownParagraphElement*>(elements[1].get());
  EXPECT_FLOAT_EQ(TestDefaultTextSize(second_paragraph_element->GetParagraph()),
                  23);
}

TEST(MarkdownConverterTest, TaskItemUsesConfiguredMarkerSizeAndColors) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  ValueMap marker;
  marker.emplace("width", Value::MakeInt(36));
  marker.emplace("color", Value::MakeString("#008060"));
  marker.emplace("checkColor", Value::MakeString("#ffffcc"));
  ValueMap sheet;
  sheet.emplace("taskListMarker", Value::MakeMap(std::move(marker)));
  auto style = MarkdownStyleReader::ReadStyle(sheet, &loader);
  EXPECT_EQ(style.task_list_marker_.color_, 0xff008060u);
  EXPECT_EQ(style.task_list_marker_.check_color_, 0xffffffccu);
  document->SetStyle(style);

  MarkdownDomList list(MarkdownDomType::kOrderedList);
  MarkdownDomListItem item;
  item.SetTaskState(MarkdownTaskState::kChecked);
  MarkdownDomNode paragraph(MarkdownDomType::kParagraph);
  MarkdownDomRawText text(MarkdownDomType::kRawText);
  AppendText(&paragraph, &text, "task");
  item.AppendChild(&paragraph);
  list.AppendChild(&item);
  TestMarkdownParserImpl::ConvertDomTree(document.get(), &list);
  MarkdownLayout layout(document.get());
  layout.Layout(400, 400, -1);

  ASSERT_EQ(document->GetParagraphs().size(), 1u);
  auto* element = static_cast<MarkdownParagraphElement*>(
      document->GetParagraphs().front().get());
  EXPECT_FLOAT_EQ(TestHangingIndent(element->GetParagraph()),
                  MarkdownStyleInitializer::Dp(36 + 3));
  EXPECT_EQ(document->GetLineTexts(), std::vector<std::string>{"[x] task"});
}

TEST(MarkdownConverterTest, KeepsEmptyListMarkersWithTheirItems) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  MarkdownDomNode root(MarkdownDomType::kSource);
  MarkdownDomList list(MarkdownDomType::kUnorderedList);
  MarkdownDomListItem empty;
  MarkdownDomListItem task;
  task.SetTaskState(MarkdownTaskState::kChecked);
  MarkdownDomCodeBlock code;
  MarkdownDomRawText code_text(MarkdownDomType::kRawText);
  AppendText(&code, &code_text, "code");
  task.AppendChild(&code);
  list.AppendChild(&empty);
  list.AppendChild(&task);
  MarkdownDomListItem empty_task;
  empty_task.SetTaskState(MarkdownTaskState::kUnchecked);
  list.AppendChild(&empty_task);
  root.AppendChild(&list);
  MarkdownDomNode paragraph(MarkdownDomType::kParagraph);
  MarkdownDomRawText text(MarkdownDomType::kRawText);
  AppendText(&paragraph, &text, "plain");
  root.AppendChild(&paragraph);

  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);
  MarkdownLayout layout(document.get());
  layout.Layout(400, 400, -1);
  EXPECT_EQ(document->GetLineTexts(),
            (std::vector<std::string>{" ", "[x] ", "code", "[ ] ", "plain"}));
}

TEST(MarkdownConverterTest, CentersTaskMarkerOnQuoteText) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.quote_.base_.font_size_ = 40;
  style.unordered_list_.base_.font_size_ = 14;
  document->SetStyle(style);
  MarkdownDomNode quote(MarkdownDomType::kQuote);
  MarkdownDomList list(MarkdownDomType::kUnorderedList);
  MarkdownDomListItem item;
  item.SetTaskState(MarkdownTaskState::kUnchecked);
  MarkdownDomNode paragraph(MarkdownDomType::kParagraph);
  MarkdownDomRawText text(MarkdownDomType::kRawText);
  AppendText(&paragraph, &text, "task");
  item.AppendChild(&paragraph);
  list.AppendChild(&item);
  quote.AppendChild(&list);

  TestMarkdownParserImpl::ConvertDomTree(document.get(), &quote);
  MarkdownLayout layout(document.get());
  layout.Layout(400, 400, -1);
  auto* region = static_cast<MarkdownPageParagraphRegion*>(
      document->GetPage()->GetRegion(0));
  ASSERT_NE(region, nullptr);
  textra_rect_t bounds{};
  const auto line = region->region_->Line(0);
  const textra_text_range_t char_range{0, 1};
  ASSERT_EQ(textra_text_line_get_bounds(region->region_->get(), 0, &char_range,
                                        TEXTRA_FALSE, &bounds),
            TEXTRA_STATUS_OK);
  EXPECT_FLOAT_EQ(line.baseline - bounds.top,
                  CenteredInlineBaseline(style.task_list_marker_.width_, 40));
}

TEST(MarkdownConverterTest, AppliesParagraphSpaceToParagraphsAndSplit) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.normal_text_.base_.paragraph_space_ = 17;
  document->SetStyle(style);

  MarkdownDomNode root(MarkdownDomType::kSource);
  MarkdownDomNode first_paragraph(MarkdownDomType::kParagraph);
  MarkdownDomRawText first_text(MarkdownDomType::kRawText);
  AppendText(&first_paragraph, &first_text, "first");
  MarkdownDomNode second_paragraph(MarkdownDomType::kParagraph);
  MarkdownDomRawText second_text(MarkdownDomType::kRawText);
  AppendText(&second_paragraph, &second_text, "second");
  MarkdownDomNode split(MarkdownDomType::kSplit);
  root.AppendChild(&first_paragraph);
  root.AppendChild(&second_paragraph);
  root.AppendChild(&split);

  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

  const auto& elements = document->GetParagraphs();
  ASSERT_EQ(elements.size(), 3u);
  EXPECT_FLOAT_EQ(elements[0]->GetSpaceAfter(), 17);
  EXPECT_FLOAT_EQ(elements[1]->GetSpaceAfter(), 17);
  EXPECT_FLOAT_EQ(elements[2]->GetSpaceAfter(), 17);
}

TEST(MarkdownConverterTest, ClearsLastQuoteParagraphSpace) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.quote_.base_.paragraph_space_ = 23;
  document->SetStyle(style);

  MarkdownDomNode root(MarkdownDomType::kSource);
  MarkdownDomNode quote(MarkdownDomType::kQuote);
  MarkdownDomNode first_paragraph(MarkdownDomType::kParagraph);
  MarkdownDomRawText first_text(MarkdownDomType::kRawText);
  AppendText(&first_paragraph, &first_text, "first");
  MarkdownDomNode second_paragraph(MarkdownDomType::kParagraph);
  MarkdownDomRawText second_text(MarkdownDomType::kRawText);
  AppendText(&second_paragraph, &second_text, "second");
  quote.AppendChild(&first_paragraph);
  quote.AppendChild(&second_paragraph);
  root.AppendChild(&quote);

  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

  const auto& elements = document->GetParagraphs();
  ASSERT_EQ(elements.size(), 2u);
  EXPECT_FLOAT_EQ(elements[0]->GetSpaceAfter(), 23);
  EXPECT_FLOAT_EQ(elements[1]->GetSpaceAfter(), 0);
}

TEST(MarkdownConverterTest, PreservesSingleChildQuoteSpacing) {
  for (bool nested : {false, true}) {
    SCOPED_TRACE(nested);
    MockMarkdownResourceLoader loader;
    auto document = MakeDocument(&loader);
    auto style = document->GetStyle();
    style.quote_.block_.margin_top_ = 7;
    style.quote_.block_.padding_top_ = 3;
    style.quote_.block_.margin_bottom_ = 11;
    style.quote_.block_.padding_bottom_ = 5;
    style.quote_.base_.paragraph_space_ = 23;
    document->SetStyle(style);

    MarkdownDomNode root(MarkdownDomType::kSource);
    MarkdownDomNode quote(MarkdownDomType::kQuote);
    MarkdownDomNode inner_quote(MarkdownDomType::kQuote);
    MarkdownDomNode paragraph(MarkdownDomType::kParagraph);
    MarkdownDomRawText text(MarkdownDomType::kRawText);
    AppendText(&paragraph, &text, "quoted");
    if (nested) {
      inner_quote.AppendChild(&paragraph);
      quote.AppendChild(&inner_quote);
    } else {
      quote.AppendChild(&paragraph);
    }
    root.AppendChild(&quote);
    MarkdownDomNode following(MarkdownDomType::kParagraph);
    MarkdownDomRawText following_text(MarkdownDomType::kRawText);
    AppendText(&following, &following_text, "following");
    root.AppendChild(&following);

    TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

    const auto& elements = document->GetParagraphs();
    ASSERT_EQ(elements.size(), 2u);
    EXPECT_FLOAT_EQ(elements[0]->GetBlockStyle().margin_top_, nested ? 20 : 10);
    EXPECT_FLOAT_EQ(elements[0]->GetBlockStyle().margin_bottom_,
                    nested ? 32 : 16);
    EXPECT_FLOAT_EQ(elements[0]->GetSpaceAfter(), 0);
    EXPECT_FLOAT_EQ(elements[1]->GetBlockStyle().margin_top_, 0);
    EXPECT_FLOAT_EQ(elements[1]->GetBlockStyle().margin_bottom_, 0);
  }
}

TEST(MarkdownConverterTest, AppliesQuoteBottomSpacingOnlyToLastParagraph) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.quote_.block_.margin_bottom_ = 11;
  style.quote_.block_.padding_bottom_ = 5;
  style.quote_.base_.paragraph_space_ = 23;
  document->SetStyle(style);

  MarkdownDomNode root(MarkdownDomType::kSource);
  MarkdownDomNode quote(MarkdownDomType::kQuote);
  MarkdownDomNode first(MarkdownDomType::kParagraph);
  MarkdownDomRawText first_text(MarkdownDomType::kRawText);
  AppendText(&first, &first_text, "first");
  MarkdownDomNode last(MarkdownDomType::kParagraph);
  MarkdownDomRawText last_text(MarkdownDomType::kRawText);
  AppendText(&last, &last_text, "last");
  quote.AppendChild(&first);
  quote.AppendChild(&last);
  root.AppendChild(&quote);
  MarkdownDomNode following(MarkdownDomType::kParagraph);
  MarkdownDomRawText following_text(MarkdownDomType::kRawText);
  AppendText(&following, &following_text, "following");
  root.AppendChild(&following);

  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

  const auto& elements = document->GetParagraphs();
  ASSERT_EQ(elements.size(), 3u);
  EXPECT_FLOAT_EQ(elements[0]->GetBlockStyle().margin_bottom_, 0);
  EXPECT_FLOAT_EQ(elements[0]->GetSpaceAfter(), 23);
  EXPECT_FLOAT_EQ(elements[1]->GetBlockStyle().margin_bottom_, 16);
  EXPECT_FLOAT_EQ(elements[1]->GetSpaceAfter(), 0);
  EXPECT_FLOAT_EQ(elements[2]->GetBlockStyle().margin_top_, 0);
}

TEST(MarkdownConverterTest, UsesUndefinedImageSizeAndFallsBackToAltText) {
  RecordingImageResourceLoader loader;
  auto document = MakeDocument(&loader);

  MarkdownDomNode root(MarkdownDomType::kSource);
  MarkdownDomNode paragraph(MarkdownDomType::kParagraph);
  MarkdownDomImage image;
  image.SetUrl("invalid");
  image.SetAltText("fallback");
  paragraph.AppendChild(&image);
  root.AppendChild(&paragraph);

  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

  EXPECT_FLOAT_EQ(loader.desire_width_, 0);
  EXPECT_FLOAT_EQ(loader.desire_height_, 0);
  const auto& elements = document->GetParagraphs();
  ASSERT_EQ(elements.size(), 1u);
  const auto* output =
      static_cast<MarkdownParagraphElement*>(elements[0].get())->GetParagraph();
  ASSERT_EQ(output->CharCount(), 1u);
  MarkdownLayout(document.get()).Layout(400, 400, -1);
  EXPECT_FLOAT_EQ(loader.desire_width_, -1);
  EXPECT_FLOAT_EQ(loader.desire_height_, -1);
  EXPECT_EQ(output->CharCount(), 1u);
  EXPECT_EQ(document->GetContentByCharPos(0, 1), "fallback\n");
  EXPECT_GT(document->GetPage()->GetLayoutWidth(), 0);
}

TEST(MarkdownConverterTest, ListInlineDrawablesFitBesideMarker) {
  class Loader final : public MockMarkdownResourceLoader {
   public:
    std::shared_ptr<MarkdownDrawable> LoadImage(const char*, float, float,
                                                float max_width, float,
                                                float) override {
      return Record(max_width);
    }
    std::shared_ptr<MarkdownDrawable> LoadInlineView(const char*, float width,
                                                     float) override {
      return Record(width);
    }
    std::shared_ptr<MarkdownDrawable> LoadFormula(const char*, float, uint32_t,
                                                  float width, bool) override {
      return Record(width);
    }
    MarkdownReplacementView LoadReplacementView(void*, int32_t, float width,
                                                float) override {
      return {.view_ = Record(width), .alt_text_ = "replacement"};
    }
    std::shared_ptr<RecordingMeasureDrawable> Record(float width) {
      drawable = std::make_shared<RecordingMeasureDrawable>(SizeF{width, 20});
      return drawable;
    }
    std::shared_ptr<RecordingMeasureDrawable> drawable;
  };

  for (std::string_view content :
       {"- ![](wide.png)", "- ![](inlineview://v)", "- $x$",
        "- [[![](inlineview://v)]]", "- [[$x$]]", "DOM image",
        "DOM replacement"}) {
    SCOPED_TRACE(std::string(content));
    Loader loader;
    auto document = MakeDocument(&loader);
    auto style = document->GetStyle();
    style.unordered_list_marker_.size_.width_ = 5;
    style.unordered_list_marker_.block_.margin_left_ = 0;
    style.unordered_list_marker_.block_.margin_right_ = 3;
    style.ref_.ref_.background_type_ = MarkdownBackgroundType::kNone;
    style.ref_.block_.margin_left_ = style.ref_.block_.margin_right_ = 0;
    document->SetStyle(style);
    MarkdownDomPlaceHolder replacement;
    if (content == "DOM image" || content == "DOM replacement") {
      MarkdownDomList list(MarkdownDomType::kUnorderedList);
      MarkdownDomListItem item;
      MarkdownDomNode paragraph(MarkdownDomType::kParagraph);
      MarkdownDomImage image;
      image.SetUrl("wide.png");
      if (content == "DOM image")
        paragraph.AppendChild(&image);
      else
        paragraph.AppendChild(&replacement);
      item.AppendChild(&paragraph);
      list.AppendChild(&item);
      TestMarkdownParserImpl::ConvertDomTree(document.get(), &list);
    } else {
      document->SetMarkdownContent(content);
      MarkdownParserImpl::ParseMarkdown("", document.get());
    }

    MarkdownLayout layout(document.get());
    layout.Layout(8, 400, -1);
    EXPECT_EQ(loader.drawable, nullptr);
    layout.Layout(200, 400, -1);
    ASSERT_NE(loader.drawable, nullptr);
    EXPECT_FLOAT_EQ(loader.drawable->GetAdvance(), 192);
    EXPECT_FLOAT_EQ(loader.drawable->last_spec_.width_, 192);
    EXPECT_EQ(document->GetLineCount(), 1);
    EXPECT_FLOAT_EQ(document->GetPage()->GetRegion(0)->rect_.GetRight(), 200);

    layout.Layout(300, 400, -1);
    EXPECT_FLOAT_EQ(loader.drawable->last_spec_.width_, 292);
  }
}

TEST(MarkdownConverterTest, TableLinkUsesImageAndReplacementAltText) {
  RecordingResourceLoader loader;
  auto document = MakeDocument(&loader);
  MarkdownDomNode root(MarkdownDomType::kSource);
  MarkdownDomTable table;
  table.SetAligns({MarkdownTextAlign::kLeft, MarkdownTextAlign::kLeft});
  MarkdownDomNode row(MarkdownDomType::kTableRow);
  MarkdownDomTableCell first, second;
  MarkdownDomRawText prefix(MarkdownDomType::kRawText);
  AppendText(&first, &prefix, "other");
  MarkdownDomRawText before(MarkdownDomType::kRawText);
  AppendText(&second, &before, "前");
  MarkdownDomLink link;
  link.SetUrl("url");
  MarkdownDomImage image;
  image.SetUrl("invalid");
  image.SetAltText("图");
  MarkdownDomPlaceHolder replacement;
  link.AppendChild(&image);
  link.AppendChild(&replacement);
  second.AppendChild(&link);
  row.AppendChild(&first);
  row.AppendChild(&second);
  table.AppendChild(&row);
  root.AppendChild(&table);
  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

  ASSERT_EQ(document->GetLinks().size(), 1u);
  const auto result = document->GetLinks()[0];
  EXPECT_EQ(result.GetContent(), "图");
  MarkdownLayout layout(document.get());
  layout.Layout(400, 400, -1);
  EXPECT_EQ(result.GetContent(), "图replacement");
  EXPECT_EQ(result.char_start_, 6u);
  EXPECT_EQ(result.char_count_, 2u);
  EXPECT_EQ(document->GetContentByCharPos(6, 8), "图replacement\n");
}

TEST(MarkdownConverterTest, UsesStableConverterNodeIdForReplacement) {
  RecordingResourceLoader loader;
  auto document = MakeDocument(&loader);
  int block_source = 0;
  int inline_source = 0;

  MarkdownDomNode root(MarkdownDomType::kSource);
  MarkdownDomPlaceHolder block_placeholder;
  block_placeholder.SetData(&block_source);

  MarkdownDomNode paragraph(MarkdownDomType::kParagraph);
  MarkdownDomPlaceHolder inline_placeholder;
  inline_placeholder.SetData(&inline_source);
  paragraph.AppendChild(&inline_placeholder);

  root.AppendChild(&block_placeholder);
  root.AppendChild(&paragraph);

  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

  EXPECT_TRUE(loader.replacement_data_.empty());
  MarkdownLayout layout(document.get());
  layout.Layout(400, 400, 1);
  EXPECT_EQ(loader.replacement_data_, (std::vector<void*>{&block_source}));
  layout.Layout(400, 400, -1);
  ASSERT_EQ(loader.replacement_data_.size(), 2u);
  EXPECT_EQ(loader.replacement_data_[0], &block_source);
  EXPECT_EQ(loader.replacement_data_[1], &inline_source);
  EXPECT_EQ(loader.replacement_ids_, (std::vector<int32_t>{2, 4}));
  const auto first_conversion_ids = loader.replacement_ids_;

  loader.replacement_data_.clear();
  loader.replacement_ids_.clear();
  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

  EXPECT_TRUE(loader.replacement_data_.empty());
  MarkdownLayout(document.get()).Layout(400, 400, -1);
  ASSERT_EQ(loader.replacement_data_.size(), 2u);
  EXPECT_EQ(loader.replacement_data_[0], &block_source);
  EXPECT_EQ(loader.replacement_data_[1], &inline_source);
  EXPECT_EQ(loader.replacement_ids_, first_conversion_ids);

  const auto& inline_views = document->GetInlineViews();
  ASSERT_EQ(inline_views.size(), 2u);
  EXPECT_EQ(inline_views[0].id_, "2");
  EXPECT_EQ(inline_views[1].id_, "4");
}

#if MARKDOWN_ENABLE_PARSER_PROVIDER
TEST(MarkdownConverterTest, RetainsParserOwnedReplacementDataUntilLayout) {
  class Parser : public MarkdownParser {
   public:
    MarkdownDomNode* Parse(std::string_view, void* ud) override {
      *static_cast<std::weak_ptr<int>*>(ud) = data_;
      node_.SetData(data_.get());
      return &node_;
    }

   private:
    MarkdownDomPlaceHolder node_;
    std::shared_ptr<int> data_ = std::make_shared<int>(42);
  };
  class Provider : public MarkdownParserProvider {
   public:
    std::unique_ptr<MarkdownParser> CreateParser() override {
      return std::make_unique<Parser>();
    }
  };
  static Provider provider;
  MarkdownParserProvider::RegisterParserProvider("owned-placeholder",
                                                 &provider);

  RecordingResourceLoader loader;
  auto document = MakeDocument(&loader);
  std::weak_ptr<int> data;
  MarkdownParserImpl::ParseMarkdown("owned-placeholder", document.get(), &data);
  ASSERT_FALSE(data.expired());
  MarkdownLayout(document.get()).Layout(400, 0, -1);
  ASSERT_FALSE(data.expired());
  auto* expected_data = data.lock().get();
  EXPECT_TRUE(loader.replacement_data_.empty());
  MarkdownLayout(document.get()).Layout(400, 400, -1);
  EXPECT_EQ(loader.replacement_data_, (std::vector<void*>{expected_data}));
  EXPECT_TRUE(data.expired());
  EXPECT_EQ(document->GetContentByCharPos(0, 1), "replacement\n");
}
#endif

TEST(MarkdownConverterTest, LoadsReplacementsWithTableAndParagraphWidths) {
  RecordingResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.normal_text_.block_.margin_left_ = 10;
  style.normal_text_.block_.margin_right_ = 20;
  style.normal_text_.block_.padding_left_ = 5;
  style.normal_text_.block_.padding_right_ = 5;
  style.normal_text_.block_.max_width_ = 500;
  style.table_.block_.max_width_ = 300;
  document->SetStyle(style);

  MarkdownDomNode root(MarkdownDomType::kSource);
  MarkdownDomTable table;
  table.SetAligns({MarkdownTextAlign::kLeft});
  MarkdownDomNode row(MarkdownDomType::kTableRow);
  MarkdownDomTableCell cell;
  MarkdownDomPlaceHolder cell_replacement;
  cell.AppendChild(&cell_replacement);
  row.AppendChild(&cell);
  table.AppendChild(&row);

  MarkdownDomPlaceHolder replacement;
  root.AppendChild(&table);
  root.AppendChild(&replacement);

  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

  EXPECT_TRUE(loader.replacement_max_widths_.empty());
  MarkdownLayout(document.get()).Layout(380, 400, -1);
  ASSERT_EQ(loader.replacement_max_widths_.size(), 2u);
  EXPECT_FLOAT_EQ(loader.replacement_max_widths_[0], 300);
  EXPECT_FLOAT_EQ(loader.replacement_max_widths_[1], 340);
}

}  // namespace
}  // namespace serval::markdown::testing
