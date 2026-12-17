// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_block.h"

#include <algorithm>
#include <memory>

#include "gtest/gtest.h"
#include "markdown/layout/markdown_layout_tree.h"
#include "markdown/parser/builder/markdown_layout_tree_builder.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_shaper.h"

namespace serval::markdown {
namespace {

class TestParagraph final : public LayoutParagraph {
 public:
  TestParagraph(float width, float height, int32_t lines, bool overflow = false)
      : result_{width, height, lines, overflow} {}

  LayoutConstraints limits_{};
  int calls_{0};

 private:
  LayoutContent MeasureContent(const LayoutConstraints& limits) override {
    limits_ = limits;
    ++calls_;
    return result_;
  }

  LayoutContent result_;
};

class TestTable final : public LayoutTable {
 private:
  LayoutContent MeasureContent(const LayoutConstraints& limits) override {
    return {limits.width_, 20, 1};
  }
};

}  // namespace

TEST(MarkdownLayoutBlockTest, DispatchesCustomBlockWithoutATypeTag) {
  class HalfWidthBlock final : public LayoutBlock {
    LayoutContent MeasureContent(const LayoutConstraints& limits) override {
      return {limits.width_ / 2, 9, 1};
    }
  };

  MarkdownLayoutTree tree;
  auto* child = tree.AppendChild<HalfWidthBlock>(tree.GetRoot());
  auto* sibling = tree.AppendChild<TestParagraph>(tree.GetRoot(), 20, 7, 1);
  tree.Layout({80, 40, 2});
  EXPECT_EQ(child->GetType(), LayoutNodeType::kBlock);
  EXPECT_EQ(child->GetLayoutBox().content_rect_, RectF::MakeWH(40, 9));
  EXPECT_EQ(sibling->GetLayoutBox().border_rect_, RectF(0, 9, 20, 7));
  EXPECT_EQ(sibling->limits_.remaining_lines_, 1);
  EXPECT_EQ(sibling->limits_.height_, 31);
  EXPECT_EQ(sibling->calls_, 1);
}

TEST(MarkdownLayoutBlockTest, EmptyRootAndExactFitSeparatorDoNotOverflow) {
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  EXPECT_FALSE(tree.Layout({0, 80}).overflow_);
  EXPECT_FALSE(tree.Layout({80, 0}).overflow_);
  EXPECT_FALSE(tree.Layout({80, 80, 0}).overflow_);
  auto* split = tree.AppendChild<LayoutSplit>(root);
  split->line_style_.width_ = 2;
  auto box = tree.Layout({80, 2});
  EXPECT_EQ(split->GetLayoutBox().border_rect_, RectF::MakeWH(80, 2));
  EXPECT_EQ(split->GetLayoutBox().content_rect_, RectF::MakeWH(80, 2));
  EXPECT_EQ(box.line_count_, 0);
  EXPECT_FALSE(box.overflow_);
  EXPECT_TRUE(tree.Layout({80, 1}).overflow_);
  EXPECT_FALSE(split->GetLayoutBox().placed_);
  EXPECT_EQ(tree.BuildRenderTree()->GetNodeCount(), 1u);
  root->box_style_.padding_.top_ = 4;
  const auto& clipped = tree.Layout({80, 2});
  EXPECT_TRUE(clipped.overflow_);
  EXPECT_EQ(clipped.border_rect_, RectF::MakeWH(0, 2));
}

TEST(MarkdownLayoutBlockTest, SplitUsesContentHeightAndLeavesLinesForText) {
  MarkdownLayoutTree tree;
  auto* split = tree.AppendChild<LayoutSplit>(tree.GetRoot());
  split->line_style_.width_ = 2.5f;
  split->box_style_.padding_ = {3, 4, 5, 6};
  auto* text = tree.AppendChild<TestParagraph>(tree.GetRoot(), 30, 10, 1);
  const auto& box = tree.Layout({100, 21, 1});
  EXPECT_EQ(split->GetLayoutBox().content_rect_, RectF(6, 3, 90, 2.5f));
  EXPECT_EQ(split->GetLayoutBox().border_rect_, RectF::MakeWH(100, 10.5f));
  EXPECT_EQ(text->limits_.remaining_lines_, 1);
  EXPECT_EQ(text->limits_.height_, 10.5f);
  EXPECT_EQ(text->GetLayoutBox().border_rect_.GetTop(), 10.5f);
  EXPECT_EQ(box.line_count_, 1);
  EXPECT_FALSE(box.overflow_);

  EXPECT_TRUE(tree.Layout({100, 10, 1}).overflow_);
  EXPECT_FALSE(split->GetLayoutBox().placed_);
  EXPECT_EQ(text->calls_, 1);
  EXPECT_EQ(tree.BuildRenderTree()->GetNodeCount(), 1u);
}

TEST(MarkdownLayoutBlockTest, DisabledSplitsHaveNoStrokeOrContentHeight) {
  MarkdownLayoutTree tree;
  MarkdownSplitStyle style{};
  style.border_ = {MarkdownBorderType::kNone, 0xff123456u, 4, 0};
  auto* disabled =
      MarkdownLayoutTreeBuilder::AppendSplit(tree, tree.GetRoot(), style);
  style.border_ = {MarkdownBorderType::kSolid, 0xff123456u, 0, 0};
  auto* zero =
      MarkdownLayoutTreeBuilder::AppendSplit(tree, tree.GetRoot(), style);
  const auto& box = tree.Layout({80, 2});
  EXPECT_EQ(box.content_rect_.GetHeight(), 0);
  EXPECT_FALSE(box.overflow_);
  EXPECT_FALSE(disabled->GetLayoutBox().placed_);
  EXPECT_FALSE(zero->GetLayoutBox().placed_);
  EXPECT_EQ(tree.BuildRenderTree()->GetNodeCount(), 1u);
}

TEST(MarkdownLayoutBlockTest, PassesRemainingLimitsAndSkipsHiddenSiblings) {
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  auto* first = tree.AppendChild<TestParagraph>(root, 30, 12, 1);
  auto* quote = tree.AppendChild<LayoutQuote>(root);
  quote->box_style_.padding_ = {2, 3, 4, 5};
  auto* second = tree.AppendChild<TestParagraph>(quote, 40, 10, 1);
  auto* last = tree.AppendChild<TestParagraph>(root, 20, 8, 1);

  const auto& box = tree.Layout({100, 40, 2});
  EXPECT_EQ(second->limits_.width_, 92);
  EXPECT_EQ(second->limits_.height_, 22);
  EXPECT_EQ(second->limits_.remaining_lines_, 1);
  EXPECT_EQ(box.border_rect_, RectF::MakeWH(100, 28));
  EXPECT_EQ(box.line_count_, 2);
  EXPECT_TRUE(box.overflow_);
  EXPECT_EQ(quote->GetLayoutBox().border_rect_, RectF(0, 12, 100, 16));
  EXPECT_EQ(second->GetLayoutBox().border_rect_, RectF(5, 2, 40, 10));
  EXPECT_FALSE(last->GetLayoutBox().placed_);
  EXPECT_TRUE(last->IsDirty());
  EXPECT_EQ(first->calls_, 1);
  EXPECT_EQ(second->calls_, 1);
  EXPECT_EQ(last->calls_, 0);
}

TEST(MarkdownLayoutBlockTest, MeasuresPartiallyVisibleChildOncePerLayout) {
  class Lines final : public LayoutParagraph {
   public:
    int calls_{0};
    LayoutConstraints limits_{};

   private:
    LayoutContent MeasureContent(const LayoutConstraints& limits) override {
      ++calls_;
      limits_ = limits;
      int lines = std::min(3, static_cast<int>(limits.height_ / 10));
      if (limits.remaining_lines_ >= 0) {
        lines = std::min(lines, limits.remaining_lines_);
      }
      return {limits.width_, lines * 10.f, lines, lines < 3};
    }
  };

  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  auto* first = tree.AppendChild<TestParagraph>(root, 25, 10, 1);
  first->space_after_ = 2;
  auto* quote = tree.AppendChild<LayoutQuote>(root);
  quote->box_style_.margin_.top_ = 3;
  quote->box_style_.padding_ = {1, 2, 3, 4};
  auto* middle = tree.AppendChild<Lines>(quote);
  middle->box_style_.padding_ = {2, 0, 1, 0};
  auto* tail = tree.AppendChild<TestParagraph>(root, 20, 10, 1);
  const auto& box = tree.Layout({100, 45, 6});
  EXPECT_EQ(middle->calls_, 1);
  EXPECT_EQ(middle->limits_.width_, 94);
  EXPECT_EQ(middle->limits_.height_, 23);
  EXPECT_EQ(middle->limits_.remaining_lines_, 5);
  EXPECT_EQ(middle->GetLayoutBox().line_count_, 2);
  EXPECT_EQ(quote->GetLayoutBox().border_rect_, RectF(0, 15, 100, 27));
  EXPECT_EQ(box.border_rect_, RectF::MakeWH(100, 42));
  EXPECT_EQ(box.line_count_, 3);
  EXPECT_TRUE(box.overflow_);
  EXPECT_FALSE(tail->GetLayoutBox().placed_);
  EXPECT_EQ(first->calls_, 1);
  EXPECT_EQ(tail->calls_, 0);

  tree.Layout({100, 100, 2});
  EXPECT_EQ(middle->calls_, 2);
  EXPECT_EQ(middle->limits_.height_, 78);
  EXPECT_EQ(middle->limits_.remaining_lines_, 1);
  EXPECT_EQ(middle->GetLayoutBox().line_count_, 1);
  EXPECT_FALSE(tail->GetLayoutBox().placed_);

  // The first paragraph now consumes the entire line budget.
  tree.Layout({100, 100, 1});
  EXPECT_EQ(middle->calls_, 2);
  EXPECT_FALSE(middle->GetLayoutBox().placed_);
  EXPECT_EQ(tail->calls_, 0);
}

TEST(MarkdownLayoutBlockTest, TruncatesParagraphWithoutChangingOldTree) {
  auto context = testing::CreateTestMarkdownSharedContext();
  MarkdownLayoutTree tree;
  tree.AppendChild<TestParagraph>(tree.GetRoot(), 50, 10, 1);
  auto* text = tree.AppendChild<LayoutParagraph>(tree.GetRoot());
  text->paragraph_style_.SetMaxLines(3);
  MarkdownLayoutTreeBuilder::AppendText(tree, text, "first\nsecond\nthird")
      ->style_.SetTextSize(16);
  tree.Layout({160, 200, -1, context.get()});
  auto full = tree.BuildRenderTree();
  ASSERT_EQ(full->GetNodeCount(), 2u);
  const auto* original = static_cast<const RenderParagraph*>(full->GetNode(1));
  ASSERT_EQ(original->GetRegion()->GetLineCount(), 3u);

  EXPECT_TRUE(tree.Layout({160, 200, 1, context.get()}).overflow_);
  EXPECT_TRUE(text->IsDirty());
  EXPECT_FALSE(text->GetLayoutBox().placed_);
  EXPECT_EQ(tree.BuildRenderTree()->GetNodeCount(), 1u);
  EXPECT_TRUE(tree.Layout({160, 200, 2, context.get()}).overflow_);
  auto clipped = tree.BuildRenderTree();
  ASSERT_EQ(clipped->GetNodeCount(), 2u);
  const auto* visible =
      static_cast<const RenderParagraph*>(clipped->GetNode(1));
  EXPECT_NE(original->GetParagraph(), visible->GetParagraph());
  EXPECT_EQ(original->GetRegion()->GetLine(0)->GetParagraph(),
            original->GetParagraph());
  EXPECT_EQ(visible->GetRegion()->GetLineCount(), 1u);
  EXPECT_EQ(text->paragraph_style_.GetMaxLines(), 3u);
  EXPECT_EQ(text->GetLayoutBox().line_count_, 1);
  EXPECT_EQ(visible->GetRect().GetHeight(),
            visible->GetRegion()->GetLayoutedHeight());
  EXPECT_EQ(original->GetRegion()->GetLineCount(), 3u);
  EXPECT_FALSE(tree.Layout({160, 200, -1, context.get()}).overflow_);
  EXPECT_EQ(text->GetLayoutBox().line_count_, 3);
  EXPECT_EQ(visible->GetRegion()->GetLineCount(), 1u);
}

TEST(MarkdownLayoutBlockTest, ParentPositionsSubtreeWithoutMovingItsContents) {
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  root->box_style_.padding_ = {2, 0, 0, 5};
  auto* first = tree.AppendChild<TestParagraph>(root, 20, 10, 1);
  first->box_style_.margin_.bottom_ = 6;
  auto* group = tree.AppendChild<LayoutBlock>(root);
  group->box_style_.margin_ = {4, 0, 0, 3};
  group->box_style_.border_width_.top_ = 2;
  auto* inner = tree.AppendChild<TestParagraph>(group, 30, 9, 1);
  inner->box_style_.padding_.left_ = 1;

  auto standalone = group->Layout({95, 80});
  auto inner_rect = inner->GetLayoutBox().border_rect_;
  tree.Layout({100, 100});
  const auto& placed = group->GetLayoutBox();
  EXPECT_EQ(standalone.border_rect_, RectF(3, 4, 92, 11));
  EXPECT_EQ(placed.border_rect_, RectF(8, 18, 92, 11));
  EXPECT_EQ(inner->GetLayoutBox().border_rect_, RectF(0, 2, 31, 9));
  EXPECT_EQ(inner->GetLayoutBox().border_rect_, inner_rect);
}

TEST(MarkdownLayoutBlockTest, ResolvesNestedBoxesInParentCoordinates) {
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  root->box_style_.padding_ = {3, 7, 5, 11};
  auto* quote = tree.AppendChild<LayoutQuote>(root);
  quote->indent_ = 7;
  quote->box_style_.margin_ = {4, 8, 9, 6};
  quote->box_style_.padding_ = {2, 3, 5, 4};
  quote->box_style_.border_width_ = {1, 2, 3, 1};
  quote->box_style_.max_width_ = 90;
  auto* paragraph = tree.AppendChild<TestParagraph>(quote, 54, 17, 1);
  paragraph->box_style_.margin_ = {6, 5, 7, 8};
  paragraph->box_style_.padding_ = {1, 2, 3, 4};
  paragraph->space_after_ = 10;
  MarkdownLayoutTreeBuilder::AppendText(tree, paragraph, "text");
  MarkdownLayoutTreeBuilder::AppendPlaceholder(tree, paragraph,
                                               LayoutPlaceholder::Image{});

  auto root_box = tree.Layout({150, 110});
  EXPECT_EQ(paragraph->calls_, 1);
  EXPECT_EQ(paragraph->limits_.width_, 71);
  EXPECT_EQ(paragraph->limits_.height_, 77);
  EXPECT_EQ(paragraph->limits_.remaining_lines_, -1);

  EXPECT_EQ(root_box.border_rect_, RectF::MakeWH(139, 57));
  EXPECT_EQ(root_box.line_count_, 1);
  const auto& quote_box = quote->GetLayoutBox();
  // Bottom padding keeps the paragraph's bottom margin inside the quote.
  EXPECT_EQ(quote_box.border_rect_, RectF(17, 7, 107, 45));
  EXPECT_EQ(quote_box.content_rect_, RectF(12, 3, 73, 34));
  const auto& paragraph_box = paragraph->GetLayoutBox();
  EXPECT_EQ(paragraph_box.border_rect_, RectF(20, 9, 60, 21));
  EXPECT_EQ(paragraph_box.content_rect_, RectF(4, 1, 54, 17));
}

TEST(MarkdownLayoutBlockTest, CollapsesOnlyMarginsBetweenSiblings) {
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  auto* first = tree.AppendChild<LayoutSplit>(root);
  first->line_style_.width_ = 3;
  first->box_style_.margin_ = {2, 0, 10, 0};
  first->space_after_ = 4;
  auto* list =
      tree.AppendChild<LayoutBlock>(root, MarkdownSyntaxType::kOrderedList);
  list->box_style_.margin_ = {3, 0, 2, 0};
  auto* item = tree.AppendChild<LayoutListItem>(list);
  auto* paragraph = tree.AppendChild<TestParagraph>(item, 30, 10, 1);
  paragraph->box_style_.margin_ = {5, 0, 7, 0};
  paragraph->space_after_ = 3;
  auto* last = tree.AppendChild<LayoutSplit>(root);
  last->box_style_.margin_ = {6, 0, 50, 0};
  last->line_style_.width_ = 2;
  last->space_after_ = 11;

  const auto& box = tree.Layout({120, 49});
  EXPECT_FALSE(box.overflow_);
  EXPECT_EQ(first->GetLayoutBox().border_rect_, RectF(0, 2, 120, 3));
  const auto& list_box = list->GetLayoutBox();
  // 5 + 4 + max(10, 3)
  EXPECT_EQ(list_box.border_rect_, RectF(0, 19, 120, 22));
  EXPECT_EQ(list_box.margin_.top_, 3);
  EXPECT_EQ(list_box.margin_.bottom_, 2);
  EXPECT_EQ(list_box.space_after_, 0);
  EXPECT_EQ(item->GetLayoutBox().border_rect_, RectF(0, 0, 120, 22));
  EXPECT_EQ(paragraph->GetLayoutBox().border_rect_.GetTop(), 5);
  // 41 + max(2, 6)
  EXPECT_EQ(last->GetLayoutBox().border_rect_, RectF(0, 47, 120, 2));
  EXPECT_EQ(box.border_rect_.GetHeight(), 49);
}

TEST(MarkdownLayoutBlockTest, EmptyBlockSeparatesAdjacentMarginPairs) {
  MarkdownLayoutTree tree;
  auto* first = tree.AppendChild<TestParagraph>(tree.GetRoot(), 30, 10, 1);
  first->box_style_.margin_.bottom_ = 6;
  auto* empty = tree.AppendChild<LayoutBlock>(tree.GetRoot());
  empty->box_style_.margin_ = {8, 0, 10, 0};
  auto* last = tree.AppendChild<TestParagraph>(tree.GetRoot(), 30, 5, 1);
  last->box_style_.margin_.top_ = 4;

  // 10 + max(6, 8) + max(10, 4)
  EXPECT_FALSE(tree.Layout({80, 33}).overflow_);
  EXPECT_FALSE(empty->GetLayoutBox().placed_);
  EXPECT_EQ(last->GetLayoutBox().border_rect_.GetTop(), 28);
  EXPECT_EQ(last->limits_.height_, 5);

  empty->box_style_.margin_ = {};
  EXPECT_FALSE(tree.Layout({80, 25}).overflow_);
  EXPECT_EQ(last->GetLayoutBox().border_rect_.GetTop(), 20);

  // Stop at the first exhausted gap, even if a later margin is negative.
  empty->box_style_.margin_.bottom_ = 3;
  last->box_style_.margin_.top_ = -8;
  EXPECT_TRUE(tree.Layout({80, 16}).overflow_);
  EXPECT_TRUE(empty->IsDirty());
  EXPECT_TRUE(last->IsDirty());
}

TEST(MarkdownLayoutBlockTest, ScrollContainerKeepsChildMarginsInside) {
  MarkdownLayoutTree tree;
  auto* group = tree.AppendChild<LayoutBlock>(tree.GetRoot());
  group->scroll_x_ = true;
  group->box_style_.margin_ = {3, 0, 4, 0};
  auto* text = tree.AppendChild<TestParagraph>(group, 30, 10, 1);
  text->box_style_.margin_ = {5, 0, 6, 0};
  auto* last = tree.AppendChild<TestParagraph>(tree.GetRoot(), 30, 5, 1);
  last->box_style_.margin_.top_ = 7;

  EXPECT_FALSE(tree.Layout({80, 36}).overflow_);
  EXPECT_EQ(group->GetLayoutBox().border_rect_, RectF(0, 3, 80, 21));
  EXPECT_EQ(text->GetLayoutBox().border_rect_.GetTop(), 5);
  EXPECT_EQ(last->GetLayoutBox().border_rect_.GetTop(), 31);
}

TEST(MarkdownLayoutBlockTest, CollapsesSignedSiblingMargins) {
  MarkdownLayoutTree tree;
  auto* first = tree.AppendChild<TestParagraph>(tree.GetRoot(), 30, 10, 1);
  first->box_style_.margin_.bottom_ = 12;
  auto* middle = tree.AppendChild<TestParagraph>(tree.GetRoot(), 30, 10, 1);
  middle->box_style_.margin_ = {-6, 0, -5, 0};
  auto* last = tree.AppendChild<TestParagraph>(tree.GetRoot(), 30, 5, 1);
  last->box_style_.margin_.top_ = -3;

  EXPECT_FALSE(tree.Layout({80, 27}).overflow_);
  EXPECT_EQ(middle->GetLayoutBox().border_rect_.GetTop(), 16);
  EXPECT_EQ(middle->limits_.height_, 11);
  EXPECT_EQ(last->GetLayoutBox().border_rect_.GetTop(), 21);
  EXPECT_EQ(last->limits_.height_, 6);

  // The middle block now fills the height before the next negative margin.
  EXPECT_TRUE(tree.Layout({80, 26}).overflow_);
  EXPECT_TRUE(middle->GetLayoutBox().placed_);
  EXPECT_TRUE(last->IsDirty());
  EXPECT_EQ(last->calls_, 1);
}

TEST(MarkdownLayoutBlockTest, ParentAndFirstChildConsumeSeparateMargins) {
  MarkdownLayoutTree tree;
  auto* group = tree.AppendChild<LayoutBlock>(tree.GetRoot());
  group->box_style_.margin_.top_ = 3;
  auto* split = tree.AppendChild<LayoutSplit>(group);
  split->box_style_.margin_.top_ = 5;
  split->line_style_.width_ = 2;
  auto* text = tree.AppendChild<TestParagraph>(group, 30, 10, 1);

  EXPECT_FALSE(tree.Layout({80, 20, 1}).overflow_);
  EXPECT_EQ(group->GetLayoutBox().border_rect_, RectF(0, 3, 80, 17));
  EXPECT_EQ(split->GetLayoutBox().border_rect_.GetTop(), 5);
  EXPECT_EQ(text->limits_.height_, 10);
  EXPECT_EQ(text->calls_, 1);
  EXPECT_TRUE(tree.Layout({80, 9}).overflow_);
  EXPECT_FALSE(group->GetLayoutBox().placed_);
  EXPECT_FALSE(split->GetLayoutBox().placed_);
  EXPECT_EQ(text->calls_, 1);
}

TEST(MarkdownLayoutBlockTest, OverlappingSplitsDoNotBecomeAnEmptyGroup) {
  MarkdownLayoutTree tree;
  auto* group = tree.AppendChild<LayoutBlock>(tree.GetRoot());
  auto* first = tree.AppendChild<LayoutSplit>(group);
  auto* second = tree.AppendChild<LayoutSplit>(group);
  first->line_style_.width_ = 2;
  second->line_style_.width_ = 2;
  second->box_style_.margin_.top_ = -4;

  EXPECT_FALSE(tree.Layout({80, 10}).overflow_);
  EXPECT_EQ(group->GetLayoutBox().border_rect_.GetHeight(), 0);
  EXPECT_TRUE(group->GetLayoutBox().placed_);
  EXPECT_EQ(second->GetLayoutBox().border_rect_.GetTop(), -2);
  auto rendered = tree.BuildRenderTree();
  ASSERT_EQ(rendered->GetNodeCount(), 3u);
  EXPECT_EQ(rendered->GetRoot()->GetChildCount(), 2);
  EXPECT_EQ(rendered->GetRoot()->GetLastChild()->GetRect().GetTop(), -2);
}

TEST(MarkdownLayoutBlockTest, LastChildBottomMarginStaysInsideGroup) {
  MarkdownLayoutTree tree;
  auto* group = tree.AppendChild<LayoutBlock>(tree.GetRoot());
  group->box_style_.margin_.bottom_ = 3;
  auto* text = tree.AppendChild<TestParagraph>(group, 30, 10, 1);
  text->box_style_.margin_.bottom_ = 5;

  EXPECT_FALSE(tree.Layout({80, 15, 1}).overflow_);
  EXPECT_EQ(group->GetLayoutBox().margin_.bottom_, 3);
  EXPECT_EQ(group->GetLayoutBox().border_rect_.GetHeight(), 15);
  EXPECT_TRUE(tree.Layout({80, 14, 1}).overflow_);
  EXPECT_EQ(group->GetLayoutBox().border_rect_.GetHeight(), 14);
  EXPECT_TRUE(text->GetLayoutBox().placed_);
}

TEST(MarkdownLayoutBlockTest, StopsAtHeightOrLineLimitWhenNodesRemain) {
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  auto* first = tree.AppendChild<TestParagraph>(root, 50, 20, 2);
  auto* quote = tree.AppendChild<LayoutQuote>(root);
  auto* second = tree.AppendChild<TestParagraph>(quote, 40, 10, 1);
  auto full = tree.Layout({90, 30, 3});
  EXPECT_EQ(first->limits_.remaining_lines_, 3);
  EXPECT_EQ(second->limits_.remaining_lines_, 1);
  EXPECT_EQ(full.line_count_, 3);
  EXPECT_FALSE(full.overflow_);

  auto* group = tree.AppendChild<LayoutBlock>(root);
  auto* hidden = tree.AppendChild<TestParagraph>(group, 40, 10, 1);
  EXPECT_TRUE(tree.Layout({90, 30}).overflow_);
  EXPECT_TRUE(group->IsDirty());
  EXPECT_EQ(hidden->calls_, 0);
  EXPECT_TRUE(hidden->IsDirty());
  EXPECT_FALSE(group->GetLayoutBox().placed_);

  auto* extra = tree.AppendChild<TestParagraph>(quote, 40, 10, 1);
  auto clipped = tree.Layout({90, 60, 3});
  EXPECT_EQ(extra->calls_, 0);
  EXPECT_TRUE(clipped.overflow_);
  const auto& quote_box = quote->GetLayoutBox();
  EXPECT_TRUE(quote_box.overflow_);
  EXPECT_TRUE(second->GetLayoutBox().placed_);
  EXPECT_FALSE(extra->GetLayoutBox().placed_);
  EXPECT_EQ(quote_box.border_rect_, RectF(0, 20, 90, 10));
  EXPECT_EQ(clipped.border_rect_.GetHeight(), 30);
  auto exhausted = tree.Layout({90, 60, 0});
  EXPECT_EQ(first->calls_, 3);
  EXPECT_EQ(second->calls_, 3);
  EXPECT_EQ(extra->calls_, 0);
  EXPECT_EQ(hidden->calls_, 0);
  EXPECT_TRUE(exhausted.overflow_);
  EXPECT_FALSE(first->GetLayoutBox().placed_);
  EXPECT_FALSE(quote->GetLayoutBox().placed_);
  EXPECT_FALSE(second->GetLayoutBox().placed_);
  EXPECT_EQ(second->GetLayoutBox().border_rect_, RectF::MakeEmpty());
}

TEST(MarkdownLayoutBlockTest, DirtyStateTracksTruncatedAndRestoredSubtrees) {
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  auto* first = tree.AppendChild<TestParagraph>(root, 40, 10, 1);
  auto* group = tree.AppendChild<LayoutBlock>(root);
  auto* last = tree.AppendChild<TestParagraph>(group, 40, 10, 1);
  EXPECT_TRUE(root->IsDirty());
  EXPECT_TRUE(first->IsDirty());
  EXPECT_TRUE(group->IsDirty());
  EXPECT_TRUE(last->IsDirty());

  tree.Layout({80, 40});
  EXPECT_FALSE(root->IsDirty());
  EXPECT_FALSE(group->IsDirty());
  EXPECT_FALSE(last->IsDirty());
  EXPECT_TRUE(last->GetLayoutBox().placed_);

  for (int i = 0; i < 2; ++i) {
    tree.Layout({80, 40, 1});
    EXPECT_FALSE(first->IsDirty());
    EXPECT_TRUE(group->IsDirty());
    EXPECT_TRUE(last->IsDirty());
    EXPECT_FALSE(last->GetLayoutBox().placed_);
    EXPECT_EQ(last->calls_, 1);
  }

  tree.Layout({100, 40});
  EXPECT_FALSE(group->IsDirty());
  EXPECT_FALSE(last->IsDirty());
  EXPECT_EQ(last->calls_, 2);
  EXPECT_EQ(last->limits_.width_, 100);
  EXPECT_EQ(last->GetLayoutBox().border_rect_.GetWidth(), 40);
}

TEST(MarkdownLayoutBlockTest, ClearsStandaloneLayoutAfterDirtySibling) {
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  auto* untouched = tree.AppendChild<LayoutBlock>(root);
  tree.AppendChild<LayoutBlock>(untouched);
  auto* group = tree.AppendChild<LayoutBlock>(root);
  auto* leaf = tree.AppendChild<TestParagraph>(group, 20, 10, 1);
  leaf->Layout({60, 20});
  EXPECT_TRUE(untouched->IsDirty());
  EXPECT_FALSE(group->IsDirty());
  EXPECT_FALSE(leaf->IsDirty());
  EXPECT_TRUE(leaf->GetLayoutBox().placed_);

  tree.Layout({60, 20, 0});
  EXPECT_TRUE(untouched->IsDirty());
  EXPECT_TRUE(group->IsDirty());
  EXPECT_TRUE(leaf->IsDirty());
  EXPECT_FALSE(leaf->GetLayoutBox().placed_);
  EXPECT_EQ(leaf->calls_, 1);
}

TEST(MarkdownLayoutBlockTest, PropagatesPartialAndZeroHeightResults) {
  MarkdownLayoutTree tree;
  auto* root = tree.GetRoot();
  auto* first = tree.AppendChild<LayoutSplit>(root);
  first->line_style_.width_ = 2;
  first->space_after_ = 4;
  auto* paragraph = tree.AppendChild<TestParagraph>(root, 30, 8, 1, true);
  paragraph->box_style_.padding_ = {2, 0, 3, 0};
  auto* next = tree.AppendChild<TestParagraph>(root, 30, 8, 1);
  auto partial = tree.Layout({100, 20});
  EXPECT_EQ(paragraph->limits_.height_, 9);
  EXPECT_EQ(paragraph->calls_, 1);
  EXPECT_TRUE(partial.overflow_);
  EXPECT_EQ(partial.border_rect_.GetHeight(), 19);
  EXPECT_TRUE(paragraph->GetLayoutBox().placed_);
  EXPECT_FALSE(next->GetLayoutBox().placed_);
  auto none = tree.Layout({100, 11});
  EXPECT_EQ(paragraph->calls_, 1);
  EXPECT_EQ(next->calls_, 0);
  EXPECT_TRUE(none.overflow_);
  EXPECT_TRUE(first->GetLayoutBox().placed_);
  EXPECT_FALSE(paragraph->GetLayoutBox().placed_);
  EXPECT_EQ(none.border_rect_.GetHeight(), 2);
}

TEST(MarkdownLayoutBlockTest, KeepsViewportAndScrollExtentSeparateOnRelayout) {
  MarkdownLayoutTree tree;
  auto* table = tree.AppendChild<TestTable>(tree.GetRoot());
  table->scroll_x_ = true;
  table->box_style_.margin_ = {0, 5, 0, 5};
  table->box_style_.padding_ = {0, 4, 0, 4};
  table->box_style_.border_width_ = {1, 1, 1, 1};
  table->box_style_.min_width_ = 160;
  table->box_style_.max_width_ = 200;
  auto* row = tree.AppendChild<LayoutTableRow>(table);
  tree.Layout({100, 100});
  const auto box = table->GetLayoutBox();
  auto narrow = tree.BuildRenderTree();
  tree.Layout({300, 100});
  EXPECT_EQ(box.border_rect_, RectF(5, 0, 90, 22));
  EXPECT_EQ(box.content_rect_, RectF(5, 1, 160, 20));
  EXPECT_EQ(box.scroll_width_, 170);
  ASSERT_EQ(narrow->GetNodeCount(), 2u);
  const auto* block =
      static_cast<const RenderBlock*>(narrow->GetRoot()->GetFirstChild());
  EXPECT_TRUE(block->scroll_x_);
  EXPECT_EQ(block->viewport_rect_, RectF::MakeWH(90, 22));
  EXPECT_EQ(block->content_width_, 170);
  ASSERT_EQ(narrow->GetScrollableRegions().size(), 1u);
  EXPECT_EQ(narrow->GetScrollableRegions().front(), block);
  EXPECT_FALSE(row->GetLayoutBox().placed_);
  EXPECT_EQ(table->GetLayoutBox().border_rect_, RectF(5, 0, 210, 22));
  EXPECT_EQ(table->GetLayoutBox().scroll_width_, 210);
  auto wide = tree.BuildRenderTree();
  EXPECT_TRUE(table->scroll_x_);
  EXPECT_FALSE(static_cast<const RenderBlock*>(wide->GetRoot()->GetFirstChild())
                   ->scroll_x_);
  EXPECT_TRUE(wide->GetScrollableRegions().empty());
  EXPECT_EQ(table->box_style_.min_width_, 160);
  EXPECT_EQ(table->box_style_.max_width_, 200);
}

TEST(MarkdownLayoutBlockTest, CellBordersAndPaddingReduceContentSpace) {
  MarkdownLayoutTree tree;
  auto* table = tree.AppendChild<LayoutTable>(tree.GetRoot());
  auto* row = tree.AppendChild<LayoutTableRow>(table);
  auto* cell = tree.AppendChild<LayoutTableCell>(row);
  cell->box_style_.border_width_ = {3, 3, 3, 3};
  cell->box_style_.padding_ = {1, 2, 3, 4};
  auto* paragraph = tree.AppendChild<TestParagraph>(cell, 60, 18, 1);
  auto box = cell->Layout({80, 30});
  EXPECT_EQ(paragraph->limits_.width_, 68);
  EXPECT_EQ(paragraph->limits_.height_, 20);
  EXPECT_EQ(box.border_rect_, RectF::MakeWH(80, 28));
  EXPECT_EQ(paragraph->GetLayoutBox().border_rect_, RectF(7, 4, 60, 18));
}

TEST(MarkdownLayoutBlockTest, SkipsCellsBeyondTheLastVisibleRow) {
  MarkdownLayoutTree tree;
  auto* table = tree.AppendChild<LayoutTable>(tree.GetRoot());
  table->scroll_x_ = true;
  table->box_style_.min_width_ = 120;
  auto* first_row = tree.AppendChild<LayoutTableRow>(table);
  auto* first_cell = tree.AppendChild<LayoutTableCell>(first_row);
  tree.AppendChild<TestParagraph>(first_cell, 30, 10, 1);
  auto* last_row = tree.AppendChild<LayoutTableRow>(table);
  auto* last_cell = tree.AppendChild<LayoutTableCell>(last_row);
  auto* last = tree.AppendChild<TestParagraph>(last_cell, 30, 15, 1);

  EXPECT_TRUE(tree.Layout({80, 60, 1}).overflow_);
  EXPECT_EQ(table->GetLayoutBox().content_rect_.GetWidth(), 120);
  EXPECT_EQ(table->GetLayoutBox().scroll_width_, 120);
  EXPECT_EQ(table->GetLayoutBox().border_rect_, RectF::MakeWH(80, 10));
  EXPECT_TRUE(first_cell->GetLayoutBox().placed_);
  EXPECT_FALSE(last_row->GetLayoutBox().placed_);
  EXPECT_FALSE(last_cell->GetLayoutBox().placed_);
  EXPECT_EQ(last->calls_, 0);

  EXPECT_FALSE(tree.Layout({80, 60, 2}).overflow_);
  EXPECT_EQ(table->GetLayoutBox().border_rect_, RectF::MakeWH(80, 25));
  EXPECT_TRUE(last_cell->GetLayoutBox().placed_);
  EXPECT_EQ(last->calls_, 1);
}

TEST(MarkdownLayoutBlockTest, StopsWhenInsetsExhaustContentWidth) {
  MarkdownLayoutTree tree;
  auto* paragraph = tree.AppendChild<TestParagraph>(tree.GetRoot(), 1, 10, 1);
  paragraph->box_style_.margin_.left_ = 4;
  paragraph->box_style_.padding_.right_ = 6;
  paragraph->box_style_.border_width_.left_ = 3;
  auto* next = tree.AppendChild<TestParagraph>(tree.GetRoot(), 1, 10, 1);
  for (float width : {12.f, 13.f}) {
    const auto& box = tree.Layout({width, 30});
    EXPECT_TRUE(box.overflow_);
    EXPECT_EQ(box.line_count_, 0);
    EXPECT_EQ(paragraph->calls_, 0);
    EXPECT_FALSE(paragraph->GetLayoutBox().placed_);
    EXPECT_TRUE(next->IsDirty());
  }
  EXPECT_FALSE(tree.Layout({14, 30}).overflow_);
  EXPECT_EQ(paragraph->limits_.width_, 1);
  EXPECT_EQ(next->calls_, 1);
}

TEST(MarkdownLayoutBlockTest, ExhaustedGroupSkipsChildrenWithNegativeMargins) {
  MarkdownLayoutTree tree;
  auto* group = tree.AppendChild<LayoutBlock>(tree.GetRoot());
  group->box_style_.padding_ = {5, 0, 0, 5};
  auto* child = tree.AppendChild<TestParagraph>(group, 1, 1, 1);
  child->box_style_.margin_ = {-1, 0, 0, -1};
  EXPECT_FALSE(tree.Layout({10, 10}).overflow_);
  EXPECT_TRUE(child->GetLayoutBox().placed_);

  for (auto limits : {LayoutConstraints{5, 10}, LayoutConstraints{10, 5},
                      LayoutConstraints{10, 10, 0}}) {
    EXPECT_TRUE(tree.Layout(limits).overflow_);
    EXPECT_FALSE(group->GetLayoutBox().placed_);
    EXPECT_TRUE(child->IsDirty());
    EXPECT_FALSE(child->GetLayoutBox().placed_);
    EXPECT_EQ(child->calls_, 1);
  }
}

TEST(MarkdownLayoutBlockTest, StartAlignmentUsesResolvedParagraphDirection) {
  // The default mock shaper reports only even bidi levels. Model a single
  // RTL run while leaving the paragraph direction on auto.
  class RtlShaper final : public testing::MockMarkdownShaper {
    void ProcessBidirection(const char32_t*, uint32_t length,
                            tttext::WriteDirection, uint32_t* visual,
                            uint32_t* logical, uint8_t* levels) override {
      for (uint32_t i = 0; i < length; ++i) {
        visual[i] = logical[i] = length - 1 - i;
        levels[i] = 1;
      }
    }
  };
  class RtlPlatform final : public MarkdownPlatform {
    tttext::TextLayout* GetTextLayout() override { return &layout_; }
    tttext::TextLayout layout_{std::make_unique<RtlShaper>()};
  };
  MarkdownContext context(std::make_unique<RtlPlatform>());
  MarkdownLayoutTree tree;
  auto* p = tree.AppendChild<LayoutParagraph>(tree.GetRoot());
  auto& style = p->paragraph_style_;
  using Align = tttext::ParagraphHorizontalAlignment;
  using Direction = tttext::WriteDirection;
  style.SetHorizontalAlign(Align::kStart);
  style.SetWriteDirection(Direction::kAuto);
  MarkdownLayoutTreeBuilder::AppendText(tree, p, "אבג")->style_.SetTextSize(14);

  const auto& root = tree.Layout({100, 200, -1, &context});
  auto render = tree.BuildRenderTree();
  const auto* text = static_cast<const RenderParagraph*>(render->GetNode(1));
  EXPECT_EQ(text->GetParagraph()->GetResolvedWriteDirection(), Direction::kRTL);
  EXPECT_EQ(text->GetRegion()->GetWidthMode(), tttext::LayoutMode::kDefinite);
  EXPECT_EQ(root.border_rect_.GetWidth(), 100);
  EXPECT_EQ(text->GetRect().GetWidth(), 100);
  ASSERT_NE(p->GetFirstLine(), nullptr);
  EXPECT_EQ(p->GetFirstLine()->GetLineLeft(), 58);
  EXPECT_EQ(p->GetFirstLine()->GetLineRight(), 100);

  // The same RTL run in an LTR paragraph still starts on the left.
  style.SetWriteDirection(Direction::kLTR);
  EXPECT_EQ(tree.Layout({100, 200, -1, &context}).border_rect_.GetWidth(), 42);
  EXPECT_EQ(p->GetFirstLine()->GetLineLeft(), 0);
  style.SetWriteDirection(Direction::kRTL);
  style.SetHorizontalAlign(Align::kLeft);
  EXPECT_EQ(tree.Layout({100, 200, -1, &context}).border_rect_.GetWidth(), 42);
  EXPECT_EQ(p->GetFirstLine()->GetLineLeft(), 0);
}

TEST(MarkdownLayoutBlockTest, RtlStartRespectsScrollWidthAndLineLimit) {
  auto context = testing::CreateTestMarkdownSharedContext();
  MarkdownLayoutTree tree;
  auto* p = tree.AppendChild<LayoutParagraph>(tree.GetRoot());
  p->scroll_x_ = true;
  p->paragraph_style_.SetHorizontalAlign(
      tttext::ParagraphHorizontalAlignment::kStart);
  p->paragraph_style_.SetWriteDirection(tttext::WriteDirection::kRTL);
  p->paragraph_style_.SetMaxLines(3);
  MarkdownLayoutTreeBuilder::AppendText(tree, p, "אבג\nאבגדהוזח")
      ->style_.SetTextSize(14);
  for (float max_width : {0.f, 140.f}) {
    p->box_style_.max_width_ = max_width;
    const float width = max_width > 0 ? max_width : 112;
    const auto& root = tree.Layout({100, 200, 1, context.get()});
    EXPECT_TRUE(root.overflow_);
    EXPECT_EQ(root.line_count_, 1);
    EXPECT_EQ(root.border_rect_.GetWidth(), 100);
    auto render = tree.BuildRenderTree();
    const auto* text = static_cast<const RenderParagraph*>(render->GetNode(2));
    EXPECT_EQ(p->paragraph_style_.GetMaxLines(), 3u);
    EXPECT_EQ(text->GetRegion()->GetWidthMode(), tttext::LayoutMode::kDefinite);
    EXPECT_EQ(p->GetLayoutBox().scroll_width_, width);
    EXPECT_EQ(text->GetRect().GetWidth(), width);
    EXPECT_EQ(tree.Layout({100, 200, -1, context.get()}).line_count_, 2);
    EXPECT_EQ(p->GetFirstLine()->GetLineLeft(), width - 42);
    EXPECT_EQ(text->GetRegion()->GetLineCount(), 1u);
  }
}

}  // namespace serval::markdown
