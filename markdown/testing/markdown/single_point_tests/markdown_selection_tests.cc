// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_selection.h"

#include <memory>
#include <string_view>

#include "gtest/gtest.h"
#include "markdown/draw/markdown_drawer.h"
#include "markdown/layout/markdown_layout.h"
#include "markdown/parser/impl/markdown_parser_impl.h"
#include "markdown/style/markdown_style_reader.h"
#include "markdown/view/markdown_view_gesture.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_canvas.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"

namespace serval::markdown {
namespace {
using Type = MarkdownSelection::CharRangeType;

class MarkdownSelectionTest : public ::testing::Test {
 protected:
  void SetUp() override {
    document_->SetStyle(MarkdownStyleReader::ReadStyle(
        {}, &loader_, document_->GetContextPtr()));
  }

  std::shared_ptr<MarkdownPage> Layout(std::string_view text,
                                       float width = 300) {
    document_->SetMaxSize(width, 500);
    document_->SetMarkdownContent(text);
    MarkdownParserImpl::ParseMarkdown("", document_.get());
    MarkdownLayout layout(document_.get());
    layout.Layout(width, 500, -1);
    return document_->GetPage();
  }

  testing::MockMarkdownResourceLoader loader_;
  std::shared_ptr<MarkdownDocument> document_ =
      std::make_shared<MarkdownDocument>(
          testing::CreateTestMarkdownSharedContext(), &loader_);
};

PointF CellPoint(MarkdownPageTableRegion* region, int row, int column) {
  const auto& rect = region->table_->GetCell(row, column).cell_rect_;
  return {region->rect_.GetLeft() + rect.GetLeft() + 1,
          region->rect_.GetTop() + rect.GetTop() + 1};
}

TEST_F(MarkdownSelectionTest, EmptyCellsHavePositionsButNoHit) {
  auto page = Layout("ABC\n\n|H|I|J|\n|-|-|-|\n|D| |E|\n|F|G|\n");
  ASSERT_EQ(page->GetRegionCount(), 2u);
  ASSERT_EQ(page->GetRegion(1)->element_->GetType(),
            MarkdownElementType::kTable);
  auto* table = static_cast<MarkdownPageTableRegion*>(page->GetRegion(1));
  ASSERT_EQ(table->table_->GetRowCount(), 3);
  ASSERT_EQ(table->table_->GetColumnCount(), 3);
  MarkdownViewGesture gesture;
  gesture.SetDocument(document_);
  gesture.SetEnableSelection(true);
  auto check = [&](PointF point, int expected) {
    const auto range =
        MarkdownSelection::GetCharRangeByPoint(page.get(), point, Type::kChar);
    EXPECT_EQ(range.start_, expected);
    EXPECT_EQ(range.end_, expected);
    EXPECT_EQ(document_->GetCharIndexByTouchPosition(point), -1);
    EXPECT_EQ(gesture.GetCharIndexByPosition(point), -1);
    EXPECT_FALSE(gesture.OnLongPress(point, GestureEventType::kDown));
  };
  check(CellPoint(table, 1, 1), 7);
  check(CellPoint(table, 2, 2), 10);
}

TEST_F(MarkdownSelectionTest, CellWithoutLayoutKeepsItsParagraphRange) {
  auto page = Layout("|A|BC|\n|-|-|\n|D|E|\n");
  ASSERT_EQ(page->GetRegionCount(), 1u);
  ASSERT_EQ(page->GetRegion(0)->element_->GetType(),
            MarkdownElementType::kTable);
  auto* table = static_cast<MarkdownPageTableRegion*>(page->GetRegion(0));
  EXPECT_EQ(document_->GetContentByCharPos(1, 2), " B");
  auto& cell = table->table_->GetCell(0, 1);
  ASSERT_NE(cell.region_, nullptr);
  cell.region_.reset();
  const auto point = CellPoint(table, 0, 1);
  for (auto type : {Type::kChar, Type::kWord, Type::kSentence}) {
    auto range =
        MarkdownSelection::GetCharRangeByPoint(page.get(), point, type);
    EXPECT_EQ(range.start_, range.end_);
  }
  const auto paragraph = MarkdownSelection::GetCharRangeByPoint(
      page.get(), point, Type::kParagraph);
  EXPECT_EQ(paragraph.start_, 1);
  EXPECT_EQ(paragraph.end_, 3);
}

TEST_F(MarkdownSelectionTest, MissingLayoutDoesNotActivateFirstItem) {
  const PointF point{1, 1};
  EXPECT_EQ(document_->GetTextClickRangeByTouchPosition(point), nullptr);
  auto page = Layout("[A](https://example.com)");
  ASSERT_EQ(page->GetRegionCount(), 1u);
  ASSERT_EQ(document_->GetCharIndexByTouchPosition(point), 0);
  ASSERT_NE(document_->GetLinkByTouchPosition(point), nullptr);
  static_cast<MarkdownPageParagraphRegion*>(page->GetRegion(0))
      ->region_.reset();
  EXPECT_EQ(document_->GetCharIndexByTouchPosition(point), -1);
  EXPECT_EQ(document_->GetLinkByTouchPosition(point), nullptr);

  page = Layout("![image](asset)");
  ASSERT_EQ(page->GetRegionCount(), 1u);
  ASSERT_EQ(document_->GetImageByTouchPosition(point), "asset");
  static_cast<MarkdownPageParagraphRegion*>(page->GetRegion(0))
      ->region_.reset();
  EXPECT_TRUE(document_->GetImageByTouchPosition(point).empty());
}

TEST_F(MarkdownSelectionTest, ScrolledWrappedLineUsesParagraphOffset) {
  auto page = Layout("A\n\nBCDEFGHIJKLMNOPQRSTUVWXYZ", 60);
  ASSERT_EQ(page->GetRegionCount(), 2u);
  EXPECT_EQ(document_->GetContentByCharPos(1, 2), "\nB");
  auto* region = static_cast<MarkdownPageParagraphRegion*>(page->GetRegion(1));
  ASSERT_GT(region->region_->LineCount(), 1u);
  const int index = region->element_->GetCharStart() +
                    region->region_->Line(1).start_char + 1;
  region->scroll_x_ = true;
  region->scroll_x_view_rect_ = region->rect_;
  region->scroll_x_offset_ = -6;
  auto rects = MarkdownSelection::GetSelectionRectByCharPos(page.get(), index,
                                                            index + 1);
  ASSERT_EQ(rects.size(), 1u);
  const auto& rect = rects.front();
  const PointF point{rect.GetLeft() + rect.GetWidth() / 4,
                     rect.GetTop() + rect.GetHeight() / 2};
  EXPECT_EQ(document_->GetCharIndexByTouchPosition(point), index);
}

TEST_F(MarkdownSelectionTest, UnicodeSelectionSurvivesReparse) {
  auto page = Layout("A😀B");
  ASSERT_EQ(page->GetRegionCount(), 1u);
  EXPECT_EQ(MarkdownSelection::GetPageCharCount(page.get()), 3);
  EXPECT_EQ(document_->GetContentByCharPos(1, 2), "😀");
  auto rects = MarkdownSelection::GetSelectionRectByCharPos(page.get(), 1, 2);
  ASSERT_EQ(rects.size(), 1u);
  const auto& rect = rects.front();
  EXPECT_GT(rect.GetWidth(), 0);
  EXPECT_EQ(document_->GetCharIndexByTouchPosition(
                {rect.GetLeft() + rect.GetWidth() / 2,
                 rect.GetTop() + rect.GetHeight() / 2}),
            1);
  Layout("replacement");
  EXPECT_EQ(MarkdownSelection::GetContentByCharPos(page.get(), 0, 3), "A😀B\n");
  testing::MockMarkdownCanvas canvas(&loader_);
  MarkdownDrawer drawer(&canvas, document_->GetContextPtr());
  canvas.StartPaint();
  drawer.DrawPage(*page);
  canvas.EndPaint();
  EXPECT_EQ(canvas.Status(), TEXTRA_STATUS_OK);
  ASSERT_FALSE(canvas.GetJson().Empty());
  bool drew_text = false;
  for (const auto& op : canvas.GetJson()[0].GetArray()) {
    if (std::string_view(op["op"].GetString()) == "glyphs")
      drew_text = true;
  }
  EXPECT_TRUE(drew_text);
}
}  // namespace
}  // namespace serval::markdown
