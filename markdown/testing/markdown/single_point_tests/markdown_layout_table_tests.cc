// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_table.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/element/markdown_context.h"
#include "markdown/layout/markdown_layout_tree.h"
#include "markdown/parser/builder/markdown_layout_table_builder.h"
#include "markdown/parser/builder/markdown_layout_tree_builder.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"

namespace serval::markdown::testing {
namespace {

class MarkdownLayoutTableTest : public ::testing::Test {
 protected:
  void SetUp() override {
    tttext::Style font;
    font.SetTextSize(10);
    style_.SetDefaultStyle(font);
    style_.SetLineHeightInPxExact(14);
  }

  LayoutParagraph* Text(LayoutTableCell* cell, std::string text) {
    auto* paragraph = tree_.AppendChild<LayoutParagraph>(cell, style_);
    MarkdownLayoutTreeBuilder::AppendText(tree_, paragraph, std::move(text));
    return paragraph;
  }

  std::shared_ptr<MarkdownContext> context_ = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree tree_;
  tttext::ParagraphStyle style_;
};

TEST_F(MarkdownLayoutTableTest, SharesColumnWidthsAndAlignsToTallestCell) {
  auto* table = tree_.AppendChild<LayoutTable>(tree_.GetRoot());
  auto* header = tree_.AppendChild<LayoutTableRow>(table, true);
  auto* body = tree_.AppendChild<LayoutTableRow>(table);
  auto append = [&](LayoutTableRow* row) {
    auto* cell = tree_.AppendChild<LayoutTableCell>(row);
    cell->box_style_.padding_ = {2, 5, 3, 5};
    return cell;
  };
  auto* a = append(header);
  auto* b = append(header);
  auto* c = append(header);
  auto* label = Text(a, "甲乙丙丁");
  auto* middle = Text(b, "甲乙丙丁甲乙丙丁甲乙丙丁甲乙");
  Text(c, "甲乙丙丁甲乙丙丁甲乙丙丁甲乙丙丁甲乙丙丁甲乙");
  auto* empty = append(body);
  empty->background_color_ = 0xff123456;
  auto* second = append(body);
  Text(second, "乙");
  auto* last = append(body);
  Text(last, "丙");

  // 290 px after padding. The 40 px column fits, leaving 125 px each.
  const auto& box = tree_.Layout({320, 200, -1, context_.get()});
  EXPECT_FALSE(box.overflow_);
  EXPECT_EQ(box.line_count_, 2);
  EXPECT_EQ(table->GetLayoutBox().border_rect_, RectF(0, 0, 320, 52));
  EXPECT_EQ(header->GetLayoutBox().border_rect_, RectF(0, 0, 320, 33));
  EXPECT_EQ(a->GetLayoutBox().border_rect_, RectF(0, 0, 50, 33));
  EXPECT_EQ(b->GetLayoutBox().border_rect_, RectF(50, 0, 135, 33));
  EXPECT_EQ(c->GetLayoutBox().border_rect_, RectF(185, 0, 135, 33));
  EXPECT_EQ(middle->GetLayoutBox().line_count_, 2);
  EXPECT_EQ(label->GetLayoutBox().border_rect_, RectF(5, 9, 40, 14));
  EXPECT_EQ(body->GetLayoutBox().border_rect_, RectF(0, 33, 320, 19));
  EXPECT_EQ(empty->GetLayoutBox().border_rect_, RectF(0, 0, 50, 19));
  EXPECT_EQ(second->GetLayoutBox().border_rect_, RectF(50, 0, 135, 19));
  EXPECT_EQ(last->GetLayoutBox().border_rect_, RectF(185, 0, 135, 19));
  auto narrow = tree_.BuildRenderTree();
  ASSERT_EQ(narrow->GetNodeCount(), 14u);
  ASSERT_EQ(narrow->GetRoot()->GetChildCount(), 2);
  const auto* header_row = narrow->GetRoot()->GetFirstChild();
  const auto* body_row = header_row->GetNext();
  ASSERT_EQ(header_row->GetChildCount(), 3);
  ASSERT_EQ(body_row->GetChildCount(), 3);
  const auto* label_cell = header_row->GetFirstChild();
  ASSERT_EQ(label_cell->GetType(), RenderNodeType::kBlock);
  EXPECT_EQ(label_cell->GetRect(), RectF(0, 0, 50, 33));
  const auto* label_node = label_cell->GetFirstChild();
  ASSERT_EQ(label_node->GetType(), RenderNodeType::kParagraph);
  EXPECT_EQ(label_node->GetRect(), RectF(5, 9, 40, 14));
  const auto* empty_node = body_row->GetFirstChild();
  EXPECT_EQ(body_row->GetRect(), RectF(0, 33, 320, 19));
  EXPECT_EQ(empty_node->GetRect(), RectF(0, 0, 50, 19));
  EXPECT_EQ(empty_node->GetPageOrigin(), (PointF{0, 33}));
  EXPECT_EQ(empty->GetCharRange().start_, 40);
  EXPECT_EQ(empty->GetCharRange().end_, 40);
  EXPECT_EQ(empty_node->GetCharRange().start_, 40);
  EXPECT_EQ(second->GetCharRange().start_, 40);
  // Wrapped cells, a short label and the last character share the row bottom.
  EXPECT_EQ(tree_.GetHeightByCharCount(1), 33);
  EXPECT_EQ(tree_.GetHeightByCharCount(15), 33);
  EXPECT_EQ(tree_.GetHeightByCharCount(40), 33);
  EXPECT_EQ(tree_.GetHeightByCharCount(41), 52);

  a->vertical_align_ = MarkdownVerticalAlign::kBottom;
  tree_.Layout({320, 200, -1, context_.get()});
  EXPECT_EQ(label->GetLayoutBox().border_rect_.GetTop(), 16);
  a->vertical_align_ = MarkdownVerticalAlign::kTop;
  tree_.Layout({320, 200, -1, context_.get()});
  EXPECT_EQ(label->GetLayoutBox().border_rect_.GetTop(), 2);
  tree_.Layout({500, 200, -1, context_.get()});
  EXPECT_EQ(table->GetLayoutBox().border_rect_, RectF(0, 0, 430, 38));
  EXPECT_EQ(tree_.GetHeightByCharCount(40), 19);
  EXPECT_EQ(middle->GetLayoutBox().line_count_, 1);
  EXPECT_EQ(label_node->GetRect(), RectF(5, 9, 40, 14));
}

TEST_F(MarkdownLayoutTableTest, SizesColumnBeforeApplyingParagraphLineLimit) {
  auto* table = tree_.AppendChild<LayoutTable>(tree_.GetRoot());
  auto* row = tree_.AppendChild<LayoutTableRow>(table);
  auto* cell = tree_.AppendChild<LayoutTableCell>(row);
  cell->box_style_.padding_ = {0, 3, 0, 2};
  auto* paragraph = Text(cell, "甲\n乙丙");
  tttext::Style large;
  large.SetTextSize(15);
  tree_.AppendChild<LayoutText>(paragraph, large, "丁戊");
  paragraph->paragraph_style_.SetMaxLines(1);
  auto* next = tree_.AppendChild<LayoutTableCell>(row);
  Text(next, "己庚");

  // Only the first line is visible, but the second requires 2 * 10 + 2 * 15.
  tree_.Layout({100, 100, -1, context_.get()});
  EXPECT_EQ(paragraph->GetLayoutBox().line_count_, 1);
  EXPECT_EQ(cell->GetLayoutBox().border_rect_, RectF(0, 0, 55, 14));
  EXPECT_EQ(next->GetLayoutBox().border_rect_, RectF(55, 0, 20, 14));
  auto render = tree_.BuildRenderTree();
  ASSERT_EQ(render->GetNodeCount(), 6u);
  const auto* row_node = render->GetRoot()->GetFirstChild();
  ASSERT_EQ(row_node->GetChildCount(), 2);
  const auto* first_cell = row_node->GetFirstChild();
  const auto* first =
      static_cast<const RenderParagraph*>(first_cell->GetFirstChild());
  EXPECT_FLOAT_EQ(first->GetParagraph()->GetMaxIntrinsicWidth(), 50);
  EXPECT_EQ(first->GetRegion()->GetLineCount(), 1u);
  // The second cell follows the laid-out line, even though both lines were
  // measured for column sizing.
  const auto end =
      static_cast<int32_t>(first->GetRegion()->GetLine(0)->GetEndCharPos());
  EXPECT_LT(end, 6);
  EXPECT_EQ(first->GetCharRange().end_, end);
  EXPECT_EQ(next->GetCharRange().start_, end);
  EXPECT_EQ(first_cell->GetNext()->GetCharRange().start_, end);
  EXPECT_EQ(row->GetCharRange().end_, end + 2);
  EXPECT_EQ(table->GetCharRange().end_, end + 2);

  paragraph->paragraph_style_.SetMaxLines(2);
  tree_.Layout({100, 100, -1, context_.get()});
  EXPECT_EQ(next->GetCharRange().start_, 6);
  EXPECT_EQ(table->GetCharRange().end_, 8);
  EXPECT_EQ(render->GetRoot()->GetCharRange().end_, end + 2);
  EXPECT_EQ(cell->GetLayoutBox().border_rect_, RectF(0, 0, 55, 28));
  EXPECT_EQ(first->GetRegion()->GetLineCount(), 1u);
}

TEST_F(MarkdownLayoutTableTest, CountsEachGridLineOnceBeforeWrappingText) {
  MarkdownStyle source{};
  source.table_.border_.border_width_ = 2;
  source.table_.table_.table_border_ = MarkdownTableBorder::kFullRect;
  source.table_.table_.table_split_ = MarkdownTableSplit::kAll;
  MarkdownLayoutTableBuilder builder(tree_, tree_.GetRoot(), source);
  auto* first = builder.AppendRow();
  auto* left = Text(builder.AppendCell(first), "甲乙");
  auto* right = Text(builder.AppendCell(first), "丙丁");
  auto* second = builder.AppendRow();
  Text(builder.AppendCell(second), "戊");
  auto* last = builder.AppendCell(second);
  Text(last, "己");

  // Two 20 px columns and two 14 px rows each need three 2 px borders.
  tree_.Layout({100, 100, -1, context_.get()});
  EXPECT_EQ(builder.GetTable()->GetLayoutBox().border_rect_,
            RectF(0, 0, 46, 34));
  EXPECT_EQ(second->GetLayoutBox().border_rect_, RectF(2, 16, 42, 16));
  EXPECT_EQ(last->GetLayoutBox().border_rect_, RectF(20, 2, 22, 14));

  // The separator leaves 19 px of text space in each column.
  tree_.Layout({44, 100, -1, context_.get()});
  EXPECT_EQ(left->GetLayoutBox().border_rect_, RectF(0, 0, 19, 28));
  EXPECT_EQ(right->GetLayoutBox().border_rect_, RectF(2, 0, 19, 28));
  EXPECT_EQ(last->GetLayoutBox().border_rect_, RectF(19, 2, 21, 14));
}

TEST_F(MarkdownLayoutTableTest, KeepsScrollViewportAndGridCoordinatesSeparate) {
  MarkdownStyle source{};
  source.table_.block_.min_width_ = 100;
  source.table_.block_.max_width_ = 120;
  source.table_.block_.padding_left_ = 3;
  source.table_.scroll_.scroll_x_ = true;
  source.table_.border_.border_width_ = 2;
  source.table_.table_.table_border_ = MarkdownTableBorder::kFullRect;
  source.table_.table_.table_split_ = MarkdownTableSplit::kAll;
  source.table_header_.base_.background_color_ = 0xff102030;
  source.table_cell_.block_.max_width_ = 20;
  MarkdownLayoutTableBuilder builder(tree_, tree_.GetRoot(), source,
                                     {MarkdownTextAlign::kCenter});
  auto* header = builder.AppendRow(true);
  auto* first = builder.AppendCell(header);
  auto* second = builder.AppendCell(header, MarkdownTextAlign::kRight);
  auto* centered = builder.AppendParagraph(first, style_);
  auto* right = builder.AppendParagraph(second, style_);
  MarkdownLayoutTreeBuilder::AppendText(tree_, centered, "甲乙丙");
  MarkdownLayoutTreeBuilder::AppendText(tree_, right, "丁");
  auto* row = builder.AppendRow();
  builder.AppendCell(row);
  auto* body = builder.AppendCell(row);
  auto* wrapped = builder.AppendParagraph(body, style_);
  MarkdownLayoutTreeBuilder::AppendText(tree_, wrapped, "甲乙丙丁戊");
  tree_.Layout({80, 100, -1, context_.get()});
  auto result = tree_.BuildRenderTree();
  auto* table = builder.GetTable();
  EXPECT_EQ(table->GetLayoutBox().border_rect_, RectF(0, 0, 80, 48));
  EXPECT_EQ(table->GetLayoutBox().scroll_width_, 107);
  EXPECT_EQ(header->GetLayoutBox().border_rect_, RectF(5, 2, 100, 14));
  EXPECT_EQ(row->GetLayoutBox().border_rect_, RectF(5, 16, 100, 30));
  EXPECT_EQ(second->GetLayoutBox().border_rect_, RectF(54, 0, 46, 14));
  EXPECT_EQ(body->GetLayoutBox().border_rect_, RectF(54, 2, 46, 28));
  EXPECT_EQ(wrapped->GetLayoutBox().line_count_, 2);
  ASSERT_NE(centered->GetFirstLine(), nullptr);
  ASSERT_NE(right->GetFirstLine(), nullptr);
  EXPECT_FLOAT_EQ(centered->GetFirstLine()->GetLineLeft(), 12);
  EXPECT_FLOAT_EQ(right->GetFirstLine()->GetLineLeft(), 34);
  ASSERT_EQ(result->GetNodeCount(), 11u);
  const auto* viewport = static_cast<const RenderBlock*>(result->GetNode(1));
  EXPECT_EQ(viewport->content_width_, 107);
  EXPECT_EQ(viewport->viewport_rect_, RectF(0, 0, 80, 48));
  const auto* grid =
      static_cast<const RenderBlock*>(viewport->GetLastChild()->GetLastChild());
  EXPECT_EQ(grid->border_width_.left_, 2);
  EXPECT_EQ(grid->GetPageOrigin(), (PointF{59, 18}));
  EXPECT_EQ(grid->GetFirstChild()->GetPageOrigin(), (PointF{61, 18}));
}

TEST_F(MarkdownLayoutTableTest, ScrollsAtNaturalWidthAndWrapsAtTableMaximum) {
  auto* table = tree_.AppendChild<LayoutTable>(tree_.GetRoot());
  table->scroll_x_ = true;
  auto* row = tree_.AppendChild<LayoutTableRow>(table);
  Text(tree_.AppendChild<LayoutTableCell>(row), "甲乙");
  auto* wide = tree_.AppendChild<LayoutTableCell>(row);
  auto* paragraph = Text(wide, "甲乙丙丁戊己庚辛");

  tree_.Layout({40, 100, -1, context_.get()});
  EXPECT_EQ(table->GetLayoutBox().border_rect_, RectF(0, 0, 40, 14));
  EXPECT_EQ(table->GetLayoutBox().scroll_width_, 100);
  EXPECT_EQ(wide->GetLayoutBox().border_rect_, RectF(20, 0, 80, 14));
  table->box_style_.max_width_ = 70;
  tree_.Layout({40, 100, -1, context_.get()});
  EXPECT_EQ(table->GetLayoutBox().border_rect_, RectF(0, 0, 40, 28));
  EXPECT_EQ(table->GetLayoutBox().scroll_width_, 70);
  EXPECT_EQ(wide->GetLayoutBox().border_rect_, RectF(20, 0, 50, 28));
  EXPECT_EQ(paragraph->GetLayoutBox().line_count_, 2);
}

TEST_F(MarkdownLayoutTableTest, AppliesRowLimitBeforeSizingAndHeightAtLayout) {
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
  context_->SetResourceLoader(&loader);
  auto* table = tree_.AppendChild<LayoutTable>(tree_.GetRoot());
  auto* first = tree_.AppendChild<LayoutTableRow>(table);
  auto* cell = tree_.AppendChild<LayoutTableCell>(first);
  auto* paragraph = Text(cell, "甲\n乙");
  auto* next = tree_.AppendChild<LayoutTableRow>(table);
  auto* other = tree_.AppendChild<LayoutTableCell>(next);
  other->box_style_.max_width_ = 40;
  auto* image = tree_.AppendChild<LayoutParagraph>(other, style_);
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree_, image, LayoutPlaceholder::InlineView{"badge"});

  const auto& clipped = tree_.Layout({80, 100, 1, context_.get()});
  EXPECT_TRUE(clipped.overflow_);
  EXPECT_EQ(clipped.line_count_, 1);
  EXPECT_EQ(paragraph->GetLayoutBox().line_count_, 2);
  EXPECT_EQ(first->GetLayoutBox().border_rect_.GetHeight(), 28);
  EXPECT_EQ(cell->GetLayoutBox().border_rect_.GetWidth(), 10);
  EXPECT_TRUE(next->IsDirty());
  EXPECT_TRUE(loader.widths_.empty());
  EXPECT_EQ(next->GetCharRange().end_, 0);
  EXPECT_EQ(table->GetCharRange().end_, 3);
  EXPECT_FALSE(tree_.Layout({80, 100, 2, context_.get()}).overflow_);
  EXPECT_EQ(image->GetCharRange().start_, 3);
  EXPECT_EQ(table->GetCharRange().end_, 4);
  EXPECT_EQ(loader.widths_, (std::vector<float>{40, 18}));
  EXPECT_EQ(next->GetLayoutBox().border_rect_.GetTop(), 28);
  loader.widths_.clear();
  // The second row contributes its intrinsic width but is never laid out.
  EXPECT_TRUE(tree_.Layout({80, 28, -1, context_.get()}).overflow_);
  EXPECT_TRUE(next->IsDirty());
  EXPECT_EQ(image->GetCharRange().start_, 0);
  EXPECT_EQ(image->GetCharRange().end_, 0);
  EXPECT_EQ(table->GetCharRange().end_, 3);
  EXPECT_EQ(loader.widths_, (std::vector<float>{40}));
  EXPECT_EQ(cell->GetLayoutBox().border_rect_.GetWidth(), 18);
  EXPECT_EQ(tree_.BuildRenderTree()->GetNodeCount(), 4u);
}

TEST_F(MarkdownLayoutTableTest, ReusesPreparedImageAtSameContentWidth) {
  class Loader final : public MockMarkdownResourceLoader {
   public:
    std::vector<float> widths_;
    std::shared_ptr<MarkdownDrawable> LoadImage(const char* src, float width,
                                                float height, float max_width,
                                                float max_height,
                                                float radius) override {
      widths_.push_back(max_width);
      return MockMarkdownResourceLoader::LoadImage(
          src, width, height, max_width, max_height, radius);
    }
  } loader;
  context_->SetResourceLoader(&loader);
  auto* table = tree_.AppendChild<LayoutTable>(tree_.GetRoot());
  auto* row = tree_.AppendChild<LayoutTableRow>(table);
  auto* cell = tree_.AppendChild<LayoutTableCell>(row);
  cell->box_style_.max_width_ = 40;
  cell->box_style_.padding_ = {2, 5, 4, 3};
  auto* p = tree_.AppendChild<LayoutParagraph>(cell, style_);
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree_, p, LayoutPlaceholder::Image{"badge", 20, 10});

  // The assigned column is 48 wide, but its content still has 40 pixels.
  table->box_style_.min_width_ = 48;
  tree_.Layout({80, 100, -1, context_.get()});
  EXPECT_EQ(p->GetLayoutBox().content_rect_.GetWidth(), 40);
  EXPECT_EQ(loader.widths_, (std::vector<float>{40}));

  loader.widths_.clear();
  table->box_style_.min_width_ = 0;
  tree_.Layout({80, 100, -1, context_.get()});
  EXPECT_EQ(p->GetLayoutBox().content_rect_.GetWidth(), 20);
  EXPECT_EQ(loader.widths_, (std::vector<float>{40, 20}));
}

TEST_F(MarkdownLayoutTableTest, OmitsEmptyTableButPreservesCellPadding) {
  auto* table = tree_.AppendChild<LayoutTable>(tree_.GetRoot());
  table->box_style_.border_width_ = {1, 1, 1, 1};
  EXPECT_EQ(tree_.Layout({80, 100}).line_count_, 0);
  EXPECT_FALSE(table->GetLayoutBox().placed_);
  auto* row = tree_.AppendChild<LayoutTableRow>(table);
  EXPECT_FALSE(tree_.Layout({80, 100}).overflow_);
  EXPECT_EQ(tree_.BuildRenderTree()->GetNodeCount(), 1u);

  auto* cell = tree_.AppendChild<LayoutTableCell>(row);
  EXPECT_FALSE(tree_.Layout({80, 100}).overflow_);
  EXPECT_FALSE(table->GetLayoutBox().placed_);
  cell->box_style_.padding_ = {1, 2, 3, 4};
  cell->background_color_ = 0xff123456;
  const auto& box = tree_.Layout({80, 100});
  EXPECT_FALSE(box.overflow_);
  EXPECT_EQ(box.line_count_, 1);
  EXPECT_EQ(table->GetLayoutBox().border_rect_, RectF(0, 0, 8, 6));
  EXPECT_EQ(cell->GetLayoutBox().border_rect_, RectF(0, 0, 6, 4));
  EXPECT_EQ(tree_.BuildRenderTree()->GetNodeCount(), 4u);
}

TEST_F(MarkdownLayoutTableTest, PreservesFractionalGridAndShortRows) {
  auto* table = tree_.AppendChild<LayoutTable>(tree_.GetRoot());
  auto* row = tree_.AppendChild<LayoutTableRow>(table);
  for (int i = 0; i < 3; ++i) {
    Text(tree_.AppendChild<LayoutTableCell>(row), "甲乙丙丁戊己");
  }
  auto* short_row = tree_.AppendChild<LayoutTableRow>(table);
  auto* first = tree_.AppendChild<LayoutTableCell>(short_row);
  auto* paragraph = Text(first, "甲");
  tree_.Layout({101, 100, -1, context_.get()});
  EXPECT_FLOAT_EQ(first->GetLayoutBox().border_rect_.GetWidth(), 101.f / 3);
  EXPECT_FLOAT_EQ(paragraph->GetLayoutBox().border_rect_.GetWidth(), 34);
  const auto* last = static_cast<const LayoutTableCell*>(row->GetLastChild());
  EXPECT_FLOAT_EQ(last->GetLayoutBox().border_rect_.GetRight(), 101);
  EXPECT_EQ(short_row->GetLayoutBox().border_rect_.GetWidth(), 101);
}

TEST_F(MarkdownLayoutTableTest, StopsWhenCellInsetsConsumeAvailableWidth) {
  auto* table = tree_.AppendChild<LayoutTable>(tree_.GetRoot());
  auto* row = tree_.AppendChild<LayoutTableRow>(table);
  auto* cell = tree_.AppendChild<LayoutTableCell>(row);
  cell->box_style_.padding_ = {1, 5, 1, 5};
  cell->box_style_.border_width_.left_ = 2;
  auto* text = Text(cell, "甲");
  EXPECT_FALSE(tree_.Layout({50, 80, -1, context_.get()}).overflow_);
  EXPECT_TRUE(tree_.Layout({12, 80, -1, context_.get()}).overflow_);
  EXPECT_TRUE(text->IsDirty());
  EXPECT_FALSE(row->GetLayoutBox().placed_);
  EXPECT_EQ(tree_.BuildRenderTree()->GetNodeCount(), 1u);
}

}  // namespace
}  // namespace serval::markdown::testing
