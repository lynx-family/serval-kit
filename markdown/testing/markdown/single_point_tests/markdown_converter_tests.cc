// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <cstdint>
#include <memory>
#include <string>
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
  textra_host::Style style;
  EXPECT_EQ(
      textra_host::CreateHandle(style, textra_paragraph_style_get_default_style,
                                paragraph->style()),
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
  MarkdownInlineViewWrapper wrapper(view, 120, 80, 20);

  const auto result = wrapper.Measure(MeasureSpec{});

  EXPECT_FLOAT_EQ(result.width_, 10);
  EXPECT_FLOAT_EQ(result.height_, 10);
  EXPECT_FLOAT_EQ(result.baseline_, 11.8f);
  EXPECT_FLOAT_EQ(view->last_spec_.width_, 120);
  EXPECT_FLOAT_EQ(view->last_spec_.height_, 80);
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
  EXPECT_FLOAT_EQ(TestDefaultTextSize(body_cell.paragraph_.get()), 17);

  const auto& header_cell = converted_table->GetCell(1, 0);
  EXPECT_EQ(header_cell.alignment_, TEXTRA_HORIZONTAL_ALIGNMENT_CENTER);
  EXPECT_EQ(header_cell.vertical_alignment_, MarkdownVerticalAlign::kTop);
  EXPECT_FLOAT_EQ(TestDefaultTextSize(header_cell.paragraph_.get()), 31);

  EXPECT_EQ(converted_table->GetCell(0, 1).alignment_,
            TEXTRA_HORIZONTAL_ALIGNMENT_END);
  EXPECT_EQ(converted_table->GetCell(1, 1).alignment_,
            TEXTRA_HORIZONTAL_ALIGNMENT_START);
  EXPECT_EQ(converted_table->GetCell(0, 2).alignment_,
            TEXTRA_HORIZONTAL_ALIGNMENT_JUSTIFY);

  for (const auto& position :
       {std::pair{0, 0}, std::pair{0, 1}, std::pair{0, 2}, std::pair{1, 0},
        std::pair{1, 1}}) {
    const auto& cell =
        converted_table->GetCell(position.first, position.second);
    EXPECT_EQ(TestAlignment(cell.paragraph_.get()), cell.alignment_);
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

  EXPECT_FLOAT_EQ(loader.desire_width_, -1);
  EXPECT_FLOAT_EQ(loader.desire_height_, -1);
  const auto& elements = document->GetParagraphs();
  ASSERT_EQ(elements.size(), 1u);
  auto* paragraph_element =
      static_cast<MarkdownParagraphElement*>(elements[0].get());
  ASSERT_NE(paragraph_element->GetParagraph(), nullptr);
  EXPECT_EQ(paragraph_element->GetParagraph()->Text(0, 8), "fallback");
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

  ASSERT_EQ(loader.replacement_data_.size(), 2u);
  EXPECT_EQ(loader.replacement_data_[0], &block_source);
  EXPECT_EQ(loader.replacement_data_[1], &inline_source);
  EXPECT_EQ(loader.replacement_ids_, (std::vector<int32_t>{2, 4}));
  const auto first_conversion_ids = loader.replacement_ids_;

  loader.replacement_data_.clear();
  loader.replacement_ids_.clear();
  TestMarkdownParserImpl::ConvertDomTree(document.get(), &root);

  ASSERT_EQ(loader.replacement_data_.size(), 2u);
  EXPECT_EQ(loader.replacement_data_[0], &block_source);
  EXPECT_EQ(loader.replacement_data_[1], &inline_source);
  EXPECT_EQ(loader.replacement_ids_, first_conversion_ids);

  const auto& inline_views = document->GetInlineViews();
  ASSERT_EQ(inline_views.size(), 2u);
  EXPECT_EQ(inline_views[0].id_, "2");
  EXPECT_EQ(inline_views[1].id_, "4");
}

TEST(MarkdownConverterTest, TableKeepsReplacementMaxWidthStackBalanced) {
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

  ASSERT_EQ(loader.replacement_max_widths_.size(), 2u);
  EXPECT_FLOAT_EQ(loader.replacement_max_widths_[0], 300);
  EXPECT_FLOAT_EQ(loader.replacement_max_widths_[1], 360);
}

}  // namespace
}  // namespace serval::markdown::testing
