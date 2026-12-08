// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/draw/markdown_drawer.h"
#include "markdown/draw/markdown_typewriter_drawer.h"
#include "markdown/element/markdown_document.h"
#include "markdown/element/markdown_list_item.h"
#include "markdown/element/markdown_paragraph.h"
#include "markdown/element/markdown_run_delegates.h"
#include "markdown/element/markdown_table.h"
#include "markdown/layout/markdown_layout.h"
#include "markdown/layout/markdown_selection.h"
#include "markdown/parser/impl/markdown_parser_impl.h"
#include "markdown/parser/markdown_dom_node.h"
#include "markdown/parser/markdown_parser.h"
#include "markdown/style/markdown_style_initializer.h"
#include "markdown/style/markdown_style_reader.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_canvas.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"

namespace serval::markdown::testing {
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
    max_widths_.push_back(max_width);
    desire_width_ = desire_width;
    desire_height_ = desire_height;
    return MockMarkdownResourceLoader::LoadImage(
        src, desire_width, desire_height, max_width, max_height, radius);
  }

  std::vector<float> max_widths_;
  float desire_width_{0};
  float desire_height_{0};
};

class RecordingMeasureDrawable final : public MarkdownDrawable {
 public:
  explicit RecordingMeasureDrawable(SizeF size) : size_(size) {}

  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override {}

  MeasureSpec last_spec_{};
  int measure_count_{0};

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override {
    ++measure_count_;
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
    return paragraph_element->GetParagraph()
        ->GetParagraphStyle()
        .GetHorizontalAlign();
  };

  EXPECT_EQ(convert(MarkdownTextAlign::kStart),
            tttext::ParagraphHorizontalAlignment::kStart);
  EXPECT_EQ(convert(MarkdownTextAlign::kEnd),
            tttext::ParagraphHorizontalAlignment::kEnd);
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
  element->SetParagraph(tttext::Paragraph::Create());
  auto block = element->GetBlockStyle();
  block.padding_left_ = 10;
  block.margin_right_ = 20;
  element->SetBlockStyle(block);
  auto shape = std::make_shared<RecordingMeasureDrawable>(SizeF{15, 20});
  auto ghost = std::make_shared<RecordingMeasureDrawable>(SizeF{10, 15});
  element->AddShapeRun(nullptr, shape);
  element->AddGhostShapeRun(nullptr, ghost);
  element->SetCharCount(element->GetParagraph()->GetCharCount());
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
  paragraph->SetParagraph(tttext::Paragraph::Create());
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
        {.width_ = width, .width_mode_ = tttext::LayoutMode::kAtMost});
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
  EXPECT_EQ(body_cell.alignment_, tttext::ParagraphHorizontalAlignment::kRight);
  EXPECT_EQ(body_cell.vertical_alignment_, MarkdownVerticalAlign::kBottom);
  EXPECT_FLOAT_EQ(body_cell.GetParagraph()
                      ->GetParagraphStyle()
                      .GetDefaultStyle()
                      .GetTextSize(),
                  17);

  const auto& header_cell = converted_table->GetCell(1, 0);
  EXPECT_EQ(header_cell.alignment_,
            tttext::ParagraphHorizontalAlignment::kCenter);
  EXPECT_EQ(header_cell.vertical_alignment_, MarkdownVerticalAlign::kTop);
  EXPECT_FLOAT_EQ(header_cell.GetParagraph()
                      ->GetParagraphStyle()
                      .GetDefaultStyle()
                      .GetTextSize(),
                  31);

  EXPECT_EQ(converted_table->GetCell(0, 1).alignment_,
            tttext::ParagraphHorizontalAlignment::kEnd);
  EXPECT_EQ(converted_table->GetCell(1, 1).alignment_,
            tttext::ParagraphHorizontalAlignment::kStart);
  EXPECT_EQ(converted_table->GetCell(0, 2).alignment_,
            tttext::ParagraphHorizontalAlignment::kJustify);

  for (const auto& position :
       {std::pair{0, 0}, std::pair{0, 1}, std::pair{0, 2}, std::pair{1, 0},
        std::pair{1, 1}}) {
    const auto& cell =
        converted_table->GetCell(position.first, position.second);
    EXPECT_EQ(cell.GetParagraph()->GetParagraphStyle().GetHorizontalAlign(),
              cell.alignment_);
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
      EXPECT_EQ(document->GetLineEndCharIndices(),
                (std::vector<int32_t>{6, 7}));
      for (int row = 0; row < 2; ++row) {
        const auto& cell = table_region->table_->GetCell(row, 0);
        ASSERT_NE(cell.region_, nullptr);
        EXPECT_EQ(cell.region_->GetLineCount() > 1, row == 0 && width == 60);
        for (uint32_t line_index = 0; line_index < cell.region_->GetLineCount();
             ++line_index) {
          const auto* line = cell.region_->GetLine(line_index);
          const float available_space =
              cell.region_->GetPageWidth() - line->GetLineWidth();
          EXPECT_FLOAT_EQ(line->GetLineLeft(), available_space * offset_ratio);
        }
      }
    }
  }
}

TEST(MarkdownConverterTest, AppliesListAndListItemBoxStyles) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.unordered_list_.block_.margin_top_ = 13;
  style.list_item_.block_.margin_top_ = 7;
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
  ASSERT_EQ(elements.size(), 4u);
  MarkdownLayout(document.get()).Layout(400, 400, -1);
  const auto page = document->GetPage();
  ASSERT_EQ(page->GetRegionCount(), 2u);
  EXPECT_FLOAT_EQ(page->GetRegion(0)->rect_.GetTop(), 13);
  EXPECT_FLOAT_EQ(page->GetRegion(1)->rect_.GetTop() -
                      page->GetRegion(0)->rect_.GetBottom(),
                  29 + 7);
  EXPECT_FLOAT_EQ(elements[3]->GetSpaceAfter(), 29);
  EXPECT_FLOAT_EQ(elements[1]->GetSpaceAfter(), 29);
  auto* second_paragraph_element =
      static_cast<MarkdownParagraphElement*>(elements[3].get());
  EXPECT_FLOAT_EQ(second_paragraph_element->GetParagraph()
                      ->GetParagraphStyle()
                      .GetDefaultStyle()
                      .GetTextSize(),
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

  ASSERT_EQ(document->GetParagraphs().size(), 2u);
  const auto* region = document->GetPage()->GetRegion(0);
  ASSERT_NE(region->list_marker_, nullptr);
  EXPECT_FLOAT_EQ(region->list_marker_->rect_.GetWidth(),
                  MarkdownStyleInitializer::Dp(36));
  EXPECT_FLOAT_EQ(region->rect_.GetLeft(),
                  MarkdownStyleInitializer::Dp(36 + 3));
  EXPECT_EQ(document->GetLineTexts(), std::vector<std::string>{"[x] task"});
}

TEST(MarkdownListItemLayoutTest, MarkerAndBodyOwnSeparateParagraphs) {
  for (bool embed : {false, true}) {
    for (bool task : {false, true}) {
      SCOPED_TRACE(::testing::Message()
                   << "embed=" << embed << " task=" << task);
      auto document = MakeDocument(nullptr);
      if (embed) {
        document->SetMarkdownContent(task ? "10. [x] word" : "10. word");
        MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
      } else {
        MarkdownDomList list(MarkdownDomType::kOrderedList);
        list.SetStart(10);
        MarkdownDomListItem item;
        if (task)
          item.SetTaskState(MarkdownTaskState::kChecked);
        MarkdownDomNode paragraph(MarkdownDomType::kParagraph);
        MarkdownDomRawText text(MarkdownDomType::kRawText);
        AppendText(&paragraph, &text, "word");
        item.AppendChild(&paragraph);
        list.AppendChild(&item);
        TestMarkdownParserImpl::ConvertDomTree(document.get(), &list);
      }

      const auto& list = static_cast<const MarkdownBlockElement&>(
          *document->GetRoot().GetChildren().at(0));
      const auto& item =
          static_cast<const MarkdownListItem&>(*list.GetChildren().at(0));
      const auto& paragraphs = document->GetParagraphs();
      ASSERT_EQ(paragraphs.size(), 2u);
      ASSERT_EQ(item.GetChildCount(), 1);
      EXPECT_EQ(item.GetChildren().front(), paragraphs[1]);
      const auto& marker = *item.GetMarker();
      const auto* body = item.GetFirstBodyParagraph();
      ASSERT_EQ(&marker, paragraphs[0].get());
      ASSERT_EQ(body, paragraphs[1].get());
      EXPECT_EQ(marker.GetCharStart(), 0u);
      EXPECT_EQ(marker.GetCharCount(), task ? 1u : (embed ? 3u : 0u));
      EXPECT_EQ(body->GetCharStart(), marker.GetCharCount());
      EXPECT_EQ(body->GetCharCount(), 4u);
      EXPECT_EQ(body->GetParagraph()->GetCharCount(), 4u);
      EXPECT_EQ(body->GetParagraph()->GetContentString(0, 4), "word");
      EXPECT_TRUE(body->GetShapeRunAltTexts().empty());
      if (task) {
        ASSERT_EQ(marker.GetShapeRunAltTexts().size(), 1u);
        EXPECT_EQ(marker.GetShapeRunAltTexts()[0].text, "[x] ");
      } else {
        EXPECT_EQ(marker.GetParagraph()->GetContentString(0, 3), "10.");
      }
      MarkdownLayout(document.get()).Layout(200, 100, 1);
      const auto page = document->GetPage();
      ASSERT_EQ(page->GetLineCount(), 1);
      const auto* region = page->GetRegion(0);
      ASSERT_NE(region->list_marker_, nullptr);
      EXPECT_EQ(region->list_marker_->element_, paragraphs[0]);
      EXPECT_EQ(region->element_, paragraphs[1]);
    }
  }
}

TEST(MarkdownListItemLayoutTest, TallMarkerRespectsAvailableHeight) {
  RecordingImageResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.task_list_marker_.width_ = 60;
  style.unordered_list_.base_.text_overflow_ = MarkdownTextOverflow::kEllipsis;
  document->SetStyle(style);
  document->SetMarkdownContent("- [x] ![image](img.png)");
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
  MarkdownLayout layout(document.get());
  layout.Layout(200, 40, -1);
  EXPECT_TRUE(document->GetPage()->FullFilled());
  EXPECT_EQ(document->GetPage()->GetRegionCount(), 0u);
  EXPECT_TRUE(loader.max_widths_.empty());
  layout.Layout(200, 200, -1);
  const auto page = document->GetPage();
  ASSERT_EQ(page->GetRegionCount(), 1u);
  const auto& marker = page->GetRegion(0)->list_marker_;
  ASSERT_NE(marker, nullptr);
  EXPECT_GE(marker->rect_.GetTop(), 0);
  EXPECT_GE(page->GetLayoutHeight(), marker->rect_.GetBottom());
  EXPECT_EQ(loader.max_widths_.size(), 1u);

  style.unordered_list_.base_.direction_ = MarkdownDirection::kRtl;
  document->SetStyle(style);
  document->SetMarkdownContent("- [x]");
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
  const auto& list = static_cast<const MarkdownBlockElement&>(
      *document->GetRoot().GetChildren().at(0));
  const auto& item =
      static_cast<const MarkdownListItem&>(*list.GetChildren().at(0));
  EXPECT_TRUE(item.GetChildren().empty());
  ASSERT_EQ(document->GetParagraphs().size(), 1u);
  EXPECT_EQ(document->GetParagraphs().front(), item.GetMarker());
  layout.Layout(200, 40, -1);
  EXPECT_TRUE(document->GetPage()->FullFilled());
  EXPECT_EQ(document->GetPage()->GetRegionCount(), 0u);
  layout.Layout(200, 200, -1);
  ASSERT_EQ(document->GetPage()->GetRegionCount(), 1u);
  const auto& list_region = static_cast<const MarkdownPageBlockRegion&>(
      *document->GetPage()->GetRoot().children_.at(0));
  const auto& item_region =
      static_cast<const MarkdownPageBlockRegion&>(*list_region.children_.at(0));
  EXPECT_TRUE(item_region.children_.empty());
  EXPECT_TRUE(item_region.standalone_marker_);
  EXPECT_EQ(item_region.marker_.get(), document->GetPage()->GetRegion(0));
  EXPECT_FLOAT_EQ(document->GetPage()->GetRegion(0)->rect_.GetRight(), 200);

  style.task_list_marker_.width_ = 0;
  document->SetStyle(style);
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
  layout.Layout(200, 200, -1);
  EXPECT_TRUE(document->GetPage()->FullFilled());
  EXPECT_EQ(document->GetPage()->GetRegionCount(), 0u);
}

TEST(MarkdownListItemLayoutTest, StandaloneMarkerIsMeasuredOncePerLayout) {
  auto document = MakeDocument(nullptr);
  document->SetMarkdownContent("- [x]\n\nafter");
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
  auto* marker = static_cast<MarkdownParagraphElement*>(
      document->GetParagraphs().front().get());
  auto drawable = std::make_shared<RecordingMeasureDrawable>(SizeF{8, 8});
  marker->AddShapeRun(nullptr, drawable);

  MarkdownLayout layout(document.get());
  layout.Layout(200, 200, -1);
  const auto page = document->GetPage();
  ASSERT_EQ(page->GetRegionCount(), 2u);
  EXPECT_EQ(page->GetRegion(0)->element_.get(), marker);
  EXPECT_EQ(page->GetLineCount(), 2);
  EXPECT_EQ(drawable->measure_count_, 1);

  layout.Layout(200, 200, 1);
  EXPECT_EQ(document->GetPage()->GetRegionCount(), 1u);
  EXPECT_TRUE(document->GetPage()->FullFilled());
  EXPECT_EQ(drawable->measure_count_, 2);
}

TEST(MarkdownListItemLayoutTest, ContentRangeCanStartInsideTheBody) {
  auto document = MakeDocument(nullptr);
  document->SetMarkdownContent("10. word");
  document->SetMarkdownContentRange({5, 8});
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
  const auto& list = static_cast<const MarkdownBlockElement&>(
      *document->GetRoot().GetChildren().at(0));
  const auto& item =
      static_cast<const MarkdownListItem&>(*list.GetChildren().at(0));
  ASSERT_EQ(item.GetChildCount(), 1);
  ASSERT_EQ(document->GetParagraphs().size(), 1u);
  EXPECT_EQ(document->GetParagraphs().front(), item.GetChildren().front());
  EXPECT_FALSE(item.HasVisibleMarker());
  MarkdownLayout(document.get()).Layout(200, 100, 1);
  const auto page = document->GetPage();
  ASSERT_EQ(page->GetRegionCount(), 1u);
  EXPECT_EQ(page->GetRegion(0)->list_marker_, nullptr);
  EXPECT_GT(page->GetRegion(0)->rect_.GetLeft(), 0);
  EXPECT_EQ(document->GetLineTexts(), (std::vector<std::string>{"ord"}));
}

TEST(MarkdownListItemLayoutTest, TypewriterDrawsNumberBeforeBody) {
  MockMarkdownResourceLoader loader;
  auto document = MakeDocument(&loader);
  document->SetMarkdownContent("10. word");
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
  MarkdownLayout(document.get()).Layout(200, 100, -1);
  const std::string visible_text = "10.word";
  for (int count = 1; count <= static_cast<int>(visible_text.size()); ++count) {
    SCOPED_TRACE(count);
    MockMarkdownCanvas canvas(&loader);
    MarkdownCharTypewriterDrawer drawer(
        document->GetContextPtr(), &canvas, count, &loader,
        document->GetStyle().typewriter_cursor_, false, nullptr);
    canvas.StartPaint();
    drawer.DrawPage(*document->GetPage());
    canvas.EndPaint();
    std::string drawn;
    for (const auto& op : canvas.GetJson()[0].GetArray()) {
      if (std::string_view(op["op"].GetString()) == "glyphs" &&
          std::string_view(op["text"].GetString()) != "…")
        drawn += op["text"].GetString();
    }
    EXPECT_EQ(drawn, visible_text.substr(0, count));
  }
}

TEST(MarkdownListItemLayoutTest, LineIndicesSpanMarkerBodyAndTableRows) {
  auto document = MakeDocument(nullptr);
  document->SetMarkdownContent(
      "10. word\n\n| A | B |\n|---|---|\n| c | d |\n\nend");
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
  MarkdownLayout(document.get()).Layout(400, 400, -1);
  const auto ends = document->GetLineEndCharIndices();
  ASSERT_EQ(ends.size(), 4u);
  EXPECT_EQ(ends.front(), 7);
  EXPECT_EQ(document->GetLineIndexByCharIndex(1), 0);
  for (int i = 0; i < 4; ++i) {
    EXPECT_EQ(document->GetCharIndexByLineIndex(i), ends[i]);
    EXPECT_EQ(document->GetLineIndexByCharIndex(ends[i] - 1), i);
  }
  EXPECT_EQ(document->GetLineIndexByCharIndex(ends[0]), 0);
  EXPECT_EQ(document->GetLineIndexByCharIndex(ends.back()), 4);
  EXPECT_EQ(document->GetCharIndexByLineIndex(4), ends.back());
}

TEST(MarkdownConverterTest, TableLineQueriesUseVisibleRows) {
  auto document = MakeDocument(nullptr);
  document->SetMarkdownContent(
      "lead\n\n| A | B |\n|---|---|\n| c | d |\n| e | f |");
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
  MarkdownLayout layout(document.get());
  layout.Layout(400, 400, -1);
  const auto full_page = document->GetPage();
  ASSERT_EQ(full_page->GetRegionCount(), 2u);
  const auto& table =
      static_cast<const MarkdownPageTableRegion&>(*full_page->GetRegion(1));
  const float header_bottom =
      table.rect_.GetTop() + table.table_->GetCell(0, 0).cell_rect_.GetBottom();
  auto check_rows = [&](float height, int limit, int visible_rows) {
    SCOPED_TRACE(::testing::Message()
                 << "height=" << height << " limit=" << limit);
    layout.Layout(400, height, limit);
    std::vector<int32_t> ends{4, 6, 8, 10};
    std::vector<std::string> texts{"lead", "A B", "c d", "e f"};
    ends.resize(1 + visible_rows);
    texts.resize(ends.size());
    EXPECT_EQ(document->GetLineCount(), static_cast<int32_t>(ends.size()));
    EXPECT_EQ(document->GetLineEndCharIndices(), ends);
    EXPECT_EQ(document->GetLineTexts(), texts);
    EXPECT_EQ(document->GetCharIndexByLineIndex(99), ends.back());
    EXPECT_EQ(document->GetLineIndexByCharIndex(ends.back()),
              static_cast<int32_t>(ends.size()));
    EXPECT_EQ(document->GetLineIndexByCharIndex(10),
              static_cast<int32_t>(ends.size()));
  };
  check_rows(400, 1, 0);
  check_rows(400, 2, 1);
  check_rows(header_bottom, -1, 1);
  check_rows(header_bottom + 1, -1, 2);
  check_rows(header_bottom + 1, 2, 1);
  check_rows(400, -1, 3);
}

TEST(MarkdownListItemLayoutTest,
     BothParsersReserveTheMarkerOnceOnTheStartSide) {
  for (bool embed : {false, true}) {
    for (bool rtl : {false, true}) {
      SCOPED_TRACE(::testing::Message() << "embed=" << embed << " rtl=" << rtl);
      RecordingImageResourceLoader loader;
      auto document = MakeDocument(&loader);
      auto style = document->GetStyle();
      style.unordered_list_.base_.direction_ =
          rtl ? MarkdownDirection::kRtl : MarkdownDirection::kLtr;
      style.unordered_list_marker_.size_.width_ = 5;
      style.unordered_list_marker_.block_.margin_left_ = 0;
      style.unordered_list_marker_.block_.margin_right_ = 3;
      style.image_.size_.width_ = 192;
      style.image_.size_.height_ = 20;
      document->SetStyle(style);
      if (embed) {
        document->SetMarkdownContent("- ![image](img.png)");
        MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
      } else {
        MarkdownDomList list(MarkdownDomType::kUnorderedList);
        MarkdownDomListItem item;
        MarkdownDomNode paragraph(MarkdownDomType::kParagraph);
        MarkdownDomImage image;
        image.SetUrl("img.png");
        image.SetWidth(192);
        image.SetHeight(20);
        paragraph.AppendChild(&image);
        item.AppendChild(&paragraph);
        list.AppendChild(&item);
        TestMarkdownParserImpl::ConvertDomTree(document.get(), &list);
      }
      EXPECT_TRUE(loader.max_widths_.empty());
      MarkdownLayout(document.get()).Layout(200, 400, -1);
      const auto page = document->GetPage();
      EXPECT_EQ(loader.max_widths_, (std::vector<float>{192}));
      ASSERT_EQ(page->GetLineCount(), 1);
      ASSERT_EQ(page->GetRegionCount(), 1u);
      const auto* region = page->GetRegion(0);
      ASSERT_NE(region->list_marker_, nullptr);
      EXPECT_FLOAT_EQ(region->list_marker_->rect_.GetLeft(), rtl ? 195 : 0);
      EXPECT_FLOAT_EQ(region->rect_.GetLeft(), rtl ? 0 : 8);
      EXPECT_FLOAT_EQ(region->rect_.GetWidth(), 192);
      EXPECT_FLOAT_EQ(page->GetRegionRect(0).GetWidth(), 200);
    }
  }
}

TEST(MarkdownListItemLayoutTest,
     OrderedMarkerCharactersHaveSeparateSelectionBounds) {
  auto document = MakeDocument(nullptr);
  document->SetMarkdownContent("10. word");
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
  MarkdownLayout(document.get()).Layout(200, 400, -1);
  const auto page = document->GetPage();
  ASSERT_EQ(page->GetRegionCount(), 1u);
  const auto* region = page->GetRegion(0);
  ASSERT_NE(region->list_marker_, nullptr);
  const std::string prefix = "10.";
  EXPECT_EQ(document->GetContentByCharPos(0, 3), prefix);
  float previous_right = region->list_marker_->rect_.GetLeft();
  for (int i = 0; i < 3; ++i) {
    EXPECT_EQ(document->GetContentByCharPos(i, i + 1), prefix.substr(i, 1));
    const auto rects = MarkdownSelection::GetSelectionRectByCharPos(
        page.get(), i, i + 1, MarkdownSelection::RectType::kCharBounding);
    ASSERT_EQ(rects.size(), 1u);
    const auto rect = rects.front();
    EXPECT_FLOAT_EQ(rect.GetLeft(), previous_right);
    EXPECT_GT(rect.GetWidth(), 0);
    EXPECT_EQ(document->GetCharIndexByTouchPosition(
                  {rect.GetLeft() + 1, rect.GetTop() + 1}),
              i);
    previous_right = rect.GetRight();
  }
  EXPECT_LE(previous_right, region->rect_.GetLeft());
  auto number_style = document->GetStyle().ordered_list_number_.base_;
  number_style.color_ = 0xff00aa44;
  document->ApplyStyleInRange(number_style, {0, 1});
  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  MarkdownDrawer drawer(&canvas, document->GetContextPtr());
  canvas.StartPaint();
  drawer.DrawPage(*page);
  canvas.EndPaint();
  std::string colored_text;
  for (const auto& op : canvas.GetJson()[0].GetArray()) {
    if (std::string_view(op["op"].GetString()) == "glyphs" &&
        op["painter"]["fill_color"].GetUint() == number_style.color_) {
      colored_text += op["text"].GetString();
    }
  }
  EXPECT_EQ(colored_text, "1");
}

TEST(MarkdownListItemLayoutTest,
     RightToLeftStartAlignsShortTextNextToItsMarker) {
  auto document = MakeDocument(nullptr);
  auto style = document->GetStyle();
  style.unordered_list_.base_.direction_ = MarkdownDirection::kRtl;
  style.unordered_list_.base_.text_align_ = MarkdownTextAlign::kStart;
  document->SetStyle(style);
  document->SetMarkdownContent("- אב");
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
  MarkdownLayout(document.get()).Layout(200, 100, -1);
  const auto page = document->GetPage();
  ASSERT_EQ(page->GetRegionCount(), 1u);
  const auto& marker = page->GetRegion(0)->list_marker_;
  ASSERT_NE(marker, nullptr);
  const auto text = MarkdownSelection::GetSelectionClosedRectByCharPos(
      page.get(), 1, 3, MarkdownSelection::RectType::kCharBounding);
  EXPECT_FLOAT_EQ(
      text.GetRight() + style.unordered_list_marker_.block_.margin_right_,
      marker->rect_.GetLeft());
}

TEST(MarkdownListItemLayoutTest,
     NestedItemsShareTheParentBodyAndRespectTruncation) {
  RecordingImageResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.ordered_list_.indent_.indent_ = 62;
  document->SetStyle(style);
  document->SetMarkdownContent("- [x] outer\n  1. ![image](img.png)");
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
  MarkdownLayout layout(document.get());
  layout.Layout(200, 400, 1);
  ASSERT_EQ(document->GetPage()->GetRegionCount(), 1u);
  EXPECT_TRUE(loader.max_widths_.empty());
  layout.Layout(200, 400, -1);
  const auto page = document->GetPage();
  ASSERT_EQ(page->GetRegionCount(), 2u);
  const auto* outer = page->GetRegion(0);
  const auto* inner = page->GetRegion(1);
  ASSERT_NE(outer->list_marker_, nullptr);
  ASSERT_NE(inner->list_marker_, nullptr);
  EXPECT_GT(outer->rect_.GetLeft(), outer->list_marker_->rect_.GetLeft());
  EXPECT_FLOAT_EQ(inner->list_marker_->rect_.GetLeft(),
                  62 + style.ordered_list_number_.block_.margin_left_);
  ASSERT_EQ(loader.max_widths_.size(), 1u);
  EXPECT_FLOAT_EQ(loader.max_widths_.front(), 200 - inner->rect_.GetLeft());
}

TEST(MarkdownListItemLayoutTest, FirstQuotedParagraphSharesTheMarkerLine) {
  auto document = MakeDocument(nullptr);
  document->SetMarkdownContent("- > > text");
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
  MarkdownLayout(document.get()).Layout(200, 400, -1);
  const auto page = document->GetPage();
  ASSERT_EQ(page->GetRegionCount(), 1u);
  EXPECT_EQ(page->GetExtraBorderCount(), 2u);
  const auto& list = static_cast<const MarkdownPageBlockRegion&>(
      *page->GetRoot().children_.at(0));
  const auto& item =
      static_cast<const MarkdownPageBlockRegion&>(*list.children_.at(0));
  ASSERT_EQ(item.children_.size(), 1u);
  ASSERT_NE(item.marker_, nullptr);
  EXPECT_FALSE(item.standalone_marker_);
  const auto& outer =
      static_cast<const MarkdownPageBlockRegion&>(*item.children_.front());
  const auto& inner =
      static_cast<const MarkdownPageBlockRegion&>(*outer.children_.at(0));
  EXPECT_EQ(outer.border_.get(), page->GetExtraBorder(0));
  EXPECT_EQ(inner.border_.get(), page->GetExtraBorder(1));
  EXPECT_EQ(inner.children_.at(0).get(), page->GetRegion(0));
  EXPECT_EQ(item.marker_.get(), page->GetRegion(0)->list_marker_);
  EXPECT_EQ(document->GetLineTexts(), (std::vector<std::string>{"- text"}));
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
            (std::vector<std::string>{" ", "[x] code", "[ ] ", "plain"}));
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
  ASSERT_NE(region->list_marker_, nullptr);
  float bounds[4];
  const auto& marker = *region->list_marker_;
  marker.region_->GetLine(0)->GetCharBoundingRect(bounds, 0);
  const auto baseline =
      region->rect_.GetTop() + region->region_->GetLine(0)->GetLineBaseLine();
  EXPECT_FLOAT_EQ(baseline - (marker.rect_.GetTop() + bounds[1]),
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
    MarkdownLayout(document.get()).Layout(400, 400, -1);
    const auto page = document->GetPage();
    ASSERT_EQ(page->GetRegionCount(), 2u);
    EXPECT_FLOAT_EQ(page->GetRegion(0)->rect_.GetTop(), nested ? 20 : 10);
    EXPECT_FLOAT_EQ(page->GetRegion(1)->rect_.GetTop() -
                        page->GetRegion(0)->rect_.GetBottom(),
                    nested ? 32 : 16);
    EXPECT_FLOAT_EQ(elements[0]->GetSpaceAfter(), 0);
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
  MarkdownLayout(document.get()).Layout(400, 400, -1);
  const auto page = document->GetPage();
  ASSERT_EQ(page->GetRegionCount(), 3u);
  EXPECT_FLOAT_EQ(page->GetRegion(1)->rect_.GetTop() -
                      page->GetRegion(0)->rect_.GetBottom(),
                  23);
  EXPECT_FLOAT_EQ(page->GetRegion(2)->rect_.GetTop() -
                      page->GetRegion(1)->rect_.GetBottom(),
                  16);
}

TEST(MarkdownBlockLayoutTest,
     BothParsersKeepQuotesAndLayOutOnlyVisibleChildren) {
  for (bool embed : {false, true}) {
    SCOPED_TRACE(embed);
    RecordingImageResourceLoader loader;
    auto document = MakeDocument(&loader);
    auto style = document->GetStyle();
    style.quote_.block_.max_width_ = 100;
    style.quote_.block_.margin_left_ = 8;
    style.quote_.block_.padding_left_ = 6;
    style.quote_.block_.padding_right_ = 4;
    style.quote_.indent_.indent_ = 23;
    style.quote_border_line_.line_.width_ = 4;
    document->SetStyle(style);

    if (embed) {
      document->SetMarkdownContent("> > first\n> >\n> > ![fallback](invalid)");
      MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);
    } else {
      MarkdownDomNode source(MarkdownDomType::kSource);
      MarkdownDomNode outer(MarkdownDomType::kQuote),
          inner(MarkdownDomType::kQuote);
      MarkdownDomNode first(MarkdownDomType::kParagraph),
          second(MarkdownDomType::kParagraph);
      MarkdownDomRawText text(MarkdownDomType::kRawText);
      AppendText(&first, &text, "first");
      MarkdownDomImage image;
      image.SetUrl("invalid");
      image.SetAltText("fallback");
      second.AppendChild(&image);
      inner.AppendChild(&first);
      inner.AppendChild(&second);
      outer.AppendChild(&inner);
      source.AppendChild(&outer);
      TestMarkdownParserImpl::ConvertDomTree(document.get(), &source);
    }

    MarkdownLayout layout(document.get());
    layout.Layout(200, 400, 1);
    auto page = document->GetPage();
    ASSERT_EQ(document->GetParagraphs().size(), 2u);
    ASSERT_EQ(page->GetRegionCount(), 1u);
    EXPECT_TRUE(loader.max_widths_.empty());
    ASSERT_EQ(page->GetExtraBorderCount(), 2u);
    EXPECT_FLOAT_EQ(page->GetExtraBorder(0)->rect_.GetLeft(), 8);
    EXPECT_FLOAT_EQ(page->GetExtraBorder(1)->rect_.GetLeft(), 31);
    EXPECT_FLOAT_EQ(page->GetRegion(0)->rect_.GetLeft(), 41);
    EXPECT_FLOAT_EQ(page->GetExtraBorder(1)->rect_.GetBottom(),
                    page->GetRegion(0)->rect_.GetBottom());

    layout.Layout(200, 400, -1);
    page = document->GetPage();
    ASSERT_EQ(page->GetRegionCount(), 2u);
    ASSERT_EQ(loader.max_widths_.size(), 1u);
    EXPECT_FLOAT_EQ(loader.max_widths_.front(), 73);
    EXPECT_EQ(page->GetRegion(1)->element_, document->GetParagraphs().back());
    const auto rects = MarkdownSelection::GetSelectionRectByCharPos(
        page.get(), 0, 1, MarkdownSelection::RectType::kCharBounding);
    ASSERT_EQ(rects.size(), 1u);
    EXPECT_EQ(document->GetCharIndexByTouchPosition(
                  {rects[0].GetLeft() + 1, rects[0].GetTop() + 1}),
              0);
  }
}

TEST(MarkdownBlockLayoutTest, AQuoteThatDoesNotFitLeavesNoBorderOrSpacing) {
  RecordingImageResourceLoader loader;
  auto document = MakeDocument(&loader);
  auto style = document->GetStyle();
  style.quote_.block_.padding_top_ = 200;
  document->SetStyle(style);
  document->SetMarkdownContent("first\n\n> ![hidden](invalid)");
  MarkdownParserImpl::ParseMarkdown("", document.get(), nullptr);

  MarkdownLayout(document.get()).Layout(200, 100, -1);
  const auto page = document->GetPage();
  ASSERT_EQ(page->GetRegionCount(), 1u);
  EXPECT_EQ(page->GetExtraBorderCount(), 0u);
  ASSERT_EQ(page->GetRoot().children_.size(), 1u);
  EXPECT_EQ(page->GetRoot().children_.front().get(), page->GetRegion(0));
  EXPECT_FLOAT_EQ(page->GetLayoutHeight(),
                  page->GetRegion(0)->rect_.GetBottom());
  EXPECT_TRUE(loader.max_widths_.empty());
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
  ASSERT_EQ(output->GetCharCount(), 1u);
  MarkdownLayout(document.get()).Layout(400, 400, -1);
  EXPECT_FLOAT_EQ(loader.desire_width_, -1);
  EXPECT_FLOAT_EQ(loader.desire_height_, -1);
  EXPECT_EQ(output->GetCharCount(), 1u);
  EXPECT_EQ(document->GetContentByCharPos(0, 1), "fallback\n");
  EXPECT_GT(document->GetPage()->GetLayoutWidth(), 0);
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
