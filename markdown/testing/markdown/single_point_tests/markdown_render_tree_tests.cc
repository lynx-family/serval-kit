// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_tree.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/element/markdown_attachments.h"
#include "markdown/element/markdown_context.h"
#include "markdown/layout/markdown_layout_tree.h"
#include "markdown/parser/builder/markdown_layout_table_builder.h"
#include "markdown/parser/builder/markdown_layout_tree_builder.h"
#include "markdown/parser/embed/markdown_parser_discount.h"
#include "markdown/style/markdown_gradient.h"
#include "markdown/style/markdown_style_reader.h"
#include "markdown/utils/markdown_screen_metrics.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_canvas.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"
#include "testing/markdown/mock_platform/mock_run_delegate.h"

namespace serval::markdown::testing {

TEST(MarkdownRenderTreeTest, PaintsNestedBlockInParentCoordinates) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownRenderTree tree(RectF(3, 4, 80, 40));
  auto* root = tree.GetRoot();
  root->background_color_ = 0xff112233;
  root->border_width_ = {2, 2, 2, 2};
  root->border_color_ = 0xff445566;
  LayoutQuote quote;
  quote.line_style_.line_.width_ = 4;
  quote.line_style_.line_.line_type_ = MarkdownLineType::kSolid;
  auto* block = tree.AppendChild<RenderBlock>(root, {6, 7, 40, 20}, quote);
  block->background_color_ = 0xff778899;
  auto* child = tree.AppendChild<RenderBlock>(block, {5, 3, 20, 10});
  child->background_color_ = 0xffabcdef;

  MockMarkdownCanvas canvas(nullptr);
  canvas.StartPaint();
  canvas.Translate(10, 20);
  root->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 5u);
  EXPECT_EQ(ops[0]["painter"]["fill_color"].GetUint(), root->background_color_);
  EXPECT_EQ(ops[1]["painter"]["stroke_color"].GetUint(), root->border_color_);
  EXPECT_EQ(ops[1]["painter"]["stroke_width"].GetFloat(), 2);
  EXPECT_EQ(ops[1]["rect"]["left"].GetFloat(), 14);
  EXPECT_EQ(ops[1]["rect"]["bottom"].GetFloat(), 63);
  EXPECT_EQ(ops[2]["painter"]["fill_color"].GetUint(),
            block->background_color_);
  ASSERT_STREQ(ops[3]["op"].GetString(), "line");
  EXPECT_EQ(ops[3]["p1"]["x"].GetFloat(), 21);
  EXPECT_EQ(ops[3]["p1"]["y"].GetFloat(), 31);
  EXPECT_EQ(ops[4]["rect"]["left"].GetFloat(), 24);
  EXPECT_EQ(ops[4]["rect"]["top"].GetFloat(), 34);
}

TEST(MarkdownRenderTreeTest, ClipsViewportBeforeScrollingRoundedContent) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownRenderTree tree(SizeF{100, 70});
  auto* block = tree.AppendChild<RenderBlock>(tree.GetRoot(), {8, 5, 60, 30});
  block->scroll_x_ = true;
  block->content_width_ = 120;
  block->SetScrollXOffset(-20);
  block->border_radius_ = 6;
  block->border_width_ = {4, 4, 4, 4};
  block->border_color_ = 0xff112233;
  block->background_drawable_ =
      std::make_shared<MarkdownLinearGradientDrawable>(
          context.get(), 0, MarkdownLinearGradientDirection::kToRight,
          std::vector<uint32_t>{0xff112233, 0xff445566},
          std::vector<float>{0, 1});
  auto* child = tree.AppendChild<RenderBlock>(block, {30, 4, 10, 10});
  child->background_color_ = 0xffabcdef;
  auto* sibling = tree.AppendChild<RenderBlock>(tree.GetRoot(), {2, 42, 6, 8});
  sibling->background_color_ = 0xff778899;
  MockMarkdownCanvas canvas(nullptr);
  canvas.StartPaint();
  tree.GetRoot()->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 6u);
  ASSERT_STREQ(ops[0]["op"].GetString(), "clip");
  EXPECT_EQ(ops[0]["rect"]["left"].GetFloat(), 8);
  EXPECT_EQ(ops[0]["rect"]["right"].GetFloat(), 68);
  ASSERT_STREQ(ops[1]["op"].GetString(), "clip path");
  EXPECT_EQ(ops[1]["path"][0]["rect"]["left"].GetFloat(), -12);
  ASSERT_STREQ(ops[2]["op"].GetString(), "gradient rect");
  EXPECT_EQ(ops[2]["rect"]["right"].GetFloat(), 108);
  ASSERT_STREQ(ops[3]["op"].GetString(), "round rect");
  EXPECT_EQ(ops[3]["radius"].GetFloat(), 4);
  EXPECT_EQ(ops[3]["rect"]["left"].GetFloat(), -10);
  EXPECT_EQ(ops[3]["rect"]["right"].GetFloat(), 106);
  EXPECT_EQ(ops[4]["rect"]["left"].GetFloat(), 18);
  EXPECT_EQ(ops[5]["rect"]["left"].GetFloat(), 2);
  EXPECT_EQ(ops[5]["rect"]["top"].GetFloat(), 42);
  EXPECT_EQ(child->GetPageOrigin(), (PointF{38, 9}));
  // The child was appended after the block had already scrolled.
  EXPECT_EQ(child->GetGlobalOffset(), (PointF{18, 9}));
  EXPECT_EQ(sibling->GetGlobalOffset(), (PointF{2, 42}));
}

TEST(MarkdownRenderTreeTest,
     PaintsUnequalBorderWidthsWithoutOverlappingCorners) {
  auto context = CreateTestMarkdownSharedContext();
  RenderBlock block({0, 0, 40, 24});
  block.border_width_ = {2, 3, 4, 5};
  block.border_color_ = 0x80112233;
  MockMarkdownCanvas canvas(nullptr);
  canvas.StartPaint();
  block.Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 4u);
  for (const auto& op : ops.GetArray()) {
    ASSERT_STREQ(op["op"].GetString(), "rect");
    EXPECT_EQ(op["painter"]["fill_color"].GetUint(), block.border_color_);
  }
  EXPECT_EQ(ops[0]["rect"]["bottom"].GetFloat(), 2);
  EXPECT_EQ(ops[1]["rect"]["top"].GetFloat(), 20);
  EXPECT_EQ(ops[2]["rect"]["top"].GetFloat(), 2);
  EXPECT_EQ(ops[2]["rect"]["right"].GetFloat(), 5);
  EXPECT_EQ(ops[3]["rect"]["left"].GetFloat(), 37);
  EXPECT_EQ(ops[3]["rect"]["bottom"].GetFloat(), 20);
}

TEST(MarkdownRenderTreeTest, NodesBuildFromTheirOwnGeometryAndPaint) {
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->background_color_ = 0xffddeeff;
  root->box_style_.margin_ = {2, 0, 0, 3};
  root->box_style_.padding_ = {3, 4, 2, 5};
  auto* quote = layout.AppendChild<LayoutQuote>(root);
  quote->indent_ = 2;
  quote->box_style_.margin_ = {4, 1, 7, 6};
  quote->box_style_.padding_ = {1, 0, 2, 3};
  quote->box_style_.border_width_.left_ = 2;
  quote->line_style_.line_.line_type_ = MarkdownLineType::kSolid;
  quote->line_style_.line_.width_ = 2;
  quote->line_style_.line_.radius_ = 1;
  auto* split = layout.AppendChild<LayoutSplit>(quote);
  split->box_style_.margin_.top_ = 3;
  split->line_style_.width_ = 4;
  layout.AppendChild<LayoutBlock>(root);
  auto* tail = layout.AppendChild<LayoutSplit>(root);
  tail->box_style_.margin_.top_ = 5;
  tail->line_style_.width_ = 2;

  layout.Layout({150, 120});
  auto tree = layout.BuildRenderTree();
  ASSERT_EQ(tree->GetNodeCount(), 4u);
  const auto* page = tree->GetRoot();
  EXPECT_EQ(page->GetRect(), RectF(3, 2, 147, 33));
  EXPECT_EQ(page->background_color_, 0xffddeeffu);
  ASSERT_EQ(page->GetChildCount(), 2);
  const auto* block = static_cast<const RenderBlock*>(page->GetFirstChild());
  EXPECT_EQ(block->GetRect(), RectF(11, 7, 131, 10));
  EXPECT_EQ(block->GetPageOrigin(), (PointF{14, 9}));
  ASSERT_EQ(block->line_attachments_.size(), 1u);
  EXPECT_EQ(block->line_attachments_.front().end_, (PointF{1, 9}));
  ASSERT_EQ(block->GetChildCount(), 1);
  EXPECT_EQ(block->GetFirstChild()->GetRect(), RectF(7, 4, 124, 4));
  EXPECT_EQ(block->GetFirstChild()->GetPageOrigin(), (PointF{21, 13}));
  const auto* divider = static_cast<const RenderBlock*>(block->GetFirstChild());
  ASSERT_EQ(divider->line_attachments_.size(), 1u);
  EXPECT_EQ(divider->line_attachments_.front().start_, (PointF{0, 2}));
  EXPECT_EQ(divider->line_attachments_.front().end_, (PointF{124, 2}));
  // The empty block keeps the quote and split margins separate.
  EXPECT_EQ(page->GetLastChild()->GetRect(), RectF(5, 29, 138, 2));

  layout.Layout({90, 120, 0});
  auto clipped = layout.BuildRenderTree();
  EXPECT_EQ(clipped->GetNodeCount(), 1u);
  EXPECT_FALSE(split->GetLayoutBox().placed_);
  EXPECT_EQ(tree->GetNodeCount(), 4u);
  EXPECT_EQ(block->GetRect(), RectF(11, 7, 131, 10));
}

TEST(MarkdownRenderTreeTest, UsesRenderRootForScrollableDocument) {
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->scroll_x_ = true;
  root->box_style_.min_width_ = 160;
  layout.AppendChild<LayoutSplit>(root)->line_style_.width_ = 2;

  layout.Layout({80, 60});
  auto tree = layout.BuildRenderTree();
  const auto* page = tree->GetRoot();
  EXPECT_TRUE(page->scroll_x_);
  EXPECT_EQ(page->content_width_, 160);
  EXPECT_EQ(page->viewport_rect_, RectF::MakeWH(80, 2));
  ASSERT_EQ(tree->GetNodeCount(), 2u);
  EXPECT_EQ(tree->GetNode(1)->GetParent(), page);
}

TEST(MarkdownRenderTreeTest, FlattensPlainGroupsAndPreservesPaintOrder) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->box_style_.margin_ = {2, 0, 0, 3};
  root->box_style_.padding_ = {1, 0, 0, 5};
  auto* list = layout.AppendChild<LayoutBlock>(root);
  list->box_style_.margin_ = {4, 0, 0, 6};
  list->box_style_.padding_ = {2, 0, 3, 7};
  auto* item = layout.AppendChild<LayoutListItem>(list);
  item->box_style_.margin_ = {3, 0, 0, 4};
  item->box_style_.padding_ = {5, 0, 0, 2};
  auto* text = layout.AppendChild<LayoutParagraph>(item);
  text->box_style_.margin_ = {2, 0, 0, 1};
  text->box_style_.padding_ = {1, 0, 0, 3};
  text->paragraph_style_.SetLineHeightInPxExact(10);
  MarkdownLayoutTreeBuilder::AppendText(layout, text, "item")
      ->style_.SetTextSize(8);

  auto* painted = layout.AppendChild<LayoutBlock>(list);
  painted->background_color_ = 0xff123456;
  painted->box_style_.margin_ = {7, 0, 0, 9};
  painted->box_style_.padding_ = {2, 0, 0, 1};
  auto* inner = layout.AppendChild<LayoutBlock>(painted);
  inner->box_style_.margin_ = {4, 0, 0, 6};
  auto* split = layout.AppendChild<LayoutSplit>(inner);
  split->box_style_.margin_ = {5, 0, 0, 3};
  split->line_style_.width_ = 2;
  auto* tail = layout.AppendChild<LayoutSplit>(root);
  tail->line_style_.width_ = 3;

  layout.Layout({200, 200, -1, context.get()});
  layout.Align({100, 50});
  auto tree = layout.BuildRenderTree();
  const auto* page = tree->GetRoot();
  ASSERT_EQ(tree->GetNodeCount(), 5u);
  EXPECT_EQ(page->GetOrigin(), (PointF{103, 52}));
  ASSERT_EQ(page->GetChildCount(), 3);
  const auto* paragraph = page->GetFirstChild();
  ASSERT_EQ(paragraph->GetType(), RenderNodeType::kParagraph);
  EXPECT_EQ(paragraph->GetRect(), RectF(28, 18, 32, 10));
  EXPECT_EQ(paragraph->GetPageOrigin(), (PointF{31, 20}));
  EXPECT_EQ(paragraph->GetOrigin(), text->GetContentOrigin());
  EXPECT_EQ(paragraph->GetOrigin(), (PointF{131, 70}));
  const auto* block = paragraph->GetNext();
  ASSERT_EQ(block->GetType(), RenderNodeType::kBlock);
  EXPECT_EQ(block->GetRect(), RectF(27, 35, 170, 13));
  EXPECT_EQ(block->GetOrigin(), painted->GetOrigin());
  ASSERT_EQ(block->GetChildCount(), 1);
  const auto* divider = block->GetFirstChild();
  EXPECT_EQ(divider->GetRect(), RectF(10, 11, 160, 2));
  EXPECT_EQ(divider->GetPageOrigin(), (PointF{40, 48}));
  EXPECT_EQ(divider->GetOrigin(), (PointF{140, 98}));
  EXPECT_EQ(block->GetNext(), page->GetLastChild());
  EXPECT_EQ(page->GetLastChild()->GetRect(), RectF(5, 51, 192, 3));
  EXPECT_EQ(split->GetLayoutBox().border_rect_, RectF(3, 5, 160, 2));

  layout.Align({10, 20});
  auto realigned = layout.BuildRenderTree();
  ASSERT_EQ(realigned->GetNodeCount(), tree->GetNodeCount());
  for (size_t i = 0; i < tree->GetNodeCount(); ++i) {
    const auto* before = tree->GetNode(i);
    const auto* after = realigned->GetNode(i);
    EXPECT_EQ(before->GetPageOrigin(), after->GetPageOrigin());
    EXPECT_EQ(before->GetOrigin(), (before->GetPageOrigin() + PointF{100, 50}));
    EXPECT_EQ(after->GetOrigin(), (after->GetPageOrigin() + PointF{10, 20}));
  }
}

TEST(MarkdownRenderTreeTest, SnapshotsLaidOutCharRangesAcrossFlattenedGroups) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  auto* first = layout.AppendChild<LayoutParagraph>(root);
  auto* group = layout.AppendChild<LayoutBlock>(root);
  auto* body = layout.AppendChild<LayoutParagraph>(group);
  body->background_color_ = 0xff123456;
  auto* split = layout.AppendChild<LayoutSplit>(root);
  split->line_style_.width_ = 2;
  // Only the image advances the character position among these placeholders.
  MarkdownLayoutTreeBuilder::AppendText(layout, body, "Hi");
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, body, LayoutPlaceholder::InlineSpace{3});
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, body, LayoutPlaceholder::Image{"img"}, "alt");
  auto* lead = MarkdownLayoutTreeBuilder::AppendText(layout, first, "中😀");

  layout.Layout({200, 200, -1, context.get()});
  auto expect_range = [](const auto* node, int32_t start, int32_t end) {
    SCOPED_TRACE(node->GetId());
    EXPECT_EQ(node->GetCharRange().start_, start);
    EXPECT_EQ(node->GetCharRange().end_, end);
  };
  expect_range(root, 0, 5);
  expect_range(first, 0, 2);
  expect_range(group, 2, 5);
  expect_range(body, 2, 5);
  expect_range(split, 5, 5);

  auto tree = layout.BuildRenderTree();
  ASSERT_EQ(tree->GetNodeCount(), 5u);
  expect_range(tree->GetRoot(), 0, 5);
  expect_range(tree->GetNode(1), 0, 2);
  expect_range(tree->GetNode(2), 2, 5);  // Paragraph background.
  expect_range(tree->GetNode(3), 2, 5);  // Paragraph text.
  expect_range(tree->GetNode(4), 5, 5);

  lead->text_ = "A\nB";
  layout.Layout({200, 200, 1, context.get()});
  auto clipped = layout.BuildRenderTree();
  ASSERT_EQ(clipped->GetNodeCount(), 2u);
  const auto end = static_cast<int32_t>(first->GetFirstLine()->GetEndCharPos());
  EXPECT_LT(end, 3);
  expect_range(root, 0, end);
  expect_range(first, 0, end);
  expect_range(clipped->GetRoot(), 0, end);
  expect_range(clipped->GetNode(1), 0, end);
  expect_range(group, 0, 0);
  expect_range(body, 0, 0);
  expect_range(split, 0, 0);
  expect_range(tree->GetRoot(), 0, 5);
  expect_range(tree->GetNode(3), 2, 5);

  layout.Layout({200, 200, 0, context.get()});
  expect_range(first, 0, 0);
  expect_range(layout.BuildRenderTree()->GetRoot(), 0, 0);
}

TEST(MarkdownRenderTreeTest, DrawsDocumentPrefixAcrossBlocksAndWrappedLines) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  auto* first = layout.AppendChild<LayoutParagraph>(root);
  MarkdownLayoutTreeBuilder::AppendText(layout, first, "甲乙")
      ->style_.SetTextSize(10);
  layout.AppendChild<LayoutSplit>(root)->line_style_.width_ = 2;
  auto* group = layout.AppendChild<LayoutBlock>(root);
  group->background_color_ = 0xff123456;
  auto* second = layout.AppendChild<LayoutParagraph>(group);
  MarkdownLayoutTreeBuilder::AppendText(layout, second, "丙丁戊己")
      ->style_.SetTextSize(10);
  layout.AppendChild<LayoutSplit>(root)->line_style_.width_ = 2;
  layout.Layout({20, 200, -1, context.get()});
  ASSERT_EQ(second->GetLayoutBox().line_count_, 2);
  auto tree = layout.BuildRenderTree();
  MockMarkdownCanvas canvas(&loader);
  auto draw = [&](int32_t count) {
    canvas.StartPaint();
    tree->Draw(&canvas, context.get(), count);
    canvas.EndPaint();
  };

  draw(0);
  EXPECT_TRUE(canvas.GetJson().Empty());
  draw(2);
  ASSERT_EQ(canvas.GetJson()[0].Size(), 2u);
  EXPECT_STREQ(canvas.GetJson()[0][0]["text"].GetString(), "甲乙");
  EXPECT_STREQ(canvas.GetJson()[0][1]["op"].GetString(), "line");
  draw(5);
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 5u);
  EXPECT_STREQ(ops[1]["op"].GetString(), "line");
  EXPECT_STREQ(ops[2]["op"].GetString(), "rect");
  EXPECT_STREQ(ops[3]["text"].GetString(), "丙丁");
  EXPECT_STREQ(ops[4]["text"].GetString(), "戊");
  draw(4);
  ASSERT_EQ(canvas.GetJson()[0].Size(), 4u);
  EXPECT_STREQ(canvas.GetJson()[0][3]["text"].GetString(), "丙丁");

  // An independently painted subtree uses the same global limit.
  const auto* block = tree->GetRoot()->GetLastChild()->GetPrevious();
  canvas.StartPaint();
  block->GetPrevious()->Draw(&canvas, context.get(), 2);
  canvas.EndPaint();
  ASSERT_EQ(canvas.GetJson()[0].Size(), 1u);
  EXPECT_STREQ(canvas.GetJson()[0][0]["op"].GetString(), "line");

  canvas.StartPaint();
  block->Draw(&canvas, context.get(), 2);
  canvas.EndPaint();
  EXPECT_TRUE(canvas.GetJson().Empty());
  canvas.StartPaint();
  block->Draw(&canvas, context.get(), 3);
  canvas.EndPaint();
  ASSERT_EQ(canvas.GetJson()[0].Size(), 2u);
  EXPECT_STREQ(canvas.GetJson()[0][1]["text"].GetString(), "丙");

  canvas.StartPaint();
  tree->GetRoot()->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto full = canvas.GetResult();
  ASSERT_EQ(canvas.GetJson()[0].Size(), 6u);
  EXPECT_STREQ(canvas.GetJson()[0][5]["op"].GetString(), "line");
  draw(6);
  EXPECT_EQ(canvas.GetResult(), full);
  draw(10);
  EXPECT_EQ(canvas.GetResult(), full);

  canvas.StartPaint();
  tree->GetRoot()->GetLastChild()->Draw(&canvas, context.get(), 6);
  canvas.EndPaint();
  ASSERT_EQ(canvas.GetJson()[0].Size(), 1u);
  EXPECT_STREQ(canvas.GetJson()[0][0]["op"].GetString(), "line");
}

TEST(MarkdownRenderTreeTest, KeepsOnlyBlocksWithDrawableLines) {
  MarkdownLayoutTree layout;
  auto* quote = layout.AppendChild<LayoutQuote>(layout.GetRoot());
  quote->box_style_.margin_ = {3, 0, 0, 5};
  quote->indent_ = 7;
  auto& line = quote->line_style_.line_;
  line.line_type_ = MarkdownLineType::kSolid;
  line.width_ = 2;
  auto* split = layout.AppendChild<LayoutSplit>(quote);
  split->line_style_.width_ = 4;
  layout.Layout({80, 60});
  auto painted = layout.BuildRenderTree();
  ASSERT_EQ(painted->GetNodeCount(), 3u);
  const auto* original = painted->GetNode(2);
  EXPECT_EQ(original->GetRect(), RectF(7, 0, 68, 4));

  line.shrink_ = 2;
  auto flattened = layout.BuildRenderTree();
  ASSERT_EQ(flattened->GetNodeCount(), 2u);
  const auto* divider = flattened->GetNode(1);
  EXPECT_EQ(divider->GetRect(), RectF(12, 3, 68, 4));
  EXPECT_EQ(divider->GetPageOrigin(), original->GetPageOrigin());

  split->line_style_.shrink_ = 34;
  EXPECT_EQ(layout.BuildRenderTree()->GetNodeCount(), 1u);
}

TEST(MarkdownRenderTreeTest, RetainsScrollViewportAndCellBorder) {
  MarkdownLayoutTree layout;
  auto* table = layout.AppendChild<LayoutTable>(layout.GetRoot());
  table->scroll_x_ = true;
  table->box_style_.min_width_ = 160;
  auto* row = layout.AppendChild<LayoutTableRow>(table);
  row->box_style_.padding_.top_ = 3;
  auto* cell = layout.AppendChild<LayoutTableCell>(row);
  cell->box_style_.border_width_.left_ = 2;
  cell->box_style_.padding_.top_ = 5;

  layout.Layout({80, 60});
  auto tree = layout.BuildRenderTree();
  ASSERT_EQ(tree->GetNodeCount(), 4u);
  const auto* viewport = static_cast<const RenderBlock*>(tree->GetNode(1));
  EXPECT_TRUE(viewport->scroll_x_);
  EXPECT_EQ(viewport->content_width_, 160);
  EXPECT_EQ(viewport->viewport_rect_, RectF::MakeWH(80, 8));
  const auto* row_node = viewport->GetFirstChild();
  EXPECT_EQ(row_node->GetRect(), RectF(0, 0, 160, 8));
  const auto* grid = static_cast<const RenderBlock*>(row_node->GetFirstChild());
  EXPECT_EQ(grid->GetParent(), row_node);
  EXPECT_EQ(grid->GetRect(), RectF(0, 3, 160, 5));
  EXPECT_EQ(grid->border_width_.left_, 2);
}

TEST(MarkdownRenderTreeTest, DrawsSplitAcrossTheContentBox) {
  MarkdownLayoutTree layout;
  MarkdownSplitStyle style{};
  style.border_ = {MarkdownBorderType::kSolid, 0xff123456u, 3, 0};
  style.block_.margin_left_ = 4;
  style.block_.margin_top_ = 5;
  style.block_.padding_left_ = 6;
  style.block_.padding_top_ = 2;
  style.block_.padding_right_ = 8;
  auto* split =
      MarkdownLayoutTreeBuilder::AppendSplit(layout, layout.GetRoot(), style);
  layout.Layout({100, 10});
  auto tree = layout.BuildRenderTree();
  ASSERT_EQ(tree->GetNodeCount(), 2u);
  const auto* block = static_cast<const RenderBlock*>(tree->GetNode(1));
  EXPECT_EQ(block->border_width_.top_, 0);
  ASSERT_EQ(block->line_attachments_.size(), 1u);
  const auto& line = block->line_attachments_.front();
  EXPECT_EQ(line.start_, (PointF{6, 3.5f}));
  EXPECT_EQ(line.end_, (PointF{88, 3.5f}));

  split->line_style_.radius_ = 1;
  auto rounded = layout.BuildRenderTree();
  const auto* round_block =
      static_cast<const RenderBlock*>(rounded->GetNode(1));
  ASSERT_EQ(round_block->line_attachments_.size(), 1u);
  const auto& round = round_block->line_attachments_.front();
  EXPECT_EQ(round.style_.cap_, tttext::Cap::kRound_Cap);
  EXPECT_EQ(round.start_, (PointF{7.5f, 3.5f}));
  EXPECT_EQ(round.end_, (PointF{86.5f, 3.5f}));

  MockMarkdownCanvas canvas(nullptr);
  auto context = CreateTestMarkdownSharedContext();
  canvas.StartPaint();
  tree->GetRoot()->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& ops = canvas.GetJson();
  ASSERT_EQ(ops.Size(), 1u);
  ASSERT_EQ(ops[0].Size(), 1u);
  const auto& op = ops[0][0];
  ASSERT_STREQ(op["op"].GetString(), "line");
  EXPECT_EQ(op["p1"]["x"].GetFloat(), 10);
  EXPECT_EQ(op["p2"]["x"].GetFloat(), 92);
  EXPECT_EQ(op["p1"]["y"].GetFloat(), 8.5f);
  EXPECT_EQ(op["p2"]["y"].GetFloat(), 8.5f);
  EXPECT_EQ(op["painter"]["stroke_width"].GetFloat(), 3);
  EXPECT_EQ(op["painter"]["stroke_color"].GetUint(), 0xff123456u);
  EXPECT_EQ(canvas.GetLastLineCap(), tttext::Cap::kButt_Cap);
}

TEST(MarkdownRenderTreeTest, PreservesBlockOrderAndParentRelativeGeometry) {
  MarkdownRenderTree tree({320, 240});
  auto* root = tree.GetRoot();
  auto* first = tree.AppendChild<RenderBlock>(root, {10, 20, 200, 100});
  auto* nested = tree.AppendChild<RenderBlock>(first, {3, 4, 120, 60});
  auto* last = tree.AppendChild<RenderBlock>(root, {0, 128, 320, 1});

  const auto& view = tree;
  EXPECT_EQ(view.GetRoot(), root);
  EXPECT_EQ(root->GetType(), RenderNodeType::kBlock);
  EXPECT_EQ(root->GetRect(), RectF::MakeWH(320, 240));
  EXPECT_EQ(root->GetParent(), nullptr);
  EXPECT_EQ(view.GetNodeCount(), 4u);
  EXPECT_EQ(view.GetNode(nested->GetId()), nested);
  EXPECT_EQ(root->GetChildCount(), 2);
  EXPECT_EQ(root->GetFirstChild(), first);
  EXPECT_EQ(root->GetLastChild(), last);
  EXPECT_EQ(first->GetNext(), last);
  EXPECT_EQ(last->GetPrevious(), first);
  EXPECT_EQ(nested->GetParent(), first);
  EXPECT_EQ(nested->GetRect(), RectF::MakeLTWH(3, 4, 120, 60));
  EXPECT_EQ(nested->GetPageOrigin(), (PointF{13, 24}));
  EXPECT_EQ(last->GetPageOrigin(), (PointF{0, 128}));
}

TEST(MarkdownRenderTreeTest, KeepsDirectChildOrderAcrossVectorGrowth) {
  MarkdownRenderTree tree({320, 480});
  auto* root = tree.GetRoot();
  EXPECT_TRUE(root->GetChildren().empty());
  EXPECT_EQ(root->GetFirstChild(), nullptr);
  EXPECT_EQ(root->GetLastChild(), nullptr);
  EXPECT_EQ(root->GetNext(), nullptr);
  EXPECT_EQ(root->GetPrevious(), nullptr);

  std::vector<const RenderNode*> expected;
  for (int i = 0; i < 64; ++i) {
    auto* block = tree.AppendChild<RenderBlock>(root, {0, i * 7.f, 320, 7});
    expected.push_back(block);
    // Node IDs include descendants, while sibling indices are parent-local.
    tree.AppendChild<RenderBlock>(block, {1, 2, 10, 3});
  }
  ASSERT_EQ(root->GetChildren(), expected);
  for (size_t i = 0; i < expected.size(); ++i) {
    const auto* child = root->GetChild(i);
    EXPECT_EQ(child, expected[i]);
    EXPECT_EQ(child->GetParent(), root);
    EXPECT_EQ(tree.GetNode(child->GetId()), child);
    EXPECT_EQ(child->GetPrevious(), i == 0 ? nullptr : expected[i - 1]);
    EXPECT_EQ(child->GetNext(),
              i + 1 == expected.size() ? nullptr : expected[i + 1]);
    ASSERT_EQ(child->GetChildCount(), 1);
    EXPECT_EQ(child->GetChild(0)->GetParent(), child);
  }
}

TEST(MarkdownRenderTreeTest, KeepsPaintValuesAfterLayoutTreeIsReleased) {
  std::unique_ptr<MarkdownRenderTree> tree;
  {
    MarkdownLayoutTree layout;
    auto* quote = layout.AppendChild<LayoutQuote>(layout.GetRoot());
    quote->box_style_.border_width_ = {1, 2, 3, 4};
    quote->box_style_.border_radius_ = 6;
    quote->box_style_.border_color_ = 0xff123456u;
    quote->background_color_ = 0x80112233u;
    quote->line_style_.line_.width_ = 5;
    quote->line_style_.line_.line_type_ = MarkdownLineType::kDashed;
    quote->scroll_x_ = true;
    quote->box_style_.margin_ = {8, 0, 0, 4};
    quote->box_style_.min_width_ = 244;
    layout.AppendChild<LayoutSplit>(quote)->line_style_.width_ = 46;
    layout.Layout({124, 100});
    tree = layout.BuildRenderTree();
  }
  const auto* block =
      static_cast<const RenderBlock*>(tree->GetRoot()->GetFirstChild());
  ASSERT_EQ(tree->GetScrollableRegions().size(), 1u);
  EXPECT_EQ(tree->GetScrollableRegions().front(), block);
  EXPECT_EQ(block->border_width_.top_, 1);
  EXPECT_EQ(block->border_width_.left_, 4);
  EXPECT_EQ(block->border_color_, 0xff123456u);
  EXPECT_EQ(block->border_radius_, 6);
  EXPECT_EQ(block->background_color_, 0x80112233u);
  ASSERT_EQ(block->line_attachments_.size(), 1u);
  const auto& line = block->line_attachments_.front();
  EXPECT_EQ(line.start_, (PointF{2.5f, 0}));
  EXPECT_EQ(line.end_, (PointF{2.5f, 50}));
  EXPECT_EQ(line.style_.width_->CalculateLengthValue({}), 5);
  EXPECT_EQ(line.style_.line_type_, MarkdownLineType::kDashed);
  EXPECT_TRUE(block->scroll_x_);
  EXPECT_EQ(block->viewport_rect_, RectF::MakeWH(120, 50));
  EXPECT_EQ(block->content_width_, 250);
}

TEST(MarkdownRenderTreeTest, DrawsQuoteAttachmentInBlockCoordinates) {
  LayoutQuote quote;
  auto& line = quote.line_style_.line_;
  line.line_type_ = MarkdownLineType::kSolid;
  line.color_ = 0xff123456u;
  line.width_ = 4;
  line.shrink_ = 3;
  RenderBlock block({8, 10, 120, 50}, quote);
  MockMarkdownCanvas canvas(nullptr);
  auto context = CreateTestMarkdownSharedContext();
  canvas.StartPaint();
  block.Draw(&canvas, context.get());
  canvas.EndPaint();

  const auto& ops = canvas.GetJson();
  ASSERT_EQ(ops.Size(), 1u);
  ASSERT_EQ(ops[0].Size(), 1u);
  const auto& op = ops[0][0];
  EXPECT_STREQ(op["op"].GetString(), "line");
  EXPECT_EQ(op["p1"]["x"].GetFloat(), 10);
  EXPECT_EQ(op["p2"]["x"].GetFloat(), 10);
  EXPECT_EQ(op["p1"]["y"].GetFloat(), 13);
  EXPECT_EQ(op["p2"]["y"].GetFloat(), 57);
  EXPECT_EQ(op["painter"]["stroke_width"].GetFloat(), 4);
  EXPECT_EQ(op["painter"]["stroke_color"].GetUint(), line.color_);
  EXPECT_EQ(canvas.GetLastLineCap(), tttext::Cap::kButt_Cap);
}

TEST(MarkdownRenderTreeTest, PositiveQuoteRadiusUsesFullRoundCaps) {
  LayoutQuote quote;
  auto& line = quote.line_style_.line_;
  line.line_type_ = MarkdownLineType::kSolid;
  line.width_ = 4;
  line.shrink_ = 3;
  MockMarkdownCanvas canvas(nullptr);
  auto context = CreateTestMarkdownSharedContext();
  for (float radius : {0.5f, 8.f}) {
    line.radius_ = radius;
    RenderBlock block({0, 0, 120, 50}, quote);
    canvas.StartPaint();
    block.Draw(&canvas, context.get());
    canvas.EndPaint();

    EXPECT_EQ(canvas.GetLastLineCap(), tttext::Cap::kRound_Cap);
    const auto& ops = canvas.GetJson();
    ASSERT_EQ(ops.Size(), 1u);
    ASSERT_EQ(ops[0].Size(), 1u);
    const auto& op = ops[0][0];
    ASSERT_STREQ(op["op"].GetString(), "line");
    EXPECT_EQ(op["p1"]["y"].GetFloat(), 5);
    EXPECT_EQ(op["p2"]["y"].GetFloat(), 45);
  }
}

TEST(MarkdownRenderTreeTest, KeepsGapsBetweenRoundQuoteDashes) {
  LayoutQuote quote;
  auto& line = quote.line_style_.line_;
  line.line_type_ = MarkdownLineType::kDashed;
  line.width_ = 2;
  line.color_ = 0xff112233u;
  line.shrink_ = 1;
  const auto bounds = RectF::MakeWH(40, 14);
  MockMarkdownCanvas canvas(nullptr);
  auto context = CreateTestMarkdownSharedContext();
  const float density = MarkdownScreenMetrics::GetDensity();
  MarkdownScreenMetrics::SetDensity(2);
  canvas.StartPaint();
  RenderBlock(bounds, quote).Draw(&canvas, context.get());
  line.radius_ = 1;
  RenderBlock(bounds, quote).Draw(&canvas, context.get());
  canvas.EndPaint();
  MarkdownScreenMetrics::SetDensity(density);

  const auto& ops = canvas.GetJson();
  ASSERT_EQ(ops.Size(), 1u);
  ASSERT_EQ(ops[0].Size(), 2u);
  ASSERT_STREQ(ops[0][0]["op"].GetString(), "draw path");
  const auto& path = ops[0][0]["path"];
  ASSERT_EQ(path.Size(), 6u);
  EXPECT_EQ(path[0]["point"]["y"].GetFloat(), 1);
  EXPECT_EQ(path[1]["point"]["y"].GetFloat(), 3.5f);
  EXPECT_FLOAT_EQ(path[5]["point"]["y"].GetFloat(), 13);
  ASSERT_STREQ(ops[0][1]["op"].GetString(), "draw path");
  EXPECT_EQ(canvas.GetLastLineCap(), tttext::Cap::kRound_Cap);
  const auto& round_path = ops[0][1]["path"];
  ASSERT_EQ(round_path.Size(), 4u);
  EXPECT_STREQ(round_path[0]["type"].GetString(), "move");
  EXPECT_STREQ(round_path[1]["type"].GetString(), "line");
  EXPECT_STREQ(round_path[2]["type"].GetString(), "move");
  EXPECT_STREQ(round_path[3]["type"].GetString(), "line");
  EXPECT_EQ(round_path[0]["point"]["y"].GetFloat(), 2);
  EXPECT_EQ(round_path[1]["point"]["y"].GetFloat(), 4.5f);
  EXPECT_EQ(round_path[2]["point"]["y"].GetFloat(), 9.5f);
  EXPECT_EQ(round_path[3]["point"]["y"].GetFloat(), 12);
}

TEST(MarkdownRenderTreeTest, OmitsDisabledAndCollapsedQuoteLines) {
  LayoutQuote quote;
  auto& line = quote.line_style_.line_;
  const auto bounds = RectF::MakeWH(40, 10);
  line.width_ = 2;
  EXPECT_TRUE(RenderBlock(bounds, quote).line_attachments_.empty());
  line.line_type_ = MarkdownLineType::kDashed;
  line.shrink_ = 5;
  EXPECT_TRUE(RenderBlock(bounds, quote).line_attachments_.empty());
}

TEST(MarkdownRenderTreeTest, UsesRowAndCellBordersForGridLines) {
  MarkdownLayoutTree layout;
  MarkdownStyle style{};
  style.table_.table_.table_border_ = MarkdownTableBorder::kFullRect;
  style.table_.table_.table_split_ = MarkdownTableSplit::kAll;
  style.table_.border_.border_width_ = 2;
  MarkdownLayoutTableBuilder builder(layout, layout.GetRoot(), style);
  builder.AppendRow(true);
  auto* row = builder.AppendRow();
  builder.AppendCell(row);
  auto* cell = builder.AppendCell(row);

  MarkdownRenderTree tree;
  auto* row_box =
      tree.AppendChild<RenderBlock>(tree.GetRoot(), {0, 20, 100, 20}, *row);
  auto* cell_box =
      tree.AppendChild<RenderBlock>(row_box, {50, 2, 50, 18}, *cell);
  EXPECT_EQ(row_box->border_width_.top_, 2);
  EXPECT_EQ(cell_box->border_width_.left_, 2);
  EXPECT_TRUE(cell_box->line_attachments_.empty());
}

TEST(MarkdownRenderTreeTest, DrawsChessboardColorsOnceWithVisibleGridLines) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  MarkdownStyle style{};
  style.table_.table_.table_border_ = MarkdownTableBorder::kFullRect;
  style.table_.table_.table_split_ = MarkdownTableSplit::kAll;
  style.table_.table_.table_background_ = MarkdownTableBackground::kChessBoard;
  style.table_.table_.background_color_ = 0xff010203;
  style.table_.table_.alt_color_ = 0x80112233;
  style.table_.border_.border_width_ = 2;
  style.table_.border_.border_color_ = 0xff445566;
  style.table_cell_.base_.background_color_ = 0x80778899;
  style.table_cell_.block_.padding_top_ = 10;
  style.table_header_.base_.background_color_ = 0xffaabbcc;
  style.table_header_.block_.padding_top_ = 10;
  style.table_.block_.min_width_ = 60;
  MarkdownLayoutTableBuilder builder(layout, layout.GetRoot(), style);
  auto* header = builder.AppendRow(true);
  builder.AppendCell(header);
  builder.AppendCell(header);
  auto* row = builder.AppendRow();
  builder.AppendCell(row);
  builder.AppendCell(row);
  layout.Layout({100, 80});
  auto tree = layout.BuildRenderTree();
  MockMarkdownCanvas canvas(nullptr);
  canvas.StartPaint();
  tree->GetRoot()->Draw(&canvas, context.get());
  canvas.EndPaint();

  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 8u);
  EXPECT_EQ(ops[0]["painter"]["stroke_color"].GetUint(), 0xff445566u);
  EXPECT_EQ(ops[1]["painter"]["fill_color"].GetUint(), 0xff010203u);
  EXPECT_EQ(ops[2]["painter"]["fill_color"].GetUint(), 0x80112233u);
  EXPECT_EQ(ops[3]["painter"]["fill_color"].GetUint(), 0xff445566u);
  EXPECT_EQ(ops[4]["painter"]["fill_color"].GetUint(), 0x80112233u);
  EXPECT_EQ(ops[4]["rect"]["left"].GetFloat(), 2);
  EXPECT_EQ(ops[4]["rect"]["top"].GetFloat(), 14);
  EXPECT_EQ(ops[5]["painter"]["fill_color"].GetUint(), 0xff010203u);
  EXPECT_EQ(ops[6]["rect"]["left"].GetFloat(), 31);
  EXPECT_EQ(ops[6]["rect"]["right"].GetFloat(), 33);
  EXPECT_EQ(ops[7]["painter"]["fill_color"].GetUint(), 0xff445566u);
  EXPECT_EQ(ops[7]["rect"]["top"].GetFloat(), 12);
  EXPECT_EQ(ops[7]["rect"]["bottom"].GetFloat(), 14);

  // A cell drawn on its own still owns its fill and uses row coordinates.
  const auto* table = tree->GetRoot()->GetFirstChild();
  const auto* cell = table->GetLastChild()->GetFirstChild();
  canvas.StartPaint();
  cell->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& standalone = canvas.GetJson()[0];
  ASSERT_EQ(standalone.Size(), 1u);
  EXPECT_EQ(standalone[0]["painter"]["fill_color"].GetUint(), 0x80112233u);
  EXPECT_EQ(standalone[0]["rect"]["top"].GetFloat(), 2);
}

TEST(MarkdownRenderTreeTest,
     ClipsBorderlessChessboardWithoutFillingTransparentCells) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  MarkdownStyle style{};
  style.table_.table_.table_background_ = MarkdownTableBackground::kChessBoard;
  style.table_.table_.background_color_ = 0x80112233;
  style.table_.table_.alt_color_ = 0;
  style.table_.border_.border_radius_ = 4;
  style.table_.block_.min_width_ = 60;
  style.table_cell_.base_.background_color_ = 0xffaabbcc;
  style.table_cell_.block_.padding_top_ = 10;
  MarkdownLayoutTableBuilder builder(layout, layout.GetRoot(), style);
  auto* row = builder.AppendRow();
  builder.AppendCell(row);
  builder.AppendCell(row);
  layout.Layout({100, 80});
  auto tree = layout.BuildRenderTree();
  MockMarkdownCanvas canvas(nullptr);
  canvas.StartPaint();
  tree->GetRoot()->Draw(&canvas, context.get());
  canvas.EndPaint();

  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 2u);
  ASSERT_STREQ(ops[0]["op"].GetString(), "clip path");
  EXPECT_EQ(ops[0]["path"][0]["rect"]["right"].GetFloat(), 60);
  ASSERT_STREQ(ops[1]["op"].GetString(), "rect");
  EXPECT_EQ(ops[1]["painter"]["fill_color"].GetUint(), 0x80112233u);
  EXPECT_EQ(ops[1]["rect"]["right"].GetFloat(), 30);
}

TEST(MarkdownRenderTreeTest, LimitsTableBorderAndTextToRevealedRows) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* table = layout.AppendChild<LayoutTable>(layout.GetRoot());
  table->background_color_ = 0xff123456;
  table->box_style_.border_width_ = {2, 2, 2, 2};
  table->box_style_.border_color_ = 0xff654321;
  auto append = [&](LayoutTableRow* row, const char* text) {
    auto* cell = layout.AppendChild<LayoutTableCell>(row);
    auto* paragraph = layout.AppendChild<LayoutParagraph>(cell);
    paragraph->paragraph_style_.SetLineHeightInPxExact(14);
    MarkdownLayoutTreeBuilder::AppendText(layout, paragraph, text)
        ->style_.SetTextSize(10);
  };
  auto* first = layout.AppendChild<LayoutTableRow>(table);
  append(first, "甲");
  append(first, "乙");
  append(layout.AppendChild<LayoutTableRow>(table), "丙丁");
  layout.Layout({120, 200, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  MockMarkdownCanvas canvas(&loader);
  for (int count : {1, 2, 3}) {
    canvas.StartPaint();
    tree->Draw(&canvas, context.get(), count);
    canvas.EndPaint();
    const auto& ops = canvas.GetJson()[0];
    ASSERT_EQ(ops.Size(), 2u + count);
    const float height = count <= 2 ? 18 : 32;
    EXPECT_EQ(ops[0]["rect"]["bottom"].GetFloat(), height);
    EXPECT_EQ(ops[1]["rect"]["bottom"].GetFloat(), height - 1);
  }
  EXPECT_STREQ(canvas.GetJson()[0][4]["text"].GetString(), "丙");
}

TEST(MarkdownRenderTreeTest, CapturesPunctuationBreaksWhenCreatingParagraphs) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree tree;
  tttext::Style defaults;
  defaults.SetTextSize(10);
  tttext::ParagraphStyle style;
  style.SetDefaultStyle(defaults);
  style.SetLineHeightInPxExact(12);
  for (bool allow : {false, true}) {
    style.AllowBreakAroundPunctuation(allow);
    auto* node = tree.AppendChild<LayoutParagraph>(tree.GetRoot(), style);
    MarkdownLayoutTreeBuilder::AppendText(tree, node, "甲乙，丙");
  }
  tree.Layout({20, 100, -1, context.get()});
  auto result = tree.BuildRenderTree();
  ASSERT_EQ(result->GetNodeCount(), 3u);
  const auto* avoid = static_cast<const RenderParagraph*>(result->GetNode(1));
  const auto* allow = static_cast<const RenderParagraph*>(result->GetNode(2));
  EXPECT_EQ(avoid->GetRegion()->GetLine(0)->GetCharCount(), 1u);
  EXPECT_EQ(allow->GetRegion()->GetLine(0)->GetCharCount(), 2u);
}

TEST(MarkdownRenderTreeTest, PaintsInlineAttachmentsAroundTextAndImages) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree layout;
  auto* node = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  node->box_style_.margin_ = {5, 0, 0, 7};
  node->box_style_.padding_ = {3, 0, 0, 2};
  tttext::Style font;
  font.SetTextSize(10);
  node->paragraph_style_.SetDefaultStyle(font);
  node->paragraph_style_.SetLineHeightInPxExact(20);
  MarkdownLayoutTreeBuilder::AppendText(layout, node, "甲");
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, node, LayoutPlaceholder::Image{"pic.png", 12, 10});
  MarkdownLayoutTreeBuilder::AppendText(layout, node, "乙");

  auto foreground = std::make_shared<MarkdownTextAttachment>();
  foreground->attachment_layer_ = AttachmentLayer::kForeGround;
  foreground->start_index_ = 1;
  foreground->end_index_ = 2;
  auto& line = foreground->border_bottom_;
  line.line_type_ = MarkdownLineType::kSolid;
  line.color_ = 0xff123456;
  line.width_ =
      std::make_unique<MarkdownLengthValue>(2, StyleValuePattern::kRawPx);
  auto background = std::make_shared<MarkdownTextAttachment>();
  background->end_index_ = 3;
  background->rect_.color_ = 0x80112233;
  node->inline_attachments_ = {foreground, background};
  layout.Layout({100, 60, -1, context.get()});
  auto tree = layout.BuildRenderTree();

  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  canvas.Save();
  canvas.Translate(4, 6);
  tree->GetRoot()->Draw(&canvas, context.get());
  canvas.Restore();
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 5u);
  ASSERT_STREQ(ops[0]["op"].GetString(), "rect");
  EXPECT_EQ(ops[0]["painter"]["fill_color"].GetUint(), 0x80112233u);
  EXPECT_EQ(ops[0]["rect"]["left"].GetFloat(), 13);
  EXPECT_EQ(ops[0]["rect"]["right"].GetFloat(), 45);
  EXPECT_EQ(ops[0]["rect"]["top"].GetFloat(), 14);
  EXPECT_EQ(ops[0]["rect"]["bottom"].GetFloat(), 34);
  EXPECT_STREQ(ops[1]["op"].GetString(), "glyphs");
  ASSERT_STREQ(ops[2]["op"].GetString(), "image");
  EXPECT_EQ(ops[2]["rect"]["left"].GetFloat(), 23);
  EXPECT_STREQ(ops[3]["op"].GetString(), "glyphs");
  ASSERT_STREQ(ops[4]["op"].GetString(), "line");
  EXPECT_EQ(ops[4]["p1"]["x"].GetFloat(), 23);
  EXPECT_EQ(ops[4]["p2"]["x"].GetFloat(), 35);
  EXPECT_EQ(ops[4]["p1"]["y"].GetFloat(), 33);

  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), 1);
  canvas.EndPaint();
  const auto& before_image = canvas.GetJson()[0];
  ASSERT_EQ(before_image.Size(), 3u);
  ASSERT_STREQ(before_image[0]["op"].GetString(), "clip");
  EXPECT_EQ(before_image[0]["rect"]["right"].GetFloat(), 19);
  EXPECT_STREQ(before_image[2]["text"].GetString(), "甲");

  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), 2);
  canvas.EndPaint();
  const auto& with_image = canvas.GetJson()[0];
  ASSERT_EQ(with_image.Size(), 5u);
  EXPECT_EQ(with_image[0]["rect"]["right"].GetFloat(), 31);
  EXPECT_STREQ(with_image[3]["op"].GetString(), "image");
  EXPECT_STREQ(with_image[4]["op"].GetString(), "line");
}

TEST(MarkdownRenderTreeTest, KeepsWrappedAttachmentsWithTheirVisibleLines) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  std::unique_ptr<MarkdownRenderTree> full;
  std::unique_ptr<MarkdownRenderTree> clipped;
  {
    MarkdownLayoutTree layout;
    auto* node = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
    node->paragraph_style_.SetLineHeightInPxExact(14);
    MarkdownLayoutTreeBuilder::AppendText(layout, node, "甲乙丙丁戊己")
        ->style_.SetTextSize(10);
    auto span = std::make_shared<MarkdownTextAttachment>();
    span->start_index_ = 1;
    span->end_index_ = 5;
    span->rect_.color_ = 0xff123456;
    auto tail = std::make_shared<MarkdownTextAttachment>();
    tail->start_index_ = 5;
    tail->end_index_ = 6;
    tail->rect_.color_ = 0xffabcdef;
    node->inline_attachments_ = {span, tail};
    layout.Layout({30, 100, -1, context.get()});
    full = layout.BuildRenderTree();
    layout.Layout({30, 100, 1, context.get()});
    clipped = layout.BuildRenderTree();
  }
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  full->GetRoot()->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  // Each line clips a different half of the same 40 px background.
  ASSERT_EQ(ops.Size(), 7u);
  ASSERT_STREQ(ops[0]["op"].GetString(), "clip");
  EXPECT_EQ(ops[0]["rect"]["right"].GetFloat(), 30);
  ASSERT_STREQ(ops[1]["op"].GetString(), "rect");
  EXPECT_EQ(ops[1]["rect"]["left"].GetFloat(), 10);
  EXPECT_EQ(ops[1]["rect"]["right"].GetFloat(), 50);
  ASSERT_STREQ(ops[2]["op"].GetString(), "clip");
  EXPECT_EQ(ops[2]["rect"]["left"].GetFloat(), 0);
  ASSERT_STREQ(ops[3]["op"].GetString(), "rect");
  EXPECT_EQ(ops[3]["rect"]["left"].GetFloat(), -20);
  EXPECT_EQ(ops[3]["rect"]["right"].GetFloat(), 20);
  EXPECT_EQ(ops[3]["rect"]["top"].GetFloat(), 14);
  EXPECT_EQ(ops[4]["painter"]["fill_color"].GetUint(), 0xffabcdefu);
  EXPECT_STREQ(ops[5]["op"].GetString(), "glyphs");
  EXPECT_STREQ(ops[6]["op"].GetString(), "glyphs");

  canvas.StartPaint();
  full->Draw(&canvas, context.get(), 4);
  canvas.EndPaint();
  const auto& prefix = canvas.GetJson()[0];
  ASSERT_EQ(prefix.Size(), 6u);
  EXPECT_EQ(prefix[2]["rect"]["right"].GetFloat(), 10);
  EXPECT_EQ(prefix[3]["rect"]["left"].GetFloat(), -20);
  EXPECT_EQ(prefix[3]["rect"]["right"].GetFloat(), 20);
  EXPECT_STREQ(prefix[5]["text"].GetString(), "丁");

  canvas.StartPaint();
  clipped->GetRoot()->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& visible = canvas.GetJson()[0];
  ASSERT_EQ(visible.Size(), 3u);
  ASSERT_STREQ(visible[0]["op"].GetString(), "clip");
  EXPECT_EQ(visible[0]["rect"]["right"].GetFloat(), 30);
  EXPECT_EQ(visible[0]["rect"]["bottom"].GetFloat(), 14);
  ASSERT_STREQ(visible[1]["op"].GetString(), "rect");
  EXPECT_EQ(visible[1]["painter"]["fill_color"].GetUint(), 0xff123456u);
  EXPECT_EQ(visible[1]["rect"]["left"].GetFloat(), 10);
  EXPECT_EQ(visible[1]["rect"]["right"].GetFloat(), 30);
  EXPECT_STREQ(visible[2]["op"].GetString(), "glyphs");
}

TEST(MarkdownRenderTreeTest, LoadsStyledImageUsingTheLayoutContext) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree tree;
  tttext::ParagraphStyle style;
  style.SetLineHeightInPxExact(36);
  auto* node = tree.AppendChild<LayoutParagraph>(tree.GetRoot(), style);
  LayoutPlaceholder::Image image{"invalid", 24, 16};
  image.image_style_.enable_alt_text_ = false;
  image.image_style_.alt_image_ = "backup.png";
  auto& caption = image.caption_.emplace();
  caption.text_ = "note";
  tttext::Style defaults;
  defaults.SetTextSize(10);
  caption.style_.SetDefaultStyle(defaults);
  caption.style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendPlaceholder(tree, node, std::move(image));

  context->SetResourceLoader(&loader);
  tree.Layout({120, 100, -1, context.get()});
  auto result = tree.BuildRenderTree();
  ASSERT_EQ(result->GetImages().size(), 1u);
  const auto& loaded = result->GetImages().front();
  EXPECT_EQ(loaded.url_, "invalid");
  EXPECT_EQ(loaded.char_index_, 0);
  EXPECT_EQ(loaded.image_->GetAdvance(), 24);  // The caption is wider.
  ASSERT_EQ(result->GetNodeCount(), 2u);
  const auto* text = static_cast<const RenderParagraph*>(result->GetNode(1));
  ASSERT_EQ(text->GetRegion()->GetLineCount(), 1u);
  auto* line = text->GetRegion()->GetLine(0);
  EXPECT_EQ(line->GetParagraph()->GetParagraphStyle().GetLineHeightRule(),
            tttext::RulerType::kExact);
  EXPECT_EQ(line->GetLineWidth(), 40);
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  result->GetRoot()->Draw(&canvas, context.get());
  canvas.EndPaint();
  EXPECT_NE(canvas.GetResult().find("backup.png"), std::string::npos);
  EXPECT_NE(canvas.GetResult().find("note"), std::string::npos);
  const auto slot = result->GetTextCharBoundingRect({0, 1}).front();
  const float top = slot.GetTop();
  // The drawable includes the caption and the space beside the centered image.
  const std::vector<const MarkdownImage*> expected{&loaded};
  EXPECT_EQ(result->GetImageByViewRect({0, top, 8, 16}), expected);
  EXPECT_EQ(result->GetImageByViewRect({0, top + 16, 40, 14}), expected);
  EXPECT_TRUE(result->GetImageByViewRect({40, top, 1, 30}).empty());
  EXPECT_TRUE(result->GetImageByViewRect({0, top + 30, 40, 1}).empty());
  EXPECT_EQ(result->GetClickTargetByPoint({1, top + 1}).image_, &loaded);
  EXPECT_EQ(result->GetClickTargetByPoint({1, top + 20}).image_, &loaded);
  EXPECT_EQ(result->GetClickTargetByPoint({40, top + 1}).image_, nullptr);
}

TEST(MarkdownRenderTreeTest, BuildsStyledRunsFromParagraphChildren) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree tree;
  auto* node = tree.AppendChild<LayoutParagraph>(tree.GetRoot());
  auto defaults = node->paragraph_style_.GetDefaultStyle();
  defaults.SetTextSize(16);
  defaults.SetForegroundColor(tttext::TTColor(0xff123456));
  node->paragraph_style_.SetDefaultStyle(defaults);
  node->paragraph_style_.SetHorizontalAlign(
      tttext::ParagraphHorizontalAlignment::kCenter);
  node->paragraph_style_.SetFirstLineIndentInPx(4);
  node->paragraph_style_.SetLineHeightInPxAtLeast(24);
  MarkdownLayoutTreeBuilder::AppendText(tree, node, "Hi");
  auto* word = MarkdownLayoutTreeBuilder::AppendText(tree, node, "you");
  word->style_.SetBold(true);
  word->style_.SetItalic(true);
  word->style_.SetTextSize(20);
  word->style_.SetForegroundColor(tttext::TTColor(0xffabcdef));
  word->style_.SetBaselineOffset(2);
  word->style_.SetDecorationStyle(tttext::LineType::kSolid);
  word->style_.SetDecorationType(tttext::DecorationType::kUnderLine);
  word->style_.SetDecorationColor(tttext::TTColor(0xffabcdef));
  word->style_.SetDecorationThicknessMultiplier(1);
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, node, LayoutPlaceholder::InlineSpace{6});
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, node, LayoutPlaceholder::Image{"pic.png", 24, 30});
  MarkdownLayoutTreeBuilder::AppendText(tree, node, "!!");

  EXPECT_FALSE(tree.Layout({240, 100, -1, context.get()}).overflow_);
  auto result = tree.BuildRenderTree();
  ASSERT_EQ(result->GetNodeCount(), 2u);
  auto* region =
      static_cast<const RenderParagraph*>(result->GetNode(1))->GetRegion();
  ASSERT_EQ(region->GetLineCount(), 1u);
  auto* line = region->GetLine(0);
  auto* paragraph = line->GetParagraph();
  // A space affects width only. An image occupies one character.
  EXPECT_EQ(paragraph->GetCharCount(), 8u);
  EXPECT_EQ(paragraph->GetContentString(0, 5), "Hiyou");
  EXPECT_EQ(paragraph->GetContentString(6, 2), "!!");
  EXPECT_GE(line->GetLineHeight(), 30);
  EXPECT_EQ(paragraph->GetParagraphStyle().GetLineHeightRule(),
            tttext::RulerType::kAtLeast);
  EXPECT_EQ(paragraph->GetParagraphStyle().GetFirstLineIndentInPx(), 4);
  EXPECT_EQ(paragraph->GetParagraphStyle().GetHorizontalAlign(),
            tttext::ParagraphHorizontalAlignment::kCenter);
  tttext::Style style;
  // Query inside each run. Textra includes the end position of the prior run.
  paragraph->QueryStyle(3, &style);
  EXPECT_EQ(style.GetTextSize(), 20);
  EXPECT_TRUE(style.GetBold());
  EXPECT_TRUE(style.GetItalic());
  EXPECT_EQ(style.GetForegroundColor().GetPlainColor(), 0xffabcdefu);
  EXPECT_EQ(style.GetBaselineOffset(), 2);
  EXPECT_EQ(style.GetDecorationType(), tttext::DecorationType::kUnderLine);
  paragraph->QueryStyle(7, &style);
  EXPECT_EQ(style.GetTextSize(), 16);
  EXPECT_FALSE(style.GetBold());
  EXPECT_EQ(style.GetForegroundColor().GetPlainColor(), 0xff123456u);

  word->text_ = "there";
  tree.Layout({240, 100, -1, context.get()});
  auto updated = tree.BuildRenderTree();
  const auto* replacement =
      static_cast<const RenderParagraph*>(updated->GetNode(1));
  EXPECT_EQ(replacement->GetParagraph()->GetContentString(0, 7), "Hithere");
  EXPECT_EQ(paragraph->GetContentString(0, 5), "Hiyou");
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  result->GetRoot()->Draw(&canvas, context.get());
  canvas.EndPaint();
  EXPECT_NE(canvas.GetResult().find("pic.png"), std::string::npos);
}

TEST(MarkdownRenderTreeTest, ResolvesAdjacentPlaceholdersAtLayoutWidth) {
  class Loader final : public MockMarkdownResourceLoader {
   public:
    std::shared_ptr<MarkdownDrawable> LoadInlineView(const char* id,
                                                     float width,
                                                     float height) override {
      EXPECT_STREQ(id, "badge");
      EXPECT_EQ(width, 180);
      return LoadImage(id, 20, 14, width, height, 0);
    }

    std::shared_ptr<MarkdownDrawable> LoadFormula(const char* text, float size,
                                                  uint32_t color, float width,
                                                  bool display) override {
      EXPECT_STREQ(text, "x+1");
      EXPECT_EQ(size, 16);
      EXPECT_EQ(color, 0xff112233u);
      EXPECT_FALSE(display);
      EXPECT_EQ(width, 180);
      return LoadImage(text, 30, 14, width, -1, 0);
    }

    MarkdownReplacementView LoadReplacementView(void* data, int32_t id,
                                                float width,
                                                float height) override {
      EXPECT_EQ(*static_cast<int*>(data), 42);
      EXPECT_EQ(id, 7);
      EXPECT_EQ(width, 180);
      return {LoadImage("replacement", 25, 14, width, height, 0), "alt"};
    }
  } loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  int replacement_data = 42;
  MarkdownLayoutTree tree;
  auto* node = tree.AppendChild<LayoutParagraph>(tree.GetRoot());
  node->box_style_.padding_ = {0, 10, 0, 10};
  auto defaults = node->paragraph_style_.GetDefaultStyle();
  defaults.SetTextSize(16);
  defaults.SetForegroundColor(tttext::TTColor(0xff112233));
  node->paragraph_style_.SetDefaultStyle(defaults);
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, node, LayoutPlaceholder::InlineView{"badge"}, "badge text");
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, node, LayoutPlaceholder::Formula{"x+1"}, "$x+1$");
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, node, LayoutPlaceholder::Replacement{&replacement_data, 7});
  EXPECT_FALSE(tree.Layout({200, 100, -1, context.get()}).overflow_);
  auto result = tree.BuildRenderTree();
  ASSERT_EQ(result->GetNodeCount(), 2u);
  const auto* text = static_cast<const RenderParagraph*>(result->GetNode(1));
  EXPECT_EQ(text->GetParagraph()->GetCharCount(), 3u);
  ASSERT_EQ(text->GetRegion()->GetLineCount(), 1u);
  EXPECT_EQ(text->GetRegion()->GetLine(0)->GetLineWidth(), 75);
  EXPECT_EQ(text->GetText({0, 3}), "badge text$x+1$alt");
  EXPECT_EQ(text->GetText({2, 3}), "alt");
}

TEST(MarkdownRenderTreeTest, PlacesBulletAtStartOfFirstVisibleParagraph) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* item = layout.AppendChild<LayoutListItem>(layout.GetRoot());
  item->box_style_.margin_ = {2, 3, 0, 5};
  item->box_style_.padding_ = {1, 5, 0, 4};
  MarkdownUnorderedListMarkerStyle bullet{};
  bullet.size_.width_ = 8;
  bullet.block_.margin_left_ = 2;
  bullet.block_.margin_right_ = 3;
  bullet.align_.vertical_align_ = MarkdownVerticalAlign::kCenter;
  item->marker_.emplace(bullet);
  layout.AppendChild<LayoutParagraph>(item);
  auto* group = layout.AppendChild<LayoutBlock>(item);
  group->box_style_.margin_.top_ = 2;
  auto* body = layout.AppendChild<LayoutParagraph>(group);
  body->box_style_.padding_.top_ = 2;
  body->paragraph_style_.SetLineHeightInPxExact(16);
  body->paragraph_style_.SetWriteDirection(tttext::WriteDirection::kLTR);
  MarkdownLayoutTreeBuilder::AppendText(layout, body, "甲乙丙丁")
      ->style_.SetTextSize(10);
  layout.AppendChild<LayoutSplit>(item)->line_style_.width_ = 3;

  // The same 30 px text column applies to both lines and the next block.
  EXPECT_EQ(layout.Layout({60, 80, -1, context.get()}).line_count_, 2);
  auto ltr = layout.BuildRenderTree();
  ASSERT_EQ(ltr->GetNodeCount(), 4u);
  EXPECT_EQ(ltr->GetText({0, 4}), "- 甲乙丙丁\n");
  ASSERT_EQ(ltr->GetNode(1)->GetType(), RenderNodeType::kBlock);
  const auto* left = static_cast<const RenderBlock*>(ltr->GetNode(1));
  ASSERT_NE(left->marker_, nullptr);
  EXPECT_EQ(left->GetPageOrigin(), (PointF{5, 2}));
  EXPECT_EQ(left->marker_->rect_, RectF(6, 9, 8, 8));
  ASSERT_EQ(left->GetChildCount(), 2);
  EXPECT_EQ(left->GetCharRange().end_, 4);
  EXPECT_EQ(left->GetFirstChild()->GetCharRange().start_, 0);
  EXPECT_EQ(left->GetFirstChild()->GetRect(), RectF(17, 5, 30, 32));
  EXPECT_EQ(left->GetLastChild()->GetRect(), RectF(17, 37, 30, 3));

  body->paragraph_style_.SetWriteDirection(tttext::WriteDirection::kRTL);
  EXPECT_EQ(layout.Layout({60, 80, -1, context.get()}).line_count_, 2);
  auto rtl = layout.BuildRenderTree();
  ASSERT_EQ(rtl->GetNodeCount(), 4u);
  const auto* right = static_cast<const RenderBlock*>(rtl->GetNode(1));
  ASSERT_NE(right->marker_, nullptr);
  EXPECT_EQ(right->marker_->rect_, RectF(37, 9, 8, 8));
  ASSERT_EQ(right->GetChildCount(), 2);
  EXPECT_EQ(right->GetFirstChild()->GetRect(), RectF(4, 5, 30, 32));
  EXPECT_EQ(right->GetLastChild()->GetRect(), RectF(4, 37, 30, 3));
  EXPECT_EQ(left->marker_->rect_, RectF(6, 9, 8, 8));

  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  for (const auto* block : {left, right}) {
    canvas.StartPaint();
    block->Draw(&canvas, context.get());
    canvas.EndPaint();
    const auto& ops = canvas.GetJson();
    ASSERT_EQ(ops.Size(), 1u);
    ASSERT_GE(ops[0].Size(), 3u);
    ASSERT_STREQ(ops[0][0]["op"].GetString(), "circle");
    EXPECT_EQ(ops[0][0]["center"]["x"].GetFloat(), block == left ? 15 : 46);
    EXPECT_EQ(ops[0][0]["center"]["y"].GetFloat(), 15);
    EXPECT_STREQ(ops[0][1]["op"].GetString(), "glyphs");
    EXPECT_STREQ(ops[0][ops[0].Size() - 1]["op"].GetString(), "line");
  }
}

TEST(MarkdownRenderTreeTest, AlignsTaskMarkerAndKeepsItWithVisibleText) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* item = layout.AppendChild<LayoutListItem>(layout.GetRoot());
  item->background_color_ = 0xff123456;
  item->write_direction_ = tttext::WriteDirection::kRTL;
  item->marker_.emplace(LayoutListMarker::Task{
      MarkdownTaskState::kChecked, {12, 4, 0xff112233, 0xffffffff}, 10});
  auto* body = layout.AppendChild<LayoutParagraph>(item);
  body->paragraph_style_.SetLineHeightInPxExact(22);
  body->paragraph_style_.SetWriteDirection(tttext::WriteDirection::kLTR);
  MarkdownLayoutTreeBuilder::AppendText(layout, body, "A\nB")
      ->style_.SetTextSize(10);

  EXPECT_TRUE(layout.Layout({80, 60, 1, context.get()}).overflow_);
  auto result = layout.BuildRenderTree();
  ASSERT_EQ(result->GetNodeCount(), 3u);
  const auto* block = static_cast<const RenderBlock*>(result->GetNode(1));
  ASSERT_NE(block->marker_, nullptr);
  EXPECT_EQ(block->background_color_, 0xff123456u);
  ASSERT_EQ(block->GetChildCount(), 1);
  ASSERT_EQ(block->GetFirstChild()->GetType(), RenderNodeType::kParagraph);
  const auto* text =
      static_cast<const RenderParagraph*>(block->GetFirstChild());
  const auto& task = block->marker_->rect_;
  EXPECT_EQ(task.GetLeft(), 68);
  EXPECT_EQ(task.GetWidth(), 12);
  EXPECT_EQ(text->GetRect(), RectF(0, 0, 10, 22));
  EXPECT_EQ(text->GetRegion()->GetLineCount(), 1u);
  EXPECT_FLOAT_EQ(task.GetTop() + 9.4f,
                  text->GetRegion()->GetLine(0)->GetLineBaseLine());

  EXPECT_TRUE(layout.Layout({16, 60, 1, context.get()}).overflow_);
  EXPECT_TRUE(body->IsDirty());
  EXPECT_TRUE(item->marker_->rect_.IsEmpty());
  EXPECT_EQ(layout.BuildRenderTree()->GetNodeCount(), 1u);
  body->box_style_.margin_.top_ = 20;
  EXPECT_TRUE(layout.Layout({80, 20, 1, context.get()}).overflow_);
  EXPECT_EQ(layout.BuildRenderTree()->GetNodeCount(), 1u);

  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  block->Draw(&canvas, context.get());
  canvas.EndPaint();
  EXPECT_NE(canvas.GetResult().find("round rect"), std::string::npos);
  EXPECT_NE(canvas.GetResult().find("line"), std::string::npos);
}

TEST(MarkdownRenderTreeTest, EmptyListItemReservesOneLineForItsMarker) {
  MarkdownLayoutTree layout;
  auto* item = layout.AppendChild<LayoutListItem>(layout.GetRoot());
  item->write_direction_ = tttext::WriteDirection::kRTL;
  MarkdownUnorderedListMarkerStyle bullet{};
  bullet.size_.width_ = 6;
  item->marker_.emplace(bullet);
  EXPECT_EQ(item->GetChildCount(), 0);
  auto* next = layout.AppendChild<LayoutSplit>(layout.GetRoot());
  next->line_style_.width_ = 2;

  const auto& box = layout.Layout({80, 30, 1});
  EXPECT_EQ(box.line_count_, 1);
  EXPECT_EQ(box.border_rect_.GetHeight(), 6);
  EXPECT_TRUE(next->IsDirty());
  auto result = layout.BuildRenderTree();
  ASSERT_EQ(result->GetNodeCount(), 2u);
  const auto* block = static_cast<const RenderBlock*>(result->GetNode(1));
  ASSERT_NE(block->marker_, nullptr);
  EXPECT_EQ(block->GetChildCount(), 0);
  EXPECT_EQ(block->GetRect(), RectF(0, 0, 80, 6));
  EXPECT_EQ(block->marker_->rect_, RectF(74, 0, 6, 6));
  EXPECT_TRUE(layout.Layout({5, 30, 1}).overflow_);
  EXPECT_EQ(layout.BuildRenderTree()->GetNodeCount(), 1u);
  layout.Layout({6, 6, 1});
  EXPECT_FALSE(item->GetLayoutBox().overflow_);
  auto exact = layout.BuildRenderTree();
  ASSERT_EQ(exact->GetNodeCount(), 2u);
  const auto* fitted = static_cast<const RenderBlock*>(exact->GetNode(1));
  ASSERT_NE(fitted->marker_, nullptr);
  EXPECT_EQ(fitted->marker_->rect_, RectF(0, 0, 6, 6));
  item->box_style_.padding_.left_ = 6;
  EXPECT_TRUE(layout.Layout({6, 6, 1}).overflow_);
  EXPECT_TRUE(item->GetLayoutBox().overflow_);
  EXPECT_EQ(layout.BuildRenderTree()->GetNodeCount(), 1u);
}

TEST(MarkdownRenderTreeTest, RemovingMarkerRestoresBodyWidthAndOrder) {
  MarkdownLayoutTree layout;
  auto* item = layout.AppendChild<LayoutListItem>(layout.GetRoot());
  auto* first = layout.AppendChild<LayoutSplit>(item);
  first->line_style_.width_ = 3;
  auto* second = layout.AppendChild<LayoutSplit>(item);
  second->line_style_.width_ = 4;
  MarkdownUnorderedListMarkerStyle bullet{};
  bullet.size_.width_ = 6;
  bullet.block_.margin_right_ = 2;
  item->marker_.emplace(bullet);
  layout.Layout({80, 30});
  auto marked = layout.BuildRenderTree();
  ASSERT_EQ(marked->GetNodeCount(), 4u);
  ASSERT_EQ(marked->GetRoot()->GetChildCount(), 1);
  const auto* block = static_cast<const RenderBlock*>(marked->GetNode(1));
  ASSERT_NE(block->marker_, nullptr);
  ASSERT_EQ(block->GetChildCount(), 2);
  EXPECT_EQ(block->GetFirstChild()->GetRect(), RectF(8, 0, 72, 3));
  EXPECT_EQ(block->GetLastChild()->GetRect(), RectF(8, 3, 72, 4));

  item->marker_.reset();
  layout.Layout({80, 30});
  auto plain = layout.BuildRenderTree();
  ASSERT_EQ(plain->GetNodeCount(), 3u);
  EXPECT_EQ(plain->GetRoot()->GetChildCount(), 2);
  EXPECT_EQ(plain->GetNode(1)->GetRect(), RectF(0, 0, 80, 3));
  EXPECT_EQ(plain->GetNode(2)->GetRect(), RectF(0, 3, 80, 4));
  EXPECT_EQ(item->GetFirstChild(), first);
  EXPECT_EQ(first->GetNext(), second);
  EXPECT_EQ(block->marker_->rect_, RectF(0, 0, 6, 6));
}

TEST(MarkdownRenderTreeTest, DrawsListMarkerReferenceAndFallbackText) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree tree;
  auto* item = tree.AppendChild<LayoutListItem>(tree.GetRoot());
  tttext::Style number;
  number.SetTextSize(10);
  item->marker_.emplace(LayoutListMarker::Ordered{"III)", number});
  auto* node = tree.AppendChild<LayoutParagraph>(item);
  MarkdownLayoutTreeBuilder::AppendText(tree, node, "A");
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, node, LayoutPlaceholder::DoubleBracketRef{"ref"});
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, node, LayoutPlaceholder::Image{"invalid"}, "alt");
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, node, LayoutPlaceholder::Formula{"x"}, "$x$");
  EXPECT_FALSE(tree.Layout({320, 100, -1, context.get()}).overflow_);
  auto result = tree.BuildRenderTree();
  ASSERT_EQ(result->GetNodeCount(), 3u);
  ASSERT_EQ(result->GetNode(1)->GetType(), RenderNodeType::kBlock);
  const auto* block = static_cast<const RenderBlock*>(result->GetNode(1));
  ASSERT_NE(block->marker_, nullptr);
  ASSERT_EQ(block->GetChildCount(), 1);
  const auto* text =
      static_cast<const RenderParagraph*>(block->GetFirstChild());
  EXPECT_EQ(block->marker_->rect_.GetWidth(), 40);
  EXPECT_EQ(text->GetRect().GetLeft(), 40);
  EXPECT_EQ(block->GetCharRange().end_, 3);
  EXPECT_EQ(text->GetCharRange().start_, 0);
  EXPECT_EQ(text->GetCharRange().end_, 3);
  EXPECT_EQ(text->GetParagraph()->GetCharCount(), 3u);
  EXPECT_EQ(text->GetParagraph()->GetContentString(0, 1), "A");
  EXPECT_EQ(text->GetText({0, 3}), "Aalt$x$");
  EXPECT_EQ(result->GetText({0, 3}), "III) Aalt$x$\n");
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  result->GetRoot()->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto output = canvas.GetResult();
  EXPECT_NE(output.find("III)"), std::string::npos);
  EXPECT_LT(output.find("III)"), output.find("ref"));
  EXPECT_NE(output.find("ref"), std::string::npos);
  EXPECT_NE(output.find("alt"), std::string::npos);
  EXPECT_NE(output.find("$x$"), std::string::npos);
}

TEST(MarkdownRenderTreeTest, RebuildsUnpublishedRunsAfterInlineChanges) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree tree;
  auto* node = tree.AppendChild<LayoutParagraph>(tree.GetRoot());
  auto* lead = MarkdownLayoutTreeBuilder::AppendText(tree, node, "A");
  auto* space = MarkdownLayoutTreeBuilder::AppendPlaceholder(
      tree, node, LayoutPlaceholder::InlineSpace{3});
  MarkdownLayoutTreeBuilder::AppendText(tree, node, "B");
  tree.Layout({120, 100, -1, context.get()});
  lead->text_ = "CD";
  lead->style_.SetTextSize(12);
  space->payload_ = LayoutPlaceholder::InlineSpace{8};
  tree.Layout({120, 100, -1, context.get()});
  auto result = tree.BuildRenderTree();
  ASSERT_EQ(result->GetNodeCount(), 2u);
  const auto* text = static_cast<const RenderParagraph*>(result->GetNode(1));
  EXPECT_EQ(text->GetParagraph()->GetContentString(0, 3), "CDB");
  ASSERT_EQ(text->GetRegion()->GetLineCount(), 1u);
  EXPECT_EQ(
      text->GetRegion()->GetLine(0)->GetLineWidth(),
      2 * 12 + 8 + node->paragraph_style_.GetDefaultStyle().GetTextSize());
}

TEST(MarkdownRenderTreeTest, DrawsOriginalParagraphAfterRelayout) {
  std::unique_ptr<MarkdownRenderTree> tree;
  {
    auto context = CreateTestMarkdownSharedContext();
    MarkdownLayoutTree layout;
    auto* source = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
    source->box_style_.margin_ = {5, 0, 0, 10};
    source->box_style_.padding_ = {8, 14, 12, 6};
    source->background_color_ = 0xffabcdef;
    source->paragraph_style_.SetLineHeightInPxExact(40);
    auto* run = MarkdownLayoutTreeBuilder::AppendText(layout, source, "hello");
    run->style_.SetTextSize(16);
    layout.Layout({190, 100, -1, context.get()});
    tree = layout.BuildRenderTree();
    ASSERT_EQ(tree->GetNodeCount(), 3u);
    const auto* block = tree->GetRoot()->GetFirstChild();
    ASSERT_EQ(block->GetType(), RenderNodeType::kBlock);
    EXPECT_EQ(block->GetRect(), RectF(10, 5, 180, 60));
    ASSERT_EQ(block->GetChildCount(), 1);
    ASSERT_EQ(block->GetFirstChild()->GetType(), RenderNodeType::kParagraph);
    const auto* text =
        static_cast<const RenderParagraph*>(block->GetFirstChild());
    ASSERT_EQ(text->GetRegion()->GetLineCount(), 1u);
    EXPECT_EQ(text->GetRect(), RectF(6, 8, 80, 40));

    auto same_layout = layout.BuildRenderTree();
    const auto* same_text = static_cast<const RenderParagraph*>(
        same_layout->GetRoot()->GetFirstChild()->GetFirstChild());
    EXPECT_EQ(same_text->GetParagraph(), text->GetParagraph());
    EXPECT_EQ(same_text->GetRegion(), text->GetRegion());

    // A plain paragraph can paint directly in its parent's coordinates.
    source->background_color_ = 0;
    source->paragraph_style_.SetLineHeightInPxExact(30);
    run->text_ = "world";
    layout.Layout({150, 100, -1, context.get()});
    auto replacement = layout.BuildRenderTree();
    ASSERT_EQ(replacement->GetNodeCount(), 2u);
    ASSERT_EQ(replacement->GetRoot()->GetFirstChild()->GetType(),
              RenderNodeType::kParagraph);
    const auto* plain = static_cast<const RenderParagraph*>(
        replacement->GetRoot()->GetFirstChild());
    EXPECT_EQ(plain->GetRect(), RectF(16, 13, 80, 30));
    EXPECT_EQ(plain->GetRegion()->GetPageWidth(), 120);
    EXPECT_EQ(text->GetRegion()->GetPageWidth(), 160);
    EXPECT_EQ(plain->GetParagraph()->GetContentString(0, 5), "world");
  }
  const auto* block = tree->GetRoot()->GetFirstChild();
  const auto* child = block->GetFirstChild();
  ASSERT_EQ(child->GetType(), RenderNodeType::kParagraph);
  EXPECT_EQ(child->GetChildCount(), 0);
  EXPECT_TRUE(child->GetChildren().empty());
  EXPECT_EQ(child->GetFirstChild(), nullptr);
  EXPECT_EQ(child->GetLastChild(), nullptr);
  EXPECT_EQ(child->GetPageOrigin(), (PointF{16, 13}));
  const auto* node = static_cast<const RenderParagraph*>(child);
  EXPECT_EQ(node->GetRegion()->GetLine(0)->GetParagraph(),
            node->GetParagraph());
  EXPECT_EQ(node->GetParagraph()->GetContentString(0, 5), "hello");

  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  auto context = CreateTestMarkdownSharedContext();
  canvas.StartPaint();
  tree->GetRoot()->Draw(&canvas, context.get());
  canvas.EndPaint();
  EXPECT_NE(canvas.GetResult().find("hello"), std::string::npos);
}

TEST(MarkdownRenderTreeTest, ReleasesRegionBeforeParagraphRuns) {
  class TrackingRegion final : public tttext::LayoutRegion {
   public:
    explicit TrackingRegion(std::weak_ptr<MockImage> image)
        : LayoutRegion(100, 60), image_(std::move(image)) {}
    ~TrackingRegion() override { EXPECT_FALSE(image_.expired()); }

   private:
    std::weak_ptr<MockImage> image_;
  };

  std::weak_ptr<MockImage> image;
  {
    MarkdownRenderTree tree;
    auto paragraph = tttext::Paragraph::Create();
    auto run = std::make_shared<MockImage>("icon", 12, 12, 100, 60, 0);
    image = run;
    paragraph->AddShapeRun(nullptr, std::move(run), false);
    tree.AppendChild<RenderParagraph>(tree.GetRoot(), {0, 0, 100, 60},
                                      std::move(paragraph),
                                      std::make_unique<TrackingRegion>(image));
  }
  EXPECT_TRUE(image.expired());
}

TEST(MarkdownRenderTreeTest, UpdatesGlobalLayersWithoutChangingInlineStyles) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* paragraph = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  paragraph->background_color_ = 0xff123456;
  MarkdownLayoutTreeBuilder::AppendText(layout, paragraph, "甲乙")
      ->style_.SetTextSize(10);
  auto local = std::make_shared<MarkdownTextAttachment>();
  local->end_index_ = 1;
  local->rect_.color_ = 0xff112233;
  auto local_front = std::make_shared<MarkdownTextAttachment>();
  local_front->end_index_ = 2;
  local_front->attachment_layer_ = AttachmentLayer::kForeGround;
  local_front->rect_.color_ = 0xffabcdef;
  paragraph->inline_attachments_ = {local, local_front};
  layout.Layout({100, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();

  auto array = Value::MakeArray();
  auto foreground = Value::MakeMap();
  auto style = Value::MakeMap();
  style->AsMap()["color"] = Value::MakeString("#445566");
  foreground->AsMap()["style"] = std::move(style);
  foreground->AsMap()["id"] = Value::MakeString("mark");
  foreground->AsMap()["layer"] = Value::MakeString("foreground");
  foreground->AsMap()["endIndex"] = Value::MakeInt(2);
  array->AsArray().push_back(std::move(foreground));
  tree->AddTextAttachments(
      MarkdownStyleReader::ReadTextAttachments(array.get(), context.get()));
  std::vector<std::unique_ptr<MarkdownTextAttachment>> background;
  auto& mark =
      background.emplace_back(std::make_unique<MarkdownTextAttachment>());
  mark->end_index_ = 2;
  mark->rect_.color_ = 0xff778899;
  tree->AddTextAttachments(std::move(background));
  ASSERT_EQ(tree->GetTextAttachments().size(), 2u);
  EXPECT_EQ(tree->GetTextAttachments().front()->id_, "mark");

  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 6u);
  EXPECT_EQ(ops[0]["painter"]["fill_color"].GetUint(),
            paragraph->background_color_);
  EXPECT_EQ(ops[1]["painter"]["fill_color"].GetUint(), 0xff778899u);
  EXPECT_EQ(ops[2]["painter"]["fill_color"].GetUint(), local->rect_.color_);
  EXPECT_STREQ(ops[3]["op"].GetString(), "glyphs");
  EXPECT_EQ(ops[4]["painter"]["fill_color"].GetUint(),
            local_front->rect_.color_);
  EXPECT_EQ(ops[5]["painter"]["fill_color"].GetUint(), 0xff445566u);

  tree->ClearAttachments();
  EXPECT_TRUE(tree->GetTextAttachments().empty());
  canvas.StartPaint();
  tree->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& cleared = canvas.GetJson()[0];
  ASSERT_EQ(cleared.Size(), 4u);
  EXPECT_EQ(cleared[1]["painter"]["fill_color"].GetUint(), local->rect_.color_);
  EXPECT_STREQ(cleared[2]["op"].GetString(), "glyphs");
  EXPECT_EQ(cleared[3]["painter"]["fill_color"].GetUint(),
            local_front->rect_.color_);
}

TEST(MarkdownRenderTreeTest, SharesGlobalAttachmentWidthAcrossParagraphs) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->box_style_.margin_ = {2, 0, 0, 3};
  root->box_style_.padding_ = {1, 0, 0, 5};
  auto* first = layout.AppendChild<LayoutParagraph>(root);
  auto* second = layout.AppendChild<LayoutParagraph>(root);
  second->box_style_.margin_ = {4, 0, 0, 6};
  for (auto* paragraph : {first, second}) {
    paragraph->paragraph_style_.SetLineHeightInPxExact(14);
    MarkdownLayoutTreeBuilder::AppendText(layout, paragraph, "甲乙丙")
        ->style_.SetTextSize(10);
  }
  layout.Layout({100, 100, -1, context.get()});
  layout.Align({100, 50});
  auto tree = layout.BuildRenderTree();
  std::vector<std::unique_ptr<MarkdownTextAttachment>> marks;
  auto& span = marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
  span->start_index_ = 1;
  span->end_index_ = 5;
  span->rect_.color_ = 0xff123456;
  tree->AddTextAttachments(std::move(marks));

  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  // The second paragraph already owns its portion before the first tree draw.
  canvas.StartPaint();
  tree->GetRoot()->GetLastChild()->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& standalone = canvas.GetJson()[0];
  ASSERT_EQ(standalone.Size(), 3u);
  EXPECT_EQ(standalone[1]["rect"]["left"].GetFloat(), -9);
  EXPECT_EQ(standalone[1]["rect"]["right"].GetFloat(), 31);

  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), 4);
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 6u);
  // Each paragraph paints its own portion immediately before its text.
  ASSERT_STREQ(ops[0]["op"].GetString(), "clip");
  EXPECT_EQ(ops[0]["rect"]["right"].GetFloat(), 38);
  EXPECT_EQ(ops[1]["rect"]["left"].GetFloat(), 18);
  EXPECT_EQ(ops[1]["rect"]["right"].GetFloat(), 58);
  EXPECT_EQ(ops[1]["rect"]["top"].GetFloat(), 3);
  ASSERT_STREQ(ops[2]["op"].GetString(), "glyphs");
  EXPECT_STREQ(ops[2]["text"].GetString(), "甲乙丙");
  // The second paragraph reveals only 10 px of its 20 px portion.
  ASSERT_STREQ(ops[3]["op"].GetString(), "clip");
  EXPECT_EQ(ops[3]["rect"]["left"].GetFloat(), 14);
  EXPECT_EQ(ops[3]["rect"]["right"].GetFloat(), 24);
  EXPECT_EQ(ops[4]["rect"]["left"].GetFloat(), -6);
  EXPECT_EQ(ops[4]["rect"]["right"].GetFloat(), 34);
  EXPECT_EQ(ops[4]["rect"]["top"].GetFloat(), 21);
  EXPECT_STREQ(ops[5]["text"].GetString(), "甲");

  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), 2);
  canvas.EndPaint();
  const auto& prefix = canvas.GetJson()[0];
  ASSERT_EQ(prefix.Size(), 3u);
  EXPECT_EQ(prefix[0]["rect"]["right"].GetFloat(), 28);
  EXPECT_EQ(prefix[1]["rect"]["right"].GetFloat(), 58);
}

TEST(MarkdownRenderTreeTest, GlobalAttachmentFollowsVisibleEndAndScroll) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->box_style_.margin_.left_ = 3;
  root->box_style_.min_width_ = 60;
  root->scroll_x_ = true;
  auto* paragraph = layout.AppendChild<LayoutParagraph>(root);
  MarkdownLayoutTreeBuilder::AppendText(layout, paragraph, "甲乙丙丁")
      ->style_.SetTextSize(10);
  layout.Layout({43, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  tree->GetRoot()->viewport_rect_.SetWidth(20);
  std::vector<std::unique_ptr<MarkdownTextAttachment>> marks;
  auto& tail = marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
  tail->start_index_ = -2;
  tail->end_index_ = -1;
  tail->rect_.color_ = 0xffabcdef;
  tree->AddTextAttachments(std::move(marks));

  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), 0);
  canvas.EndPaint();
  EXPECT_TRUE(canvas.GetJson().Empty());
  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), 2);
  canvas.EndPaint();
  const auto& prefix = canvas.GetJson()[0];
  ASSERT_EQ(prefix.Size(), 3u);
  ASSERT_STREQ(prefix[0]["op"].GetString(), "clip");
  EXPECT_EQ(prefix[0]["rect"]["left"].GetFloat(), 3);
  EXPECT_EQ(prefix[0]["rect"]["right"].GetFloat(), 23);
  EXPECT_EQ(prefix[1]["rect"]["left"].GetFloat(), 13);
  EXPECT_EQ(prefix[1]["rect"]["right"].GetFloat(), 23);

  tree->GetRoot()->SetScrollXOffset(-15);
  canvas.StartPaint();
  tree->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& full = canvas.GetJson()[0];
  ASSERT_EQ(full.Size(), 3u);
  EXPECT_EQ(full[0]["rect"]["left"].GetFloat(), 3);
  EXPECT_EQ(full[1]["rect"]["left"].GetFloat(), 18);
  EXPECT_EQ(full[1]["rect"]["right"].GetFloat(), 28);
  EXPECT_EQ(tree->GetTextAttachments()[0]->end_index_, -1);
}

TEST(MarkdownRenderTreeTest, TextBoundsSpanWrappedLinesAndParagraphs) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->box_style_.margin_ = {2, 0, 0, 3};
  root->box_style_.padding_ = {1, 0, 0, 5};
  auto* first = layout.AppendChild<LayoutParagraph>(root);
  auto* second = layout.AppendChild<LayoutParagraph>(root);
  second->box_style_.margin_ = {4, 0, 0, 6};
  first->paragraph_style_.SetLineHeightInPxExact(14);
  second->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(layout, first, "甲乙丙丁戊")
      ->style_.SetTextSize(10);
  MarkdownLayoutTreeBuilder::AppendText(layout, second, "己庚")
      ->style_.SetTextSize(10);
  layout.Layout({38, 100, -1, context.get()});
  layout.Align({100, 50});
  auto tree = layout.BuildRenderTree();

  EXPECT_EQ(
      tree->GetTextLineBoundingRect({1, 6}),
      (std::vector<RectF>{{18, 3, 20, 14}, {8, 17, 20, 14}, {14, 35, 10, 14}}));
  const float inset = first->GetFirstLine()->GetContentTop();
  EXPECT_EQ(tree->GetTextCharBoundingRect({1, 6}),
            (std::vector<RectF>{{18, 3 + inset, 20, 11},
                                {8, 17 + inset, 20, 11},
                                {14, 35 + inset, 10, 11}}));
  EXPECT_TRUE(tree->GetTextCharBoundingRect({5, 5}).empty());
  EXPECT_EQ(tree->GetTextBoundingRect({1, 6}), RectF(8, 3, 30, 46));
  EXPECT_EQ(tree->GetTextBoundingRect({3, 5}), RectF(8, 17, 20, 14));
  EXPECT_EQ(tree->GetTextBoundingRect({5, 7}), RectF(14, 35, 20, 14));
  EXPECT_TRUE(tree->GetTextLineBoundingRect({5, 5}).empty());
  EXPECT_EQ(tree->GetTextBoundingRect({5, 5}), RectF::MakeEmpty());

  layout.Layout({38, 100, 1, context.get()});
  auto truncated = layout.BuildRenderTree();
  EXPECT_EQ(truncated->GetTextBoundingRect({1, 6}), RectF(18, 3, 20, 14));
  EXPECT_TRUE(truncated->GetTextLineBoundingRect({3, 6}).empty());
  EXPECT_TRUE(truncated->GetTextCharBoundingRect({3, 6}).empty());
}

TEST(MarkdownRenderTreeTest, CharBoundsUseOnlySelectedTextAndPlaceholders) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree layout;
  auto* paragraph = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  paragraph->paragraph_style_.SetLineHeightInPxExact(36);
  MarkdownLayoutTreeBuilder::AppendText(layout, paragraph, "字")
      ->style_.SetTextSize(10);
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, paragraph, LayoutPlaceholder::Image{"pic", 24, 20}, "图片");
  layout.Layout({100, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();

  const auto* line = paragraph->GetFirstLine();
  const RectF text{0, line->GetLineBaseLine() - 10, 10, 11};
  float bounds[4];
  line->GetCharBoundingRect(bounds, 1);
  const RectF image{10, bounds[1], 24, 20};
  EXPECT_EQ(tree->GetTextCharBoundingRect({0, 1}), std::vector<RectF>{text});
  EXPECT_EQ(tree->GetTextCharBoundingRect({1, 2}), std::vector<RectF>{image});
  auto both = text;
  both.Union(image);
  EXPECT_EQ(tree->GetTextCharBoundingRect({0, 2}), std::vector<RectF>{both});
  EXPECT_EQ(tree->GetTextBoundingRect({0, 2}), RectF(0, 0, 34, 36));
}

TEST(MarkdownRenderTreeTest, TextBoundsRespectTableCellOffsets) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* table = layout.AppendChild<LayoutTable>(layout.GetRoot());
  table->box_style_.margin_ = {3, 0, 0, 4};
  auto* row = layout.AppendChild<LayoutTableRow>(table);
  auto* left = layout.AppendChild<LayoutTableCell>(row);
  auto* right = layout.AppendChild<LayoutTableCell>(row);
  left->box_style_.padding_.left_ = 2;
  right->box_style_.padding_.left_ = 3;
  right->vertical_align_ = MarkdownVerticalAlign::kBottom;
  auto* first = layout.AppendChild<LayoutParagraph>(left);
  auto* second = layout.AppendChild<LayoutParagraph>(right);
  first->paragraph_style_.SetLineHeightInPxExact(18);
  second->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(layout, first, "甲乙丙")
      ->style_.SetTextSize(10);
  MarkdownLayoutTreeBuilder::AppendText(layout, second, "丁戊")
      ->style_.SetTextSize(10);
  layout.Layout({100, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  EXPECT_EQ(tree->GetTextLineBoundingRect({2, 4}),
            (std::vector<RectF>{{26, 3, 10, 18}, {39, 7, 10, 14}}));
  EXPECT_EQ(tree->GetTextCharBoundingRect({2, 4}),
            (std::vector<RectF>{
                {26, 3 + first->GetFirstLine()->GetContentTop(), 10, 11},
                {39, 7 + second->GetFirstLine()->GetContentTop(), 10, 11}}));
  EXPECT_EQ(tree->GetTextBoundingRect({2, 4}), RectF(26, 3, 23, 18));
}

TEST(MarkdownRenderTreeTest, TextBoundsFollowNestedViewports) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->box_style_.margin_.left_ = 3;
  root->box_style_.min_width_ = 80;
  root->scroll_x_ = true;
  auto* paragraph = layout.AppendChild<LayoutParagraph>(root);
  paragraph->box_style_.margin_.left_ = 4;
  paragraph->scroll_x_ = true;
  paragraph->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(layout, paragraph,
                                        "甲乙丙丁戊\n甲乙丙丁戊\n甲乙丙丁戊")
      ->style_.SetTextSize(10);
  layout.Layout({37, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  EXPECT_EQ(tree->GetTextBoundingRect({0, 5}), RectF(7, 0, 30, 14));

  tree->GetRoot()->viewport_rect_ = RectF::MakeWH(24, 11);
  tree->GetRoot()->SetScrollXOffset(-12);
  EXPECT_EQ(tree->GetTextBoundingRect({0, 1}), RectF(3, 0, 2, 11));
  EXPECT_EQ(tree->GetTextBoundingRect({0, 5}), RectF(3, 0, 22, 11));
  EXPECT_EQ(tree->GetTextLineBoundingRect({3, 5}),
            (std::vector<RectF>{{25, 0, 0, 11}}));

  // The outer scroll moves the inner viewport with the paragraph. The
  // first and last lines are also clipped vertically by the outer viewport.
  tree->GetRoot()->viewport_rect_ = {0, 5, 24, 27};
  EXPECT_EQ(
      tree->GetTextLineBoundingRect({1, 16}),
      (std::vector<RectF>{{5, 5, 20, 9}, {3, 14, 22, 14}, {3, 28, 22, 4}}));
  tree->GetRoot()->SetScrollXOffset(-2);
  EXPECT_EQ(
      tree->GetTextLineBoundingRect({1, 16}),
      (std::vector<RectF>{{15, 5, 12, 9}, {5, 14, 22, 14}, {5, 28, 22, 4}}));
  tree->GetRoot()->SetScrollXOffset(-40);
  // The inner viewport has moved entirely to the left of the outer one.
  EXPECT_EQ(tree->GetTextLineBoundingRect({1, 16}),
            (std::vector<RectF>{{3, 5, 0, 9}, {3, 14, 0, 14}, {3, 28, 0, 4}}));
  EXPECT_EQ(tree->GetTextBoundingRect({1, 16}), RectF::MakeEmpty());
  // Character bounds retain the whole run even outside both viewports.
  EXPECT_EQ(tree->GetTextCharBoundingRect({1, 5}),
            (std::vector<RectF>{
                {-23, paragraph->GetFirstLine()->GetContentTop(), 40, 11}}));
}

TEST(MarkdownRenderTreeTest, RedistributesNegativeRangesAcrossParagraphs) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  for (int i = 0; i < 2; ++i) {
    auto* paragraph = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
    paragraph->paragraph_style_.SetLineHeightInPxExact(14);
    MarkdownLayoutTreeBuilder::AppendText(layout, paragraph, "甲乙丙")
        ->style_.SetTextSize(10);
  }
  layout.Layout({100, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  std::vector<std::unique_ptr<MarkdownTextAttachment>> marks;
  auto& tail = marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
  tail->start_index_ = -3;
  tail->end_index_ = -1;
  tail->rect_.color_ = 0xff123456;
  tree->AddTextAttachments(std::move(marks));

  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  auto draw = [&](int32_t end) {
    canvas.StartPaint();
    tree->Draw(&canvas, context.get(), end);
    canvas.EndPaint();
  };
  draw(4);
  const auto& across = canvas.GetJson()[0];
  ASSERT_EQ(across.Size(), 6u);
  EXPECT_EQ(across[1]["rect"]["left"].GetFloat(), 20);
  EXPECT_EQ(across[1]["rect"]["right"].GetFloat(), 40);
  EXPECT_EQ(across[4]["rect"]["left"].GetFloat(), -10);
  EXPECT_EQ(across[4]["rect"]["right"].GetFloat(), 10);
  EXPECT_EQ(across[4]["rect"]["top"].GetFloat(), 14);

  draw(6);
  const auto& second = canvas.GetJson()[0];
  ASSERT_EQ(second.Size(), 3u);
  EXPECT_STREQ(second[0]["op"].GetString(), "glyphs");
  EXPECT_EQ(second[1]["rect"]["left"].GetFloat(), 10);
  EXPECT_EQ(second[1]["rect"]["top"].GetFloat(), 14);

  draw(1);
  const auto& first = canvas.GetJson()[0];
  ASSERT_EQ(first.Size(), 2u);
  EXPECT_EQ(first[0]["rect"]["left"].GetFloat(), 0);
  EXPECT_EQ(first[0]["rect"]["right"].GetFloat(), 10);
  EXPECT_EQ(first[0]["rect"]["top"].GetFloat(), 0);
  tree->ClearAttachments();
  draw(6);
  EXPECT_EQ(canvas.GetJson()[0].Size(), 2u);
}

TEST(MarkdownRenderTreeTest, DrawsFixedAttachmentsBeforeRelativeAttachments) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* paragraph = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  MarkdownLayoutTreeBuilder::AppendText(layout, paragraph, "甲乙丙丁")
      ->style_.SetTextSize(10);
  layout.Layout({100, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  auto add = [&](Range range, uint32_t color) {
    std::vector<std::unique_ptr<MarkdownTextAttachment>> marks;
    auto& mark = marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
    mark->start_index_ = range.start_;
    mark->end_index_ = range.end_;
    mark->attachment_layer_ = AttachmentLayer::kForeGround;
    mark->rect_.color_ = color;
    tree->AddTextAttachments(std::move(marks));
  };
  add({0, 4}, 0xff111111);
  add({1, -1}, 0xff222222);
  add({0, 2}, 0xff333333);
  add({-2, 4}, 0xff444444);
  add({1, 3}, 0xff555555);

  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), 2);
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 9u);
  EXPECT_STREQ(ops[0]["op"].GetString(), "glyphs");
  std::vector<uint32_t> colors;
  for (const auto& op : ops.GetArray()) {
    if (std::string(op["op"].GetString()) == "rect") {
      colors.push_back(op["painter"]["fill_color"].GetUint());
    }
  }
  EXPECT_EQ(colors, (std::vector<uint32_t>{0xff111111, 0xff333333, 0xff555555,
                                           0xff222222, 0xff444444}));
  // [1, -1) ends at the prefix. [-2, 4) keeps its full 30 px width.
  EXPECT_EQ(ops[6]["rect"]["left"].GetFloat(), 10);
  EXPECT_EQ(ops[6]["rect"]["right"].GetFloat(), 20);
  EXPECT_EQ(ops[7]["rect"]["right"].GetFloat(), 20);
  EXPECT_EQ(ops[8]["rect"]["left"].GetFloat(), 10);
  EXPECT_EQ(ops[8]["rect"]["right"].GetFloat(), 40);
}

TEST(MarkdownRenderTreeTest, ClearsRelativeFragmentsEvenInSkippedParagraphs) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  for (int i = 0; i < 2; ++i) {
    auto* paragraph = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
    MarkdownLayoutTreeBuilder::AppendText(layout, paragraph, "甲乙丙")
        ->style_.SetTextSize(10);
  }
  layout.Layout({100, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  std::vector<std::unique_ptr<MarkdownTextAttachment>> marks;
  auto& relative =
      marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
  relative->start_index_ = -2;
  relative->end_index_ = 5;
  relative->rect_.color_ = 0xff112233;
  auto& fixed = marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
  fixed->start_index_ = 3;
  fixed->end_index_ = 4;
  fixed->rect_.color_ = 0xff445566;
  tree->AddTextAttachments(std::move(marks));

  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  // The resolved range [1, 5) spans both paragraphs. Only the first paints.
  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), 2);
  canvas.EndPaint();
  const auto& prefix = canvas.GetJson()[0];
  ASSERT_EQ(prefix.Size(), 3u);
  EXPECT_EQ(prefix[1]["painter"]["fill_color"].GetUint(), 0xff112233u);
  EXPECT_EQ(prefix[1]["rect"]["right"].GetFloat(), 50);

  // An independent draw should see only the fixed highlight in paragraph two.
  canvas.StartPaint();
  tree->GetRoot()->Draw(&canvas, context.get());
  canvas.EndPaint();
  const auto& standalone = canvas.GetJson()[0];
  ASSERT_EQ(standalone.Size(), 3u);
  EXPECT_STREQ(standalone[0]["op"].GetString(), "glyphs");
  EXPECT_EQ(standalone[1]["painter"]["fill_color"].GetUint(), 0xff445566u);
  EXPECT_STREQ(standalone[2]["op"].GetString(), "glyphs");
}

namespace {

std::unique_ptr<MarkdownRenderTree> RenderSource(
    std::string_view source, MarkdownContext* context,
    SourceType type = SourceType::kMarkdown) {
  MarkdownParserDiscount parser(type);
  auto style =
      MarkdownStyleReader::ReadStyle({}, context->GetResourceLoader(), context);
  auto layout =
      MarkdownLayoutTreeBuilder::Build(parser.Parse(source), style, context);
  layout->Layout({500, 1000, -1, context});
  return layout->BuildRenderTree(source);
}

TEST(MarkdownRenderTreeTest, MapsSourceAttachmentsAcrossParagraphs) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto tree = RenderSource("甲**乙**\n\n[丙](url)丁", context.get());
  // Character 2 starts at 丙, but the preceding selection ends just after 乙.
  EXPECT_EQ(tree->CharOffsetToSourceOffset(2), 9);
  EXPECT_EQ(tree->CharRangeToSourceRange({1, 2}).end_, 4);
  EXPECT_EQ(tree->CharRangeToSourceRange({2, 2}).end_, 9);
  auto gap = tree->SourceRangeToCharRange({4, 9});
  EXPECT_EQ(gap.start_, 2);
  EXPECT_EQ(gap.end_, 2);

  auto array = Value::MakeArray();
  auto source = Value::MakeMap();
  source->AsMap()["indexType"] = Value::MakeString("source");
  source->AsMap()["startIndex"] = Value::MakeInt(2);
  source->AsMap()["endIndex"] = Value::MakeInt(14);
  auto style = Value::MakeMap();
  style->AsMap()["color"] = Value::MakeString("#123456");
  source->AsMap()["style"] = std::move(style);
  array->AsArray().push_back(std::move(source));
  auto marks =
      MarkdownStyleReader::ReadTextAttachments(array.get(), context.get());
  ASSERT_EQ(marks.size(), 1u);
  EXPECT_EQ(marks.front()->index_type_, CharIndexType::kSource);
  tree->AddTextAttachments(std::move(marks));
  const auto& mark = *tree->GetTextAttachments().front();
  EXPECT_EQ(mark.index_type_, CharIndexType::kParsedContent);
  EXPECT_EQ(mark.start_index_, 1);
  EXPECT_EQ(mark.end_index_, 3);

  auto draw = [&](int32_t count = RenderNode::kAllChars) {
    MockMarkdownCanvas canvas(&loader);
    canvas.StartPaint();
    tree->Draw(&canvas, context.get(), count);
    canvas.EndPaint();
    return canvas.GetResult();
  };
  const auto highlighted = draw();
  const auto prefix = draw(3);
  tree->ClearAttachments();
  EXPECT_NE(draw(), highlighted);
  EXPECT_EQ(tree->SourceOffsetToCharOffset(9), 2);
  auto& data = array->AsArray().front()->AsMap();
  data["endIndex"] = Value::MakeInt(-1);
  tree->AddTextAttachments(
      MarkdownStyleReader::ReadTextAttachments(array.get(), context.get()));
  EXPECT_EQ(draw(3), prefix);
  EXPECT_NE(draw(), highlighted);

  tree->ClearAttachments();
  data["indexType"] = Value::MakeString("char");
  data["startIndex"] = Value::MakeInt(1);
  data["endIndex"] = Value::MakeInt(3);
  tree->AddTextAttachments(
      MarkdownStyleReader::ReadTextAttachments(array.get(), context.get()));
  EXPECT_EQ(draw(), highlighted);
}

TEST(MarkdownRenderTreeTest, PreservesSourceBoundariesInMergedText) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource("中😀&amp;文<br>字\\*", context.get());
  ASSERT_EQ(tree->GetRoot()->GetCharRange().end_, 7);
  EXPECT_EQ(tree->SourceOffsetToCharOffset(2), 2);
  EXPECT_EQ(tree->SourceOffsetToCharOffset(5), 3);
  EXPECT_EQ(tree->CharOffsetToSourceOffset(3), 7);
  const auto br = tree->CharRangeToSourceRange({4, 5});
  EXPECT_EQ(br.start_, 8);
  EXPECT_EQ(br.end_, 12);
  EXPECT_EQ(tree->CharOffsetToSourceOffset(6), 14);
  EXPECT_EQ(tree->CharOffsetToSourceOffset(100), 15);

  tree = RenderSource("> `甲\n> 乙`", context.get());
  EXPECT_EQ(tree->CharOffsetToSourceOffset(2), 7);
  EXPECT_EQ(tree->SourceOffsetToCharOffset(7), 2);

  tree = RenderSource("中😀\n**文**", context.get(), SourceType::kPlainText);
  EXPECT_EQ(tree->SourceOffsetToCharOffset(6), 6);
  EXPECT_EQ(tree->CharOffsetToSourceOffset(8), 8);
  tree = RenderSource("", context.get());
  EXPECT_EQ(tree->SourceOffsetToCharOffset(1), 0);
  EXPECT_EQ(tree->CharOffsetToSourceOffset(1), 0);
}

TEST(MarkdownRenderTreeTest, MapsShapesAndSkipsGhostRuns) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource("中😀![img](url)b", context.get());
  EXPECT_EQ(tree->SourceOffsetToCharOffset(2), 2);
  EXPECT_EQ(tree->SourceOffsetToCharOffset(7), 3);
  EXPECT_EQ(tree->CharOffsetToSourceOffset(3), 13);

  tree = RenderSource("A[[ref]]B![v](inlineview://id)C", context.get());
  EXPECT_EQ(tree->SourceOffsetToCharOffset(5), 1);
  EXPECT_EQ(tree->CharOffsetToSourceOffset(1), 8);
  const auto view = tree->CharRangeToSourceRange({2, 3});
  EXPECT_EQ(view.start_, 9);
  EXPECT_EQ(view.end_, 30);

  tree = RenderSource("> $$\n> x_1\n> $$Z", context.get());
  EXPECT_EQ(tree->CharOffsetToSourceOffset(0), 2);
  EXPECT_EQ(tree->SourceOffsetToCharOffset(8), 1);
  EXPECT_EQ(tree->CharOffsetToSourceOffset(1), 15);
}

TEST(MarkdownRenderTreeTest, MapsTableCellsInDocumentOrder) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree =
      RenderSource("甲\n\n|a|b|\n|-|-|\n|**文**|x|\n\n乙", context.get());
  ASSERT_EQ(tree->GetRoot()->GetCharRange().end_, 6);
  EXPECT_EQ(tree->CharOffsetToSourceOffset(3), 18);
  EXPECT_EQ(tree->SourceOffsetToCharOffset(22), 4);
  EXPECT_EQ(tree->CharOffsetToSourceOffset(5), 26);
}

TEST(MarkdownRenderTreeTest, KeepsOnlyLaidOutSourceRangesAcrossRelayout) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownParserDiscount parser;
  auto style = MarkdownStyleReader::ReadStyle({}, nullptr, context.get());
  const std::string source = "**甲乙丙丁戊己庚辛**\n\n尾";
  auto layout = MarkdownLayoutTreeBuilder::Build(parser.Parse(source), style,
                                                 context.get());
  layout->Layout({70, 200, 1, context.get()});
  std::string id = "original";
  auto limited = layout->BuildRenderTree(source, id);
  const auto end = limited->GetRoot()->GetCharRange().end_;
  ASSERT_GT(end, 0);
  ASSERT_LT(end, 8);
  layout->Layout({300, 200, -1, context.get()});
  id = "updated";
  auto full = layout->BuildRenderTree(source, id);
  EXPECT_EQ(full->GetSourceContent(), source);
  EXPECT_EQ(full->GetSourceContentID(), "updated");
  EXPECT_EQ(limited->GetSourceContent(), source);
  EXPECT_EQ(limited->GetSourceContentID(), "original");
  EXPECT_EQ(full->CharOffsetToSourceOffset(8), 14);
  EXPECT_EQ(full->SourceOffsetToCharOffset(15), 9);
  EXPECT_EQ(limited->CharOffsetToSourceOffset(end), 2 + end);
  EXPECT_EQ(limited->SourceOffsetToCharOffset(14), end);
}

TEST(MarkdownRenderTreeTest, OwnsSourceContentAfterParserAndLayoutDestruction) {
  auto context = CreateTestMarkdownSharedContext();
  std::string source = "  **甲** &amp; 😀  \n\n[乙](url)\n";
  auto markdown = RenderSource(source, context.get());
  source = "**literal**\n";
  auto plain = RenderSource(source, context.get(), SourceType::kPlainText);
  source.clear();
  EXPECT_EQ(markdown->GetSourceContent(), "  **甲** &amp; 😀  \n\n[乙](url)\n");
  EXPECT_TRUE(markdown->GetSourceContentID().empty());
  EXPECT_EQ(plain->GetSourceContent(), "**literal**\n");

  MarkdownLayoutTree empty;
  auto render = empty.BuildRenderTree("", "empty-id");
  EXPECT_TRUE(render->GetSourceContent().empty());
  EXPECT_EQ(render->GetSourceContentID(), "empty-id");
}

TEST(MarkdownRenderTreeTest, ExpandsPlaceholdersInParagraphLocalRanges) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto tree = RenderSource(
      "首段\n\n中😀![图示](pic)![](empty)[[ref]]![按钮](inlineview://id)**尾**",
      context.get());
  const auto* node = tree->GetRoot()->GetLastChild();
  ASSERT_EQ(node->GetType(), RenderNodeType::kParagraph);
  const auto* p = static_cast<const RenderParagraph*>(node);
  EXPECT_EQ(p->GetCharRange().start_, 2);
  EXPECT_EQ(p->GetCharRange().end_, 8);
  EXPECT_EQ(p->GetText({0, 6}), "中😀图示按钮尾");
  EXPECT_EQ(p->GetText({1, 3}), "😀图示");
  EXPECT_EQ(p->GetText({2, 2}), "");
  EXPECT_EQ(p->GetText({3, 4}), "");
  EXPECT_EQ(p->GetText({4, 5}), "按钮");
  EXPECT_EQ(p->GetText({5, 6}), "尾");
}

TEST(MarkdownRenderTreeTest, KeepsFormulaDelimitersInParagraphText) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource("a $x$ \\(y\\)\n\n$$z$$", context.get());
  const auto* first = tree->GetRoot()->GetFirstChild();
  const auto* last = tree->GetRoot()->GetLastChild();
  ASSERT_EQ(first->GetType(), RenderNodeType::kParagraph);
  ASSERT_EQ(last->GetType(), RenderNodeType::kParagraph);
  EXPECT_EQ(static_cast<const RenderParagraph*>(first)->GetText({0, 5}),
            "a $x$ \\(y\\)");
  EXPECT_EQ(static_cast<const RenderParagraph*>(last)->GetText({0, 1}),
            "$$z$$");
}

TEST(MarkdownRenderTreeTest, ReadsOnlyLaidOutTextAcrossRelayout) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* node = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  MarkdownLayoutTreeBuilder::AppendText(layout, node, "AB\n");
  auto* image = MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, node, LayoutPlaceholder::Image{"pic"}, "旧图");
  MarkdownLayoutTreeBuilder::AppendText(layout, node, "尾");
  layout.Layout({300, 200, -1, context.get()});
  auto full = layout.BuildRenderTree();
  image->alt_text_ = "新图";
  layout.Layout({300, 200, 1, context.get()});
  auto limited = layout.BuildRenderTree();
  const auto* p = static_cast<const RenderParagraph*>(limited->GetNode(1));
  const auto end = p->GetCharRange().end_;
  ASSERT_GT(end, 0);
  ASSERT_LE(end, 3);
  EXPECT_EQ(p->GetText({0, 5}), std::string("AB\n").substr(0, end));
  EXPECT_TRUE(p->GetText({end, 5}).empty());
  EXPECT_EQ(
      static_cast<const RenderParagraph*>(full->GetNode(1))->GetText({0, 5}),
      "AB\n旧图尾");
}

TEST(MarkdownRenderTreeTest, ReadsGlobalTextAcrossParagraphsAndPlaceholders) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource("甲**😀**\n\n> ![图示](pic)乙\n\n[丙](url)丁",
                           context.get());
  EXPECT_EQ(tree->GetText({1, 5}), "😀\n图示乙\n丙");
  EXPECT_EQ(tree->GetText({2, 3}), "图示");
  EXPECT_EQ(tree->GetText({2, 4}), "图示乙\n");
  EXPECT_EQ(tree->GetText({4, 100}), "丙丁\n");
  EXPECT_TRUE(tree->GetText({2, 2}).empty());
  EXPECT_TRUE(tree->GetText({6, 100}).empty());
  EXPECT_TRUE(MarkdownRenderTree().GetText({0, 1}).empty());
}

TEST(MarkdownRenderTreeTest, SeparatesCellsAndRowsInGlobalText) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource("前\n\n|ab|cd|\n|-|-|\n|![图示](pic)|ef|\n\n后",
                           context.get());
  EXPECT_EQ(tree->GetText({0, 100}), "前\nab cd\n图示 ef\n后\n");
  EXPECT_EQ(tree->GetText({2, 3}), "b ");
  EXPECT_EQ(tree->GetText({3, 7}), "cd\n图示 e");
  EXPECT_EQ(tree->GetText({6, 8}), "ef\n");
}

TEST(MarkdownRenderTreeTest, KeepsExplicitLineBreaksInGlobalText) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource("a\n\nb\n", context.get(), SourceType::kPlainText);
  EXPECT_EQ(tree->GetText({0, 5}), "a\n\nb\n");
  EXPECT_EQ(tree->GetText({1, 4}), "\n\nb");
}

TEST(MarkdownRenderTreeTest, StopsGlobalTextAtTruncatedLine) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownParserDiscount parser;
  auto style = MarkdownStyleReader::ReadStyle({}, nullptr, context.get());
  auto layout = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("首\n\nABCDEFGHIJ![尾](pic)\n\n末"), style, context.get());
  layout->Layout({70, 200, 2, context.get()});
  auto tree = layout->BuildRenderTree();
  const auto end = tree->GetRoot()->GetCharRange().end_;
  ASSERT_GT(end, 1);
  ASSERT_LT(end, 11);
  EXPECT_EQ(tree->GetText({0, 100}),
            "首\n" + std::string("ABCDEFGHIJ", end - 1));
  EXPECT_TRUE(tree->GetText({end, 100}).empty());
}

TEST(MarkdownRenderTreeTest, CopiesListPrefixesOnlyAtItemStarts) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource("- 甲乙\n- ![图示](pic)丙", context.get());
  EXPECT_EQ(tree->GetRoot()->GetCharRange().end_, 4);
  EXPECT_EQ(tree->GetText({0, 4}), "- 甲乙\n- 图示丙\n");
  EXPECT_EQ(tree->GetText({0, 1}), "- 甲");
  EXPECT_EQ(tree->GetText({1, 2}), "乙\n");
  EXPECT_EQ(tree->GetText({1, 3}), "乙\n- 图示");
  EXPECT_TRUE(tree->GetText({2, 2}).empty());
  EXPECT_EQ(tree->CharOffsetToSourceOffset(2), 7);
}

TEST(MarkdownRenderTreeTest, CopiesTaskStatesAndNestedListNumbers) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource("> 3. [X] **done**\n>    + [ ] todo\n> 4. next",
                           context.get());
  EXPECT_EQ(tree->GetRoot()->GetCharRange().end_, 12);
  EXPECT_EQ(tree->GetText({0, 12}), "[x] done\n[ ] todo\n4. next\n");
  EXPECT_EQ(tree->GetText({4, 9}), "[ ] todo\n4. n");
  EXPECT_EQ(tree->GetText({9, 12}), "ext\n");
}

TEST(MarkdownRenderTreeTest, CopiesMarkerOnceForMultiParagraphItem) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* item = layout.AppendChild<LayoutListItem>(layout.GetRoot());
  item->marker_.emplace(LayoutListMarker::Ordered{"3)", {}});
  for (auto* text : {"first", "second"}) {
    auto* p = layout.AppendChild<LayoutParagraph>(item);
    MarkdownLayoutTreeBuilder::AppendText(layout, p, text);
  }
  layout.Layout({300, 200, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  EXPECT_EQ(tree->GetText({0, 11}), "3) first\nsecond\n");
  EXPECT_EQ(tree->GetText({5, 11}), "second\n");
}

TEST(MarkdownRenderTreeTest, CopiesNestedPrefixesBeforeTruncatedText) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* outer = layout.AppendChild<LayoutListItem>(layout.GetRoot());
  outer->marker_.emplace(LayoutListMarker::Ordered{"2.", {}});
  auto* inner = layout.AppendChild<LayoutListItem>(outer);
  inner->marker_.emplace(LayoutListMarker::Ordered{"i)", {}});
  auto* p = layout.AppendChild<LayoutParagraph>(inner);
  MarkdownLayoutTreeBuilder::AppendText(layout, p, "first\nsecond");
  layout.Layout({300, 200, 1, context.get()});
  auto tree = layout.BuildRenderTree();
  EXPECT_EQ(tree->GetText({0, 3}), "2. i) fir");
  EXPECT_EQ(tree->GetText({1, 3}), "ir");
  const auto end = tree->GetRoot()->GetCharRange().end_;
  ASSERT_LE(end, 6);
  EXPECT_EQ(tree->GetText({0, 100}), "2. i) " + std::string("first\n", end));
}

std::string DrawnTextWithColor(const MarkdownRenderTree& tree,
                               MarkdownContext* context, uint32_t color,
                               int32_t count = RenderNode::kAllChars) {
  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree.Draw(&canvas, context, count);
  canvas.EndPaint();
  std::string result;
  for (const auto& op : canvas.GetJson()[0].GetArray()) {
    if (op.HasMember("text") &&
        op["painter"]["fill_color"].GetUint() == color) {
      result += op["text"].GetString();
    }
  }
  return result;
}

TEST(MarkdownRenderTreeTest, AppliesStyleAcrossParagraphsTableCellsAndLists) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource(
      "首甲\n\n# 标\n\n> 引\n\n|乙|丙|\n|-|-|\n|**丁**|戊|\n\n- 己尾",
      context.get());
  ASSERT_EQ(tree->GetRoot()->GetCharRange().end_, 10);
  const auto bounds = tree->GetTextBoundingRect({1, 9});
  auto style = MarkdownStyleReader::ReadBaseStyle({}, nullptr, context.get());
  style.color_ = 0xff125689;
  tree->ApplyStyleInRange(style, {1, 9});
  EXPECT_EQ(DrawnTextWithColor(*tree, context.get(), style.color_),
            "甲标引乙丙丁戊己");
  EXPECT_EQ(DrawnTextWithColor(*tree, context.get(), style.color_, 7),
            "甲标引乙丙丁");
  EXPECT_EQ(tree->GetTextBoundingRect({1, 9}), bounds);
  EXPECT_EQ(tree->GetText({0, 10}), "首甲\n标\n引\n乙 丙\n丁 戊\n- 己尾\n");
}

TEST(MarkdownRenderTreeTest, KeepsStyleOverridesLocalToRenderResult) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* p = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  MarkdownLayoutTreeBuilder::AppendText(layout, p, "ABCDE");
  layout.Layout({300, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  auto other = layout.BuildRenderTree();
  auto style = MarkdownStyleReader::ReadBaseStyle({}, nullptr, context.get());
  style.color_ = 0xff123456;
  tree->ApplyStyleInRange(style, {0, 4});
  style.color_ = 0xff654321;
  tree->ApplyStyleInRange(style, {1, 3});
  tree->ApplyStyleInRange(style, {4, 4});
  EXPECT_EQ(DrawnTextWithColor(*tree, context.get(), 0xff123456), "AD");
  EXPECT_TRUE(DrawnTextWithColor(*other, context.get(), 0xff123456).empty());
  EXPECT_TRUE(DrawnTextWithColor(*other, context.get(), 0xff654321).empty());
  EXPECT_EQ(DrawnTextWithColor(*tree, context.get(), 0xff654321), "BC");
}

TEST(MarkdownRenderTreeTest, LayersRangeColorsOnTruncatedParagraph) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownParserDiscount parser;
  auto style = MarkdownStyleReader::ReadStyle({}, nullptr, context.get());
  auto layout = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("ABCDEFGHIJ\n\nhidden"), style, context.get());
  layout->Layout({90, 200, 1, context.get()});
  auto tree = layout->BuildRenderTree();
  const auto end = tree->GetRoot()->GetCharRange().end_;
  ASSERT_GT(end, 2);
  ASSERT_LT(end, 10);
  auto text = MarkdownStyleReader::ReadBaseStyle({}, nullptr, context.get());
  auto background = text;
  text.color_ = 0xff123456;
  background.background_color_ = 0xffabcdef;
  tree->ApplyStyleInRange(text, {1, 100});
  tree->ApplyStyleInRange(background, {1, 100});
  EXPECT_EQ(DrawnTextWithColor(*tree, context.get(), text.color_),
            std::string("BCDEFGHIJ", end - 1));

  MockMarkdownResourceLoader loader;
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), 2);
  canvas.EndPaint();
  const auto bounds = tree->GetTextBoundingRect({1, 2});
  int backgrounds = 0;
  for (const auto& op : canvas.GetJson()[0].GetArray()) {
    if (std::string_view(op["op"].GetString()) == "rect" &&
        op["painter"]["fill_color"].GetUint() == background.background_color_) {
      ++backgrounds;
      EXPECT_FLOAT_EQ(op["rect"]["left"].GetFloat(), bounds.GetLeft());
      EXPECT_FLOAT_EQ(op["rect"]["right"].GetFloat(), bounds.GetRight());
    }
  }
  EXPECT_EQ(backgrounds, 1);
}

using CharRangeType = MarkdownRenderTree::CharRangeType;

PointF CharCenter(const MarkdownRenderTree& tree, int32_t index) {
  const auto rect = tree.GetTextBoundingRect({index, index + 1});
  EXPECT_FALSE(rect.IsEmpty());
  return {rect.GetLeft() + rect.GetWidth() / 2,
          rect.GetTop() + rect.GetHeight() / 2};
}

void ExpectHitRange(const MarkdownRenderTree& tree, PointF point,
                    CharRangeType type, Range expected) {
  const auto range = tree.GetCharRangeByPoint(point, type);
  EXPECT_EQ(range.start_, expected.start_);
  EXPECT_EQ(range.end_, expected.end_);
}

TEST(MarkdownRenderTreeTest, HitsNearestWrappedLineAndParagraphInPageSpace) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->box_style_.margin_ = {2, 0, 0, 3};
  root->box_style_.padding_ = {1, 0, 0, 5};
  auto* first = layout.AppendChild<LayoutParagraph>(root);
  auto* second = layout.AppendChild<LayoutParagraph>(root);
  second->box_style_.margin_.top_ = 8;
  first->paragraph_style_.SetLineHeightInPxExact(14);
  second->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(layout, first, "甲乙丙丁戊")
      ->style_.SetTextSize(10);
  MarkdownLayoutTreeBuilder::AppendText(layout, second, "己庚")
      ->style_.SetTextSize(10);
  layout.Layout({38, 100, -1, context.get()});
  layout.Align({100, 50});
  auto tree = layout.BuildRenderTree();
  for (int i = 0; i < 7; ++i) {
    const auto point = CharCenter(*tree, i);
    EXPECT_EQ(tree->GetCharIndexByPoint(point), i);
    ExpectHitRange(*tree, point, CharRangeType::kChar, {i, i + 1});
  }
  EXPECT_EQ(tree->GetCharIndexByPoint({-1, -1}), 0);
  EXPECT_EQ(tree->GetCharIndexByPoint({100, 10}), 2);
  EXPECT_EQ(tree->GetCharIndexByPoint({0, 33}), 3);
  EXPECT_EQ(tree->GetCharIndexByPoint({0, 37}), 5);
  EXPECT_EQ(tree->GetCharIndexByPoint({100, 100}), 6);
  ExpectHitRange(*tree, {22, 21}, CharRangeType::kParagraph, {0, 5});
  ExpectHitRange(*tree, {22, 41}, CharRangeType::kParagraph, {5, 7});
}

TEST(MarkdownRenderTreeTest, RowHitsCellPaddingBeforeChoosingParagraph) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* table = layout.AppendChild<LayoutTable>(layout.GetRoot());
  table->box_style_.margin_ = {3, 0, 0, 4};
  auto* row = layout.AppendChild<LayoutTableRow>(table);
  auto* left = layout.AppendChild<LayoutTableCell>(row);
  auto* right = layout.AppendChild<LayoutTableCell>(row);
  right->box_style_.padding_.left_ = 12;
  right->vertical_align_ = MarkdownVerticalAlign::kBottom;
  auto* first = layout.AppendChild<LayoutParagraph>(left);
  auto* second = layout.AppendChild<LayoutParagraph>(right);
  first->paragraph_style_.SetLineHeightInPxExact(18);
  second->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(layout, first, "甲乙\n丙")
      ->style_.SetTextSize(10);
  MarkdownLayoutTreeBuilder::AppendText(layout, second, "丁戊")
      ->style_.SetTextSize(10);
  layout.Layout({100, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  const float edge = table->GetLayoutBox().border_rect_.GetLeft() +
                     right->GetLayoutBox().border_rect_.GetLeft();
  EXPECT_EQ(tree->GetCharIndexByPoint({edge - 1, 8}), 1);
  EXPECT_EQ(tree->GetCharIndexByPoint({edge, 8}), 1);
  // The right cell owns its padding even above its bottom-aligned text.
  ExpectHitRange(*tree, {edge + 1, 8}, CharRangeType::kParagraph, {4, 6});
  EXPECT_EQ(tree->GetCharIndexByPoint({edge + 7, 8}), 4);
  EXPECT_EQ(tree->GetCharIndexByPoint(CharCenter(*tree, 3)), 3);
  EXPECT_EQ(tree->GetCharIndexByPoint(CharCenter(*tree, 5)), 5);
  ExpectHitRange(*tree, {edge + 7, 8}, CharRangeType::kParagraph, {4, 6});
}

TEST(MarkdownRenderTreeTest, RowSkipsEmptyCellsAndHitsParagraphWithinCell) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* table = layout.AppendChild<LayoutTable>(layout.GetRoot());
  auto* row = layout.AppendChild<LayoutTableRow>(table);
  auto* left = layout.AppendChild<LayoutTableCell>(row);
  auto* empty = layout.AppendChild<LayoutTableCell>(row);
  auto* right = layout.AppendChild<LayoutTableCell>(row);
  empty->background_color_ = 0xff123456;
  empty->box_style_.padding_.right_ = 20;
  auto append = [&](LayoutTableCell* cell, const char* text) {
    auto* p = layout.AppendChild<LayoutParagraph>(cell);
    p->paragraph_style_.SetLineHeightInPxExact(14);
    MarkdownLayoutTreeBuilder::AppendText(layout, p, text)
        ->style_.SetTextSize(10);
    p->links_.push_back({{0, 1}, "url", {}});
  };
  append(left, "甲");
  append(left, "乙");
  append(right, "丙");
  layout.Layout({100, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  const auto* row_node = tree->GetRoot()->GetFirstChild();
  ASSERT_EQ(row_node->GetChildCount(), 3);
  ASSERT_EQ(row_node->GetFirstChild()->GetChildCount(), 2);
  EXPECT_EQ(tree->GetCharIndexByPoint({5, 5}), 0);
  EXPECT_EQ(tree->GetCharIndexByPoint({5, 22}), 1);
  EXPECT_EQ(tree->GetCharIndexByPoint({11, 22}), 1);
  EXPECT_EQ(tree->GetCharIndexByPoint({29, 5}), 2);
  // Selection snaps across empty cells, but clicks must land on the link.
  EXPECT_EQ(tree->GetClickTargetByPoint({11, 22}).link_, nullptr);
  EXPECT_EQ(tree->GetClickTargetByPoint({29, 14}).link_, nullptr);
  EXPECT_EQ(tree->GetClickTargetByPoint({35, 5}).link_, nullptr);
  EXPECT_EQ(tree->GetClickTargetByPoint({35, 14}).link_, &tree->GetLinks()[2]);
  // An exact tie chooses the left cell, then Y selects its second paragraph.
  EXPECT_EQ(tree->GetCharIndexByPoint({20, 25}), 1);
  EXPECT_EQ(tree->GetText({0, 3}), "甲\n乙 丙\n");
  EXPECT_EQ(tree->GetText({1, 2}), "乙 ");
}

TEST(MarkdownRenderTreeTest, HitTestComparesOverlappingSiblingsByYThenX) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto append = [&]() {
    auto* p = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
    p->paragraph_style_.SetLineHeightInPxExact(14);
    MarkdownLayoutTreeBuilder::AppendText(layout, p, "字")
        ->style_.SetTextSize(10);
    return p;
  };
  append();
  append();
  auto* last = append();
  last->box_style_.margin_.top_ = -20;
  last->box_style_.margin_.left_ = 35;
  layout.Layout({100, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  ASSERT_EQ(tree->GetTextBoundingRect({2, 3}), RectF(35, 8, 10, 14));
  EXPECT_EQ(tree->GetCharIndexByPoint({40, 6}), 0);
  EXPECT_EQ(tree->GetCharIndexByPoint({40, 11}), 2);
  EXPECT_EQ(tree->GetCharIndexByPoint({3, 18}), 1);
  EXPECT_EQ(tree->GetCharIndexByPoint({40, 18}), 2);
}

TEST(MarkdownRenderTreeTest, HitTestKeepsCellWhenOnlyItsPaddingIsVisible) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* table = layout.AppendChild<LayoutTable>(layout.GetRoot());
  table->scroll_x_ = true;
  auto* row = layout.AppendChild<LayoutTableRow>(table);
  auto* left = layout.AppendChild<LayoutTableCell>(row);
  auto* right = layout.AppendChild<LayoutTableCell>(row);
  right->box_style_.border_width_.left_ = 1;
  right->box_style_.padding_.left_ = 5;
  auto* first = layout.AppendChild<LayoutParagraph>(left);
  auto* second = layout.AppendChild<LayoutParagraph>(right);
  MarkdownLayoutTreeBuilder::AppendText(layout, first, "甲")
      ->style_.SetTextSize(10);
  MarkdownLayoutTreeBuilder::AppendText(layout, second, "乙丙")
      ->style_.SetTextSize(10);
  // The second cell starts at x=10, but its text starts at x=16.
  layout.Layout({13, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  EXPECT_FALSE(tree->GetTextBoundingRect({0, 1}).IsEmpty());
  EXPECT_TRUE(tree->GetTextBoundingRect({1, 3}).IsEmpty());
  EXPECT_EQ(tree->GetCharIndexByPoint({9, 5}), 0);
  EXPECT_EQ(tree->GetCharIndexByPoint({12, 5}), 1);
  ExpectHitRange(*tree, {12, 5}, CharRangeType::kParagraph, {1, 3});
}

TEST(MarkdownRenderTreeTest, HitTestAppliesScrollWithoutClippingToViewports) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->box_style_.margin_.left_ = 3;
  root->box_style_.min_width_ = 80;
  root->scroll_x_ = true;
  auto* paragraph = layout.AppendChild<LayoutParagraph>(root);
  paragraph->box_style_.margin_.left_ = 4;
  paragraph->scroll_x_ = true;
  paragraph->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(layout, paragraph,
                                        "甲乙丙丁戊\n己庚辛壬癸")
      ->style_.SetTextSize(10);
  layout.Layout({37, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  auto* outer = tree->GetRoot();
  EXPECT_EQ(tree->GetCharIndexByPoint({12, 7}), 0);
  // The inner viewport ends at x=23 and the outer one ends at y=14.
  outer->SetScrollXOffset(-14);
  outer->viewport_rect_ = RectF::MakeWH(30, 14);
  EXPECT_EQ(tree->GetCharIndexByPoint({12, 7}), 1);
  EXPECT_EQ(tree->GetCharIndexByPoint({18, 7}), 2);
  EXPECT_EQ(tree->GetCharIndexByPoint({-100, 7}), 0);
  EXPECT_EQ(tree->GetCharIndexByPoint({38, 7}), 4);
  EXPECT_EQ(tree->GetCharIndexByPoint({18, 100}), 8);
  outer->SetScrollXOffset(-40);
  EXPECT_TRUE(tree->GetTextBoundingRect({0, 11}).IsEmpty());
  EXPECT_EQ(tree->GetCharIndexByPoint({12, 7}), 4);
  ExpectHitRange(*tree, {12, 7}, CharRangeType::kChar, {4, 5});
}

TEST(MarkdownRenderTreeTest, HitRangesKeepPlaceholderAndUnicodeIndices) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto tree =
      RenderSource("首\n\n中😀。A![多字](pic)！B? C……尾", context.get());
  for (int i = 0; i < 14; ++i) {
    EXPECT_EQ(tree->GetCharIndexByPoint(CharCenter(*tree, i)), i);
  }
  const auto sentence = CharRangeType::kSentence;
  ExpectHitRange(*tree, CharCenter(*tree, 3), sentence, {1, 4});
  ExpectHitRange(*tree, CharCenter(*tree, 4), sentence, {4, 7});
  ExpectHitRange(*tree, CharCenter(*tree, 5), sentence, {4, 7});
  ExpectHitRange(*tree, CharCenter(*tree, 9), sentence, {7, 10});
  ExpectHitRange(*tree, CharCenter(*tree, 12), sentence, {10, 13});
  ExpectHitRange(*tree, CharCenter(*tree, 13), sentence, {13, 14});
  ExpectHitRange(*tree, CharCenter(*tree, 5), CharRangeType::kWord, {5, 6});
}

TEST(MarkdownRenderTreeTest, HitRangesStopAtLaidOutEnd) {
  auto context = CreateTestMarkdownSharedContext();
  auto empty = RenderSource("", context.get());
  EXPECT_EQ(empty->GetCharIndexByPoint({}), -1);
  ExpectHitRange(*empty, {}, CharRangeType::kParagraph, {});
  MarkdownParserDiscount parser;
  auto style = MarkdownStyleReader::ReadStyle({}, nullptr, context.get());
  auto layout = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("首\n\nABCDEFGHIJ\n\n末"), style, context.get());
  layout->Layout({70, 200, 2, context.get()});
  auto tree = layout->BuildRenderTree();
  const auto end = tree->GetRoot()->GetCharRange().end_;
  ASSERT_GT(end, 1);
  ASSERT_LT(end, 11);
  EXPECT_EQ(tree->GetCharIndexByPoint({100, 200}), end - 1);
  ExpectHitRange(*tree, {100, 200}, CharRangeType::kSentence, {1, end});
  ExpectHitRange(*tree, {100, 200}, CharRangeType::kParagraph, {1, end});
}

TEST(MarkdownRenderTreeTest, HitsBlankLineAndExplicitBreaksInPlainText) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource("前\n\n后", context.get(), SourceType::kPlainText);
  const auto first = CharCenter(*tree, 0);
  const auto last = CharCenter(*tree, 3);
  const auto middle = (first + last) / 2;
  EXPECT_EQ(tree->GetCharIndexByPoint(middle), 2);
  ExpectHitRange(*tree, first, CharRangeType::kSentence, {0, 2});
  ExpectHitRange(*tree, middle, CharRangeType::kSentence, {2, 3});
  ExpectHitRange(*tree, last, CharRangeType::kSentence, {3, 4});
}

TEST(MarkdownRenderTreeTest, HitsGlobalRangesAcrossTableRows) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree =
      RenderSource("前\n\n|甲|乙|\n|-|-|\n|丙|丁|\n\n后", context.get());
  for (int i = 0; i < 6; ++i) {
    const auto point = CharCenter(*tree, i);
    EXPECT_EQ(tree->GetCharIndexByPoint(point), i);
    ExpectHitRange(*tree, point, CharRangeType::kParagraph, {i, i + 1});
  }
}

TEST(MarkdownRenderTreeTest, RangeQueriesKeepClippingLocalToEachSubtree) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->scroll_x_ = true;
  root->box_style_.margin_.left_ = 3;
  root->box_style_.min_width_ = 60;
  auto* first = layout.AppendChild<LayoutParagraph>(root);
  first->scroll_x_ = true;
  first->box_style_.margin_.left_ = 20;
  first->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(layout, first, "甲乙丙")
      ->style_.SetTextSize(10);
  layout.AppendChild<LayoutSplit>(root)->line_style_.width_ = 2;
  auto* second = layout.AppendChild<LayoutParagraph>(root);
  second->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(layout, second, "丁戊")
      ->style_.SetTextSize(10);
  layout.Layout({43, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  tree->GetRoot()->viewport_rect_.SetWidth(20);

  // The first viewport is entirely outside the root's viewport. The
  // separator shares the second paragraph's start but has no characters.
  EXPECT_EQ(tree->GetText({1, 4}), "乙丙\n丁");
  EXPECT_EQ(tree->GetText({3, 5}), "丁戊\n");
  EXPECT_TRUE(tree->GetTextBoundingRect({0, 3}).IsEmpty());
  EXPECT_EQ(tree->GetTextBoundingRect({3, 5}), RectF(3, 16, 20, 14));
  EXPECT_EQ(tree->GetTextLineBoundingRect({1, 4}),
            (std::vector<RectF>{{23, 0, 0, 14}, {3, 16, 10, 14}}));
  EXPECT_EQ(tree->GetTextBoundingRect({1, 4}), RectF(3, 16, 10, 14));

  tree->GetRoot()->SetScrollXOffset(-10);
  EXPECT_EQ(tree->GetText({0, 5}), "甲乙丙\n丁戊\n");
  EXPECT_EQ(tree->GetTextLineBoundingRect({0, 5}),
            (std::vector<RectF>{{13, 0, 10, 14}, {3, 16, 10, 14}}));
  EXPECT_EQ(tree->GetTextBoundingRect({0, 5}), RectF(3, 0, 20, 30));
}

TEST(MarkdownRenderTreeTest, FindsTextAcrossConsecutiveEmptyColumns) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* table = layout.AppendChild<LayoutTable>(layout.GetRoot());
  auto* row = layout.AppendChild<LayoutTableRow>(table);
  for (int i = 0; i < 6; ++i) {
    auto* cell = layout.AppendChild<LayoutTableCell>(row);
    if (i == 1 || i == 4) {
      auto* paragraph = layout.AppendChild<LayoutParagraph>(cell);
      MarkdownLayoutTreeBuilder::AppendText(layout, paragraph,
                                            i == 1 ? "甲" : "乙")
          ->style_.SetTextSize(10);
    } else {
      cell->box_style_.padding_.right_ = 10;
    }
  }
  layout.Layout({100, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  ASSERT_EQ(tree->GetRoot()->GetFirstChild()->GetChildCount(), 6);
  // Text occupies [10, 20] and [40, 50]. Ties go to the preceding column.
  for (float x : {-10.f, 5.f, 21.f, 30.f}) {
    EXPECT_EQ(tree->GetCharIndexByPoint({x, 5}), 0);
  }
  for (float x : {31.f, 39.f, 55.f, 70.f}) {
    EXPECT_EQ(tree->GetCharIndexByPoint({x, 5}), 1);
  }
  EXPECT_EQ(tree->GetText({0, 2}), "甲 乙\n");
  EXPECT_EQ(tree->GetText({1, 2}), "乙\n");
}

TEST(MarkdownRenderTreeTest, CopiesListMarkerBeforeMultiParagraphCell) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* item = layout.AppendChild<LayoutListItem>(layout.GetRoot());
  // A zero-size marker still has copyable alt text.
  MarkdownUnorderedListMarkerStyle bullet{};
  bullet.size_.width_ = 0;
  item->marker_.emplace(bullet);
  auto* table = layout.AppendChild<LayoutTable>(item);
  auto* row = layout.AppendChild<LayoutTableRow>(table);
  auto* left = layout.AppendChild<LayoutTableCell>(row);
  auto* first = layout.AppendChild<LayoutParagraph>(left);
  MarkdownLayoutTreeBuilder::AppendText(layout, first, "甲");
  auto* second = layout.AppendChild<LayoutParagraph>(left);
  second->background_color_ = 0xff123456;
  MarkdownLayoutTreeBuilder::AppendText(layout, second, "乙丙");
  auto* right = layout.AppendChild<LayoutTableCell>(row);
  auto* last = layout.AppendChild<LayoutParagraph>(right);
  MarkdownLayoutTreeBuilder::AppendText(layout, last, "丁");
  layout.Layout({200, 200, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  EXPECT_EQ(tree->GetText({0, 4}), "- 甲\n乙丙 丁\n");
  EXPECT_EQ(tree->GetText({0, 2}), "- 甲\n乙");
  EXPECT_EQ(tree->GetText({2, 3}), "丙 ");
  EXPECT_EQ(tree->GetText({3, 4}), "丁\n");
}

TEST(MarkdownRenderTreeTest, KeepsClippedLinesAtTopAndBottomInDocumentOrder) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* paragraph = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  paragraph->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(layout, paragraph, "甲乙丙丁戊")
      ->style_.SetTextSize(10);
  layout.Layout({20, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  tree->GetRoot()->clip_to_viewport_ = true;
  tree->GetRoot()->viewport_rect_ = {0, 16, 20, 10};

  EXPECT_EQ(
      tree->GetTextLineBoundingRect({1, 5}),
      (std::vector<RectF>{{10, 16, 10, 0}, {0, 16, 20, 10}, {0, 26, 10, 0}}));
  EXPECT_EQ(tree->GetTextBoundingRect({1, 5}), RectF(0, 16, 20, 10));
  // The hidden last line must not extend the visible bounds to the left.
  EXPECT_EQ(tree->GetTextBoundingRect({3, 5}), RectF(10, 16, 10, 10));
}

TEST(MarkdownRenderTreeTest, ExcludesBlockViewFromTextAndAttachmentBounds) {
  class Loader final : public MockMarkdownResourceLoader {
   public:
    std::shared_ptr<MarkdownDrawable> LoadInlineView(const char* id,
                                                     float width,
                                                     float height) override {
      return LoadImage(id, width, 16, width, height, 0);
    }
  } loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree layout;
  auto* p = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  p->paragraph_style_.SetLineHeightInPxExact(20);
  MarkdownLayoutTreeBuilder::AppendText(layout, p, "甲")
      ->style_.SetTextSize(10);
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, p, LayoutPlaceholder::InlineView{"card", true}, "卡片");
  MarkdownLayoutTreeBuilder::AppendText(layout, p, "乙")
      ->style_.SetTextSize(10);
  auto local = std::make_shared<MarkdownTextAttachment>();
  local->start_index_ = 1;
  local->end_index_ = 2;
  local->rect_.color_ = 0xff112233;
  p->inline_attachments_.push_back(local);
  layout.Layout({100, 100, -1, context.get()});
  layout.Align({30, 40});
  auto tree = layout.BuildRenderTree();
  EXPECT_EQ(tree->GetText({0, 3}), "甲卡片乙\n");
  EXPECT_EQ(tree->GetTextLineBoundingRect({0, 3}),
            (std::vector<RectF>{{0, 0, 10, 20}, {0, 40, 10, 20}}));
  EXPECT_EQ(tree->GetTextBoundingRect({0, 3}), RectF(0, 0, 10, 60));
  EXPECT_TRUE(tree->GetTextBoundingRect({1, 2}).IsEmpty());
  EXPECT_EQ(tree->GetTextCharBoundingRect({1, 3}),
            tree->GetTextCharBoundingRect({2, 3}));

  std::vector<std::unique_ptr<MarkdownTextAttachment>> marks;
  auto& span = marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
  span->end_index_ = 3;
  span->rect_.color_ = 0xff445566;
  auto& relative =
      marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
  relative->start_index_ = -3;
  relative->end_index_ = -2;
  relative->rect_.color_ = 0xff778899;
  tree->AddTextAttachments(std::move(marks));
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree->Draw(&canvas, context.get());
  canvas.EndPaint();
  std::vector<float> tops;
  for (const auto& op : canvas.GetJson()[0].GetArray()) {
    if (std::string_view(op["op"].GetString()) == "rect") {
      EXPECT_EQ(op["painter"]["fill_color"].GetUint(), 0xff445566u);
      const auto& rect = op["rect"];
      EXPECT_EQ(rect["right"].GetFloat() - rect["left"].GetFloat(), 20);
      tops.push_back(rect["top"].GetFloat());
    }
  }
  EXPECT_EQ(tops, (std::vector<float>{0, 40}));

  // An unwrapped paragraph can have text on both sides of a block slot.
  // Query before Align, while there are no block view placements.
  p->scroll_x_ = true;
  layout.Layout({100, 100, -1, context.get()});
  auto unwrapped = layout.BuildRenderTree();
  EXPECT_TRUE(unwrapped->GetTextCharBoundingRect({1, 2}).empty());
  const auto chars = unwrapped->GetTextCharBoundingRect({0, 3});
  ASSERT_EQ(chars.size(), 2u);
  EXPECT_EQ(chars.front().GetRight(), 10);
  EXPECT_EQ(chars.back().GetLeft(), 110);
  EXPECT_EQ(unwrapped->GetTextLineBoundingRect({0, 3}),
            (std::vector<RectF>{{0, 0, 10, 20}, {100, 0, 0, 20}}));
}

TEST(MarkdownRenderTreeTest, SkipsOnlyBlockReplacementsInTextBounds) {
  class Loader final : public MockMarkdownResourceLoader {
   public:
    MarkdownReplacementView LoadReplacementView(void*, int32_t, float width,
                                                float height) override {
      return {LoadImage("replacement", 20, 14, width, height, 0), "替换"};
    }
  } loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree layout;
  for (bool block : {true, false}) {
    auto* p = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
    MarkdownLayoutTreeBuilder::AppendPlaceholder(
        layout, p, LayoutPlaceholder::Replacement{nullptr, 1, block});
  }
  layout.Layout({100, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  EXPECT_EQ(tree->GetText({0, 2}), "替换\n替换\n");
  EXPECT_TRUE(tree->GetTextCharBoundingRect({0, 1}).empty());
  EXPECT_FALSE(tree->GetTextBoundingRect({1, 2}).IsEmpty());
  EXPECT_EQ(tree->GetTextLineBoundingRect({0, 2}),
            tree->GetTextLineBoundingRect({1, 2}));
}

TEST(MarkdownRenderTreeTest, CollectsLinksAndImagesInDocumentOrder) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto tree = RenderSource(
      "前😀[甲![图示](pic)](url \"说明\")\n\n"
      "|a|[乙](cell)|\n|-|-|\n|![图](pic)|b|\n\n[丙](url)",
      context.get());
  const auto& links = tree->GetLinks();
  ASSERT_EQ(links.size(), 3u);
  EXPECT_EQ(links[0].url_, "url");
  EXPECT_EQ(links[0].title_, "说明");
  EXPECT_EQ(links[0].range_.start_, 2);
  EXPECT_EQ(links[0].range_.end_, 4);
  EXPECT_EQ(links[0].GetContent(), "甲图示");
  EXPECT_EQ(links[1].url_, "cell");
  EXPECT_EQ(links[1].range_.start_, 5);
  EXPECT_EQ(links[1].range_.end_, 6);
  EXPECT_EQ(links[1].GetContent(), "乙");
  EXPECT_FALSE(tree->GetTextBoundingRect(links[1].range_).IsEmpty());
  EXPECT_EQ(links[2].url_, "url");
  EXPECT_EQ(links[2].range_.start_, 8);
  EXPECT_EQ(links[2].GetContent(), "丙");

  const auto& images = tree->GetImages();
  ASSERT_EQ(images.size(), 2u);
  EXPECT_EQ(images[0].url_, "pic");
  EXPECT_EQ(images[0].char_index_, 3);
  EXPECT_EQ(images[1].url_, "pic");
  EXPECT_EQ(images[1].char_index_, 6);
  EXPECT_EQ(static_cast<MockImage*>(images[1].image_)->src_, "pic");
}

TEST(MarkdownRenderTreeTest, SkipsFailedImagesAndOtherPlaceholders) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto tree = RenderSource(
      "![失败](invalid)![按钮](inlineview://id)$x$[[ref]]![成功](ok)",
      context.get());
  EXPECT_TRUE(tree->GetInlineViews().empty());
  ASSERT_EQ(tree->GetImages().size(), 1u);
  EXPECT_EQ(tree->GetImages()[0].url_, "ok");
  EXPECT_EQ(tree->GetImages()[0].char_index_, 3);
}

TEST(MarkdownRenderTreeTest, ClipsLinksAndImagesToEachLayoutResult) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownParserDiscount parser;
  auto style = MarkdownStyleReader::ReadStyle({}, &loader, context.get());
  auto layout = MarkdownLayoutTreeBuilder::Build(
      parser.Parse(
          "首\n\n[ABCDEFGHIJ](first)![图](pic)[末](second)\n\n[尾](last)"),
      style, context.get());
  layout->Layout({70, 200, 2, context.get()});
  auto limited = layout->BuildRenderTree();
  const auto end = limited->GetRoot()->GetCharRange().end_;
  ASSERT_GT(end, 1);
  ASSERT_LT(end, 11);
  layout->Layout({500, 200, -1, context.get()});
  auto full = layout->BuildRenderTree();
  ASSERT_EQ(full->GetLinks().size(), 3u);
  EXPECT_EQ(full->GetLinks()[0].GetContent(), "ABCDEFGHIJ");
  ASSERT_EQ(full->GetImages().size(), 1u);
  EXPECT_EQ(full->GetImages()[0].char_index_, 11);
  ASSERT_EQ(limited->GetLinks().size(), 1u);
  EXPECT_EQ(limited->GetLinks()[0].range_.start_, 1);
  EXPECT_EQ(limited->GetLinks()[0].range_.end_, end);
  EXPECT_EQ(limited->GetLinks()[0].GetContent(),
            std::string("ABCDEFGHIJ", end - 1));
  EXPECT_TRUE(limited->GetImages().empty());
}

TEST(MarkdownRenderTreeTest, UsesTargetCharacterFontSizeForTypewriterCursor) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree layout;
  auto* p = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  p->paragraph_style_.SetLineHeightInPxExact(40);
  MarkdownLayoutTreeBuilder::AppendText(layout, p, "甲")
      ->style_.SetTextSize(10);
  MarkdownLayoutTreeBuilder::AppendText(layout, p, "乙丙")
      ->style_.SetTextSize(22);
  MarkdownLayoutTreeBuilder::AppendText(layout, p, "丁")
      ->style_.SetTextSize(14);
  layout.Layout({200, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  const auto frame = tree->PrepareTypewriterFrame(context.get(), 1, true);
  ASSERT_TRUE(frame.cursor_);
  const auto second = tree->PrepareTypewriterFrame(context.get(), 2, true);
  EXPECT_EQ(second.cursor_, frame.cursor_);
  const auto rect = tree->GetTextCharBoundingRect({1, 2}).front();
  EXPECT_EQ(frame.cursor_rect_.GetLeft(), rect.GetLeft());
  MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), frame);
  canvas.EndPaint();
  const auto& ops = canvas.GetJson()[0];
  ASSERT_EQ(ops.Size(), 2u);
  EXPECT_STREQ(ops[0]["text"].GetString(), "甲");
  EXPECT_STREQ(ops[1]["text"].GetString(), "…");
  EXPECT_FLOAT_EQ(ops[1]["painter"]["text_size"].GetFloat(), 22);
  const auto last = tree->PrepareTypewriterFrame(context.get(), 3, true);
  const auto end = tree->PrepareTypewriterFrame(context.get(), 4, false);
  EXPECT_NE(last.cursor_, frame.cursor_);
  EXPECT_EQ(end.cursor_, last.cursor_);
  canvas.StartPaint();
  tree->Draw(&canvas, context.get(), end);
  canvas.EndPaint();
  const auto& final_ops = canvas.GetJson()[0];
  EXPECT_FLOAT_EQ(
      final_ops[final_ops.Size() - 1]["painter"]["text_size"].GetFloat(), 14);
  EXPECT_FALSE(tree->PrepareTypewriterFrame(context.get(), 4, true).cursor_);
  EXPECT_FALSE(MarkdownRenderTree()
                   .PrepareTypewriterFrame(context.get(), 1, false)
                   .cursor_);
}

TEST(MarkdownRenderTreeTest, CursorFollowsScrollAndSkipsBlockViews) {
  class Loader final : public MockMarkdownResourceLoader {
   public:
    std::shared_ptr<MarkdownDrawable> LoadInlineView(const char* id,
                                                     float width,
                                                     float height) override {
      return LoadImage(id, width, 16, width, height, 0);
    }
  } loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto tree =
      RenderSource("甲乙丙丁\n\n![](blockview://card)\n\n戊", context.get());
  auto* root = tree->GetRoot();
  const auto target = tree->GetTextCharBoundingRect({2, 3}).front();
  root->scroll_x_ = true;
  root->viewport_rect_ = {0, 0, target.GetLeft(), 100};
  EXPECT_FALSE(tree->PrepareTypewriterFrame(context.get(), 2, true).cursor_);
  root->SetScrollXOffset(-target.GetLeft());
  const auto frame = tree->PrepareTypewriterFrame(context.get(), 2, true);
  ASSERT_TRUE(frame.cursor_);
  EXPECT_EQ(frame.cursor_rect_.GetLeft(), 0);
  EXPECT_EQ(frame.clip_, root->viewport_rect_);
  root->SetScrollXOffset(0);
  root->scroll_x_ = false;
  EXPECT_FALSE(tree->PrepareTypewriterFrame(context.get(), 4, true).cursor_);
  EXPECT_TRUE(tree->PrepareTypewriterFrame(context.get(), 5, true).cursor_);
}

TEST(MarkdownRenderTreeTest, TypewriterEndsAtLastLaidOutCharacter) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownParserDiscount parser;
  auto style = MarkdownStyleReader::ReadStyle({}, nullptr, context.get());
  auto layout = MarkdownLayoutTreeBuilder::Build(
      parser.Parse("甲乙丙丁戊己庚辛"), style, context.get());
  layout->Layout({70, 100, 1, context.get()});
  auto tree = layout->BuildRenderTree();
  const auto end = tree->GetRoot()->GetCharRange().end_;
  ASSERT_GT(end, 0);
  ASSERT_LT(end, 8);
  const auto frame = tree->PrepareTypewriterFrame(context.get(), end, false);
  ASSERT_TRUE(frame.cursor_);
  EXPECT_EQ(frame.cursor_rect_.GetLeft(),
            tree->GetTextCharBoundingRect({end - 1, end}).front().GetRight());
  EXPECT_FALSE(tree->PrepareTypewriterFrame(context.get(), end, true).cursor_);
  layout->SetTypewriterCursorStyle({"missing", MarkdownVerticalAlign::kTop});
  layout->Layout({300, 100, -1, context.get()});
  auto missing = layout->BuildRenderTree();
  EXPECT_FALSE(missing->PrepareTypewriterFrame(context.get(), 1, true).cursor_);
}

TEST(MarkdownRenderTreeTest, IndexesOnlyOverflowingScrollRegionsInTreeOrder) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->scroll_x_ = true;
  root->box_style_.min_width_ = 100;
  for (const char* text : {"甲", "甲乙丙丁", "甲乙丙", "甲乙丙丁戊"}) {
    auto* p = layout.AppendChild<LayoutParagraph>(root);
    p->scroll_x_ = true;
    MarkdownLayoutTreeBuilder::AppendText(layout, p, text)
        ->style_.SetTextSize(10);
  }
  layout.Layout({30, 200, -1, context.get()});
  auto narrow = layout.BuildRenderTree();
  const auto* page = narrow->GetRoot();
  const auto& regions = narrow->GetScrollableRegions();
  ASSERT_EQ(regions.size(), 3u);
  EXPECT_EQ(regions[0], page);
  EXPECT_EQ(regions[1], page->GetChild(1));
  EXPECT_EQ(regions[2], page->GetChild(3));
  EXPECT_FALSE(static_cast<const RenderBlock*>(page->GetChild(0))->scroll_x_);
  EXPECT_FALSE(static_cast<const RenderBlock*>(page->GetChild(2))->scroll_x_);

  layout.Layout({30, 200, 2, context.get()});
  auto limited = layout.BuildRenderTree();
  ASSERT_TRUE(limited->GetRoot()->clip_to_viewport_);
  ASSERT_EQ(limited->GetScrollableRegions().size(), 2u);
  EXPECT_EQ(limited->GetScrollableRegions().front(), limited->GetRoot());
  EXPECT_EQ(limited->GetScrollableRegions().back(),
            limited->GetRoot()->GetChild(1));

  // The page still clips truncated rows when no horizontal scrolling is needed.
  layout.Layout({100, 200, 2, context.get()});
  auto wide = layout.BuildRenderTree();
  EXPECT_TRUE(wide->GetRoot()->clip_to_viewport_);
  EXPECT_FALSE(wide->GetRoot()->scroll_x_);
  EXPECT_TRUE(wide->GetScrollableRegions().empty());
  EXPECT_EQ(wide->GetScrollableRegionByPoint({1, 1}), nullptr);
  EXPECT_FALSE(wide->CanScroll({1, 1}, {-1, 0}));
  EXPECT_EQ(regions.size(), 3u);
  EXPECT_EQ(regions[2]->content_width_, 50);
}

TEST(MarkdownRenderTreeTest, HitsVisibleScrollViewportsInPageCoordinates) {
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->scroll_x_ = true;
  root->box_style_.min_width_ = 80;
  root->box_style_.margin_ = {2, 0, 0, 3};
  auto* table = layout.AppendChild<LayoutTable>(root);
  table->scroll_x_ = true;
  table->box_style_.margin_.left_ = 4;
  table->box_style_.min_width_ = 90;
  auto* row = layout.AppendChild<LayoutTableRow>(table);
  layout.AppendChild<LayoutTableCell>(row)->box_style_.padding_.top_ = 8;
  layout.Layout({37, 100});
  layout.Align({100, 200});
  auto tree = layout.BuildRenderTree();
  auto* page = tree->GetRoot();
  ASSERT_EQ(tree->GetScrollableRegions().size(), 2u);
  const auto* inner = tree->GetScrollableRegions().back();
  EXPECT_EQ(tree->GetScrollableRegionByPoint({3, 2}), page);
  EXPECT_EQ(tree->GetScrollableRegionByPoint({7, 2}), inner);
  EXPECT_EQ(tree->GetScrollableRegionByPoint({37, 2}), nullptr);
  EXPECT_EQ(tree->GetScrollableRegionByPoint({7, 10}), nullptr);

  // The table moves to [-7, 23), clipped by the page at x=3.
  page->SetScrollXOffset(-14);
  EXPECT_EQ(tree->GetScrollableRegionByPoint({2, 5}), nullptr);
  EXPECT_EQ(tree->GetScrollableRegionByPoint({3, 5}), inner);
  EXPECT_EQ(tree->GetScrollableRegionByPoint({23, 5}), page);
  EXPECT_FALSE(tree->CanScroll({3, 5}, {1, 0}));
  EXPECT_TRUE(tree->CanScroll({23, 5}, {1, 0}));
  page->SetScrollXOffset(-40);
  EXPECT_EQ(tree->GetScrollableRegionByPoint({3, 5}), page);
}

TEST(MarkdownRenderTreeTest, ChecksScrollDirectionWithoutMovingContent) {
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->scroll_x_ = true;
  root->box_style_.min_width_ = 160;
  layout.AppendChild<LayoutSplit>(root)->line_style_.width_ = 2;
  layout.Layout({80, 60});
  auto tree = layout.BuildRenderTree();
  auto* page = tree->GetRoot();
  const PointF point{40, 1};
  EXPECT_FALSE(tree->CanScroll({81, 1}, {-1, 0}));
  EXPECT_FALSE(tree->CanScroll(point, {}));
  EXPECT_FALSE(tree->CanScroll(point, {0, 5}));
  EXPECT_FALSE(tree->CanScroll(point, {-1, 2}));
  EXPECT_TRUE(tree->CanScroll(point, {-1, 1}));
  EXPECT_FALSE(tree->CanScroll(point, {1, 0}));
  EXPECT_EQ(page->GetScrollXOffset(), 0);

  page->SetScrollXOffset(-79);
  EXPECT_TRUE(tree->CanScroll(point, {-10, 0}));
  EXPECT_TRUE(tree->CanScroll(point, {10, 0}));
  EXPECT_EQ(page->GetScrollXOffset(), -79);
  page->SetScrollXOffset(-80);
  EXPECT_FALSE(tree->CanScroll(point, {-1, 0}));
  EXPECT_TRUE(tree->CanScroll(point, {1, 0}));
  EXPECT_EQ(page->GetScrollXOffset(), -80);
}

TEST(MarkdownRenderTreeTest, UpdatesHitScrollBlockAndClampsBothEdges) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* p = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  p->scroll_x_ = true;
  p->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(layout, p, "甲乙丙丁戊")
      ->style_.SetTextSize(10);
  layout.Layout({30, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  const PointF point{5, 7};
  auto* block = tree->GetScrollableRegionByPoint(point);
  ASSERT_NE(block, nullptr);
  EXPECT_FALSE(tree->GetRoot()->SetScrollXOffset(-10));
  EXPECT_FALSE(tree->GetRoot()->StartScrollInertia(-100));
  EXPECT_FALSE(block->SetScrollXOffset(10));
  EXPECT_TRUE(block->SetScrollXOffset(-10));
  EXPECT_EQ(tree->GetCharIndexByPoint(point), 1);
  EXPECT_EQ(tree->GetTextBoundingRect({1, 2}), RectF(0, 0, 10, 14));
  EXPECT_TRUE(block->SetScrollXOffset(-100));
  EXPECT_EQ(block->GetScrollXOffset(), -20);
  EXPECT_FALSE(block->SetScrollXOffset(-25));
  EXPECT_FALSE(tree->CanScroll(point, {-1, 0}));
  EXPECT_TRUE(block->SetScrollXOffset(50));
  EXPECT_EQ(block->GetScrollXOffset(), 0);
  EXPECT_FALSE(tree->CanScroll(point, {1, 0}));
  ASSERT_TRUE(block->StartScrollInertia(-500));
  EXPECT_TRUE(block->AdvanceScrollInertia(100));
  EXPECT_EQ(tree->GetCharIndexByPoint(point), 2);
  EXPECT_FALSE(tree->CanScroll(point, {-1, 0}));
  EXPECT_EQ(tree->GetRoot()->GetScrollXOffset(), 0);
}

TEST(MarkdownRenderTreeTest, ScrollInertiaStopsOnTheFrameThatHitsAnEdge) {
  RenderBlock block(RectF(3, 0, 34, 10));
  block.scroll_x_ = true;
  block.content_width_ = 80;
  block.viewport_rect_ = {-3, 0, 37, 10};
  EXPECT_FALSE(block.StartScrollInertia(1000));
  ASSERT_TRUE(block.StartScrollInertia(-1000));
  EXPECT_TRUE(block.AdvanceScrollInertia(100));
  EXPECT_EQ(block.GetScrollXOffset(), -46);
  EXPECT_FALSE(block.HasScrollInertia());
  EXPECT_FALSE(block.AdvanceScrollInertia(16));
  EXPECT_FALSE(block.StartScrollInertia(-1000));
  ASSERT_TRUE(block.StartScrollInertia(1000));
  EXPECT_TRUE(block.AdvanceScrollInertia(100));
  EXPECT_EQ(block.GetScrollXOffset(), 0);
  EXPECT_FALSE(block.HasScrollInertia());
}

TEST(MarkdownRenderTreeTest, ScrollInertiaDecaysIndependentlyOfFrameRate) {
  RenderBlock block(RectF::MakeWH(100, 10));
  block.scroll_x_ = true;
  block.content_width_ = 1000;
  ASSERT_TRUE(block.StartScrollInertia(-1000));
  EXPECT_FALSE(block.AdvanceScrollInertia(0));
  EXPECT_TRUE(block.AdvanceScrollInertia(100));
  const float first = block.GetScrollXOffset();
  EXPECT_LT(first, 0);
  EXPECT_TRUE(block.AdvanceScrollInertia(100));
  const float second = block.GetScrollXOffset();
  EXPECT_LT(second, first);
  EXPECT_GT(second - first, first);
  EXPECT_TRUE(block.AdvanceScrollInertia(2000));
  const float end = block.GetScrollXOffset();
  EXPECT_LT(end, second);
  EXPECT_GT(end, -900);
  EXPECT_FALSE(block.HasScrollInertia());

  block.SetScrollXOffset(0);
  ASSERT_TRUE(block.StartScrollInertia(-1000));
  EXPECT_TRUE(block.AdvanceScrollInertia(200));
  EXPECT_NEAR(block.GetScrollXOffset(), second, 0.001f);
  for (int i = 0; i < 125; ++i) {
    block.AdvanceScrollInertia(16);
  }
  EXPECT_NEAR(block.GetScrollXOffset(), end, 0.001f);
  EXPECT_FALSE(block.HasScrollInertia());
}

TEST(MarkdownRenderTreeTest, InterruptsInertiaExplicitlyOrOnManualScroll) {
  RenderBlock block(RectF::MakeWH(100, 10));
  block.scroll_x_ = true;
  block.content_width_ = 300;
  EXPECT_FALSE(block.StartScrollInertia(-1));
  ASSERT_TRUE(block.StartScrollInertia(-500));
  EXPECT_TRUE(block.AdvanceScrollInertia(16));
  block.StopScrollInertia();
  EXPECT_FALSE(block.AdvanceScrollInertia(16));
  ASSERT_TRUE(block.StartScrollInertia(500));
  EXPECT_TRUE(block.SetScrollXOffset(-50));
  EXPECT_FALSE(block.HasScrollInertia());
  ASSERT_TRUE(block.StartScrollInertia(-500));
  EXPECT_FALSE(block.SetScrollXOffset(-50));
  EXPECT_FALSE(block.AdvanceScrollInertia(16));
  EXPECT_EQ(block.GetScrollXOffset(), -50);
}

TEST(MarkdownRenderTreeTest, RelayoutMatchesBlocksWhenScrollRegionsChange) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->scroll_x_ = true;
  root->box_style_.min_width_ = 100;
  auto* group = layout.AppendChild<LayoutBlock>(root);
  group->background_color_ = 0xff123456;
  for (const char* text : {"甲乙丙丁", "甲乙丙丁戊己庚辛壬癸"}) {
    auto* p = layout.AppendChild<LayoutParagraph>(group);
    p->scroll_x_ = true;
    p->paragraph_style_.SetLineHeightInPxExact(14);
    MarkdownLayoutTreeBuilder::AppendText(layout, p, text)
        ->style_.SetTextSize(10);
  }
  layout.Layout({30, 100, -1, context.get()});
  auto old = layout.BuildRenderTree();
  ASSERT_EQ(old->GetScrollableRegions().size(), 3u);
  old->GetScrollableRegionByPoint({5, 7})->SetScrollXOffset(-8);
  auto* second = old->GetScrollableRegionByPoint({5, 21});
  second->SetScrollXOffset(-31);
  ASSERT_TRUE(second->StartScrollInertia(-100));
  old->GetRoot()->SetScrollXOffset(-60);

  // Flattening the group changes render IDs. The first paragraph now fits,
  // so the second changes its index in the scroll list as well.
  group->background_color_ = 0;
  layout.Layout({60, 100, -1, context.get()});
  auto wider = layout.BuildRenderTree();
  const auto& regions = wider->GetScrollableRegions();
  ASSERT_EQ(regions.size(), 2u);
  EXPECT_NE(regions[1]->GetId(), second->GetId());
  EXPECT_EQ(regions[0]->GetScrollXOffset(), 0);
  EXPECT_EQ(regions[1]->GetScrollXOffset(), 0);
  wider->InheritScrollState(*old);
  EXPECT_EQ(regions[0]->GetScrollXOffset(), -40);
  EXPECT_EQ(regions[1]->GetScrollXOffset(), -31);
  const auto* text = regions[1]->GetFirstChild();
  EXPECT_EQ(regions[1]->GetGlobalOffset(),
            (regions[1]->GetPageOrigin() - PointF{40, 0}));
  EXPECT_EQ(text->GetGlobalOffset(), (text->GetPageOrigin() - PointF{71, 0}));
  EXPECT_FALSE(regions[1]->HasScrollInertia());
  EXPECT_EQ(old->GetRoot()->GetScrollXOffset(), -60);
  EXPECT_TRUE(second->HasScrollInertia());

  layout.Layout({30, 100, -1, context.get()});
  auto narrow = layout.BuildRenderTree();
  narrow->InheritScrollState(*wider);
  ASSERT_EQ(narrow->GetScrollableRegions().size(), 3u);
  EXPECT_EQ(narrow->GetScrollableRegions()[1]->GetScrollXOffset(), 0);
  EXPECT_EQ(narrow->GetScrollableRegions()[2]->GetScrollXOffset(), -31);
}

TEST(MarkdownRenderTreeTest, InheritsLatestDisplayedOffsetAtTreeSwap) {
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->scroll_x_ = true;
  root->box_style_.min_width_ = 160;
  layout.AppendChild<LayoutSplit>(root)->line_style_.width_ = 2;
  layout.Layout({80, 60});
  auto displayed = layout.BuildRenderTree();
  displayed->GetRoot()->SetScrollXOffset(-10);
  layout.Layout({90, 60});
  auto pending = layout.BuildRenderTree();
  displayed->GetRoot()->SetScrollXOffset(-50);
  EXPECT_EQ(pending->GetRoot()->GetScrollXOffset(), 0);
  pending->InheritScrollState(*displayed);
  EXPECT_EQ(pending->GetRoot()->GetScrollXOffset(), -50);
  pending->GetRoot()->SetScrollXOffset(-20);
  EXPECT_EQ(displayed->GetRoot()->GetScrollXOffset(), -50);

  MarkdownLayoutTree rebuilt;
  rebuilt.GetRoot()->scroll_x_ = true;
  rebuilt.GetRoot()->box_style_.min_width_ = 160;
  rebuilt.AppendChild<LayoutSplit>(rebuilt.GetRoot())->line_style_.width_ = 2;
  rebuilt.Layout({80, 60});
  auto fresh = rebuilt.BuildRenderTree();
  fresh->InheritScrollState(*displayed);
  EXPECT_EQ(fresh->GetRoot()->GetScrollXOffset(), -50);
}

TEST(MarkdownRenderTreeTest, InheritsByLayoutBlockIdAndTypeAcrossReparses) {
  auto context = CreateTestMarkdownSharedContext();
  auto style = MarkdownStyleReader::ReadStyle({}, nullptr, context.get());
  style.code_block_.scroll_.scroll_x_ = true;
  style.table_.scroll_.scroll_x_ = true;
  style.table_.block_.min_width_ = 160;
  const auto render = [&](const std::string& source, std::string_view id) {
    MarkdownParserDiscount parser;
    auto layout = MarkdownLayoutTreeBuilder::Build(parser.Parse(source), style,
                                                   context.get());
    layout->Layout({80, 500, -1, context.get()});
    return layout->BuildRenderTree(source, id);
  };
  const std::string code = "```\n甲乙丙丁戊己庚辛壬癸\n```";
  const std::string other = "```\nabcdefghijklmnopqrstuvwxyz\n```";
  auto old = render(code, "doc");
  ASSERT_EQ(old->GetScrollableRegions().size(), 1u);
  const auto origin = old->GetScrollableRegions()[0]->GetPageOrigin();
  ASSERT_TRUE(old->GetScrollableRegionByPoint(origin)->SetScrollXOffset(-20));
  // The new first code block takes the original ID, even though the source
  // and document ID changed. The original text moved to a different ID.
  auto inserted = render(other + "\n\n" + code, "new");
  inserted->InheritScrollState(*old);
  ASSERT_EQ(inserted->GetScrollableRegions().size(), 2u);
  EXPECT_EQ(inserted->GetScrollableRegions()[0]->GetScrollXOffset(), -20);
  EXPECT_EQ(inserted->GetScrollableRegions()[1]->GetScrollXOffset(), 0);

  // A table occupying the same layout ID must not inherit a paragraph offset.
  auto table = render("|a|b|\n|-|-|\n|c|d|", "doc");
  table->InheritScrollState(*old);
  ASSERT_EQ(table->GetScrollableRegions().size(), 1u);
  EXPECT_EQ(table->GetScrollableRegions()[0]->GetScrollXOffset(), 0);
}

TEST(MarkdownRenderTreeTest, GlobalOffsetsFollowNestedScrollWithoutDrift) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->scroll_x_ = true;
  root->box_style_.min_width_ = 80;
  root->box_style_.margin_ = {2, 0, 0, 3};
  auto* p = layout.AppendChild<LayoutParagraph>(root);
  p->scroll_x_ = true;
  p->box_style_.margin_.left_ = 4;
  p->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(layout, p, "甲乙丙丁戊")
      ->style_.SetTextSize(10);
  layout.Layout({37, 100, -1, context.get()});
  layout.Align({100, 200});
  auto tree = layout.BuildRenderTree();
  auto* outer = tree->GetRoot();
  auto* inner = tree->GetScrollableRegionByPoint({8, 9});
  ASSERT_NE(inner, nullptr);
  ASSERT_NE(inner, outer);
  const auto* text = inner->GetFirstChild();
  EXPECT_EQ(text->GetGlobalOffset(), (PointF{7, 2}));
  ASSERT_TRUE(inner->SetScrollXOffset(-10));
  ASSERT_TRUE(outer->SetScrollXOffset(-4));
  EXPECT_EQ(outer->GetGlobalOffset(), (PointF{3, 2}));
  EXPECT_EQ(inner->GetGlobalOffset(), (PointF{3, 2}));
  EXPECT_EQ(text->GetGlobalOffset(), (PointF{-7, 2}));
  EXPECT_EQ(text->GetPageOrigin(), (PointF{7, 2}));
  EXPECT_EQ(text->GetOrigin(), (PointF{107, 202}));
  EXPECT_EQ(tree->GetTextBoundingRect({1, 2}), RectF(3, 2, 10, 14));
  EXPECT_EQ(tree->GetCharIndexByPoint({8, 9}), 1);
  EXPECT_EQ(inner->HitTest({9, 7}, CharRangeType::kChar).start_, 1);
  const auto frame = tree->PrepareTypewriterFrame(context.get(), 1, true);
  ASSERT_TRUE(frame.cursor_);
  EXPECT_EQ(frame.cursor_rect_.GetLeft(), 3);

  ASSERT_TRUE(inner->SetScrollXOffset(-5.25f));
  EXPECT_EQ(text->GetGlobalOffset(), (PointF{-2.25f, 2}));
  ASSERT_TRUE(outer->SetScrollXOffset(0));
  EXPECT_EQ(text->GetGlobalOffset(), (PointF{1.75f, 2}));
  ASSERT_TRUE(inner->SetScrollXOffset(0));
  for (size_t i = 0; i < tree->GetNodeCount(); ++i) {
    const auto* node = tree->GetNode(i);
    EXPECT_EQ(node->GetGlobalOffset(), node->GetPageOrigin());
  }
}

TEST(MarkdownRenderTreeTest, ViewRectKeepsDocumentOrderAndRepeatedUrls) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto tree = RenderSource(
      "[甲![图](pic)](url)\n\n|a|[乙](cell)|\n|-|-|\n|![图](pic)|b|\n\n"
      "[丙](url)",
      context.get());
  const auto& links = tree->GetLinks();
  const auto& images = tree->GetImages();
  ASSERT_EQ(links.size(), 3u);
  ASSERT_EQ(images.size(), 2u);
  const RectF page{0, 0, 500, 1000};
  EXPECT_EQ(tree->GetLinksByViewRect(page),
            (std::vector<const MarkdownRenderTree::Link*>{&links[0], &links[1],
                                                          &links[2]}));
  EXPECT_EQ(tree->GetImageByViewRect(page),
            (std::vector<const MarkdownImage*>{&images[0], &images[1]}));
  const auto cell = tree->GetTextBoundingRect(links[1].range_);
  EXPECT_EQ(tree->GetLinksByViewRect(cell),
            (std::vector<const MarkdownRenderTree::Link*>{&links[1]}));
  EXPECT_TRUE(tree->GetImageByViewRect(cell).empty());
  const auto pos = CharCenter(*tree, images[1].char_index_);
  EXPECT_EQ(tree->GetImageByViewRect({pos.x_, pos.y_, 1, 1}),
            (std::vector<const MarkdownImage*>{&images[1]}));
  for (const auto& rect : {RectF{}, RectF{510, 0, 10, 1000}}) {
    EXPECT_TRUE(tree->GetLinksByViewRect(rect).empty());
    EXPECT_TRUE(tree->GetImageByViewRect(rect).empty());
  }
}

TEST(MarkdownRenderTreeTest, ViewRectChecksEachWrappedLinkFragment) {
  auto context = CreateTestMarkdownSharedContext();
  MarkdownLayoutTree layout;
  auto* p = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  p->paragraph_style_.SetLineHeightInPxExact(14);
  MarkdownLayoutTreeBuilder::AppendText(layout, p, "甲乙丙丁戊")
      ->style_.SetTextSize(10);
  p->links_.push_back({{2, 4}, "url", {}});
  layout.Layout({30, 100, -1, context.get()});
  auto tree = layout.BuildRenderTree();
  // The link runs from the right end of line one to the left of line two.
  ASSERT_EQ(tree->GetTextLineBoundingRect({2, 4}),
            (std::vector<RectF>{{20, 0, 10, 14}, {0, 14, 10, 14}}));
  EXPECT_TRUE(tree->GetLinksByViewRect({10, 0, 10, 28}).empty());
  EXPECT_EQ(tree->GetClickTargetByPoint({25, 7}).link_, &tree->GetLinks()[0]);
  EXPECT_EQ(tree->GetClickTargetByPoint({5, 21}).link_, &tree->GetLinks()[0]);
  EXPECT_EQ(tree->GetClickTargetByPoint({15, 7}).link_, nullptr);
  for (const auto& rect :
       {RectF{19, 0, 2, 14}, RectF{0, 14, 1, 1}, RectF{0, 0, 30, 28}}) {
    auto links = tree->GetLinksByViewRect(rect);
    ASSERT_EQ(links.size(), 1u);
    EXPECT_EQ(links.front()->GetContent(), "丙丁");
  }
}

TEST(MarkdownRenderTreeTest, ViewRectFollowsNestedScrollAndClips) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree layout;
  auto* root = layout.GetRoot();
  root->scroll_x_ = true;
  root->box_style_.min_width_ = 80;
  root->box_style_.margin_ = {2, 0, 0, 3};
  auto* p = layout.AppendChild<LayoutParagraph>(root);
  p->scroll_x_ = true;
  p->box_style_.margin_.left_ = 4;
  for (int i = 0; i < 3; ++i) {
    MarkdownLayoutTreeBuilder::AppendPlaceholder(
        layout, p, LayoutPlaceholder::Image{"pic", 20, 12});
    p->links_.push_back({{i, i + 1}, "url", {}});
  }
  layout.Layout({37, 100, -1, context.get()});
  layout.Align({100, 200});
  auto tree = layout.BuildRenderTree();
  auto* outer = tree->GetRoot();
  auto* inner = tree->GetScrollableRegionByPoint({8, 5});
  ASSERT_NE(inner, nullptr);
  ASSERT_NE(inner, outer);
  const auto& links = tree->GetLinks();
  const auto& images = tree->GetImages();
  ASSERT_EQ(links.size(), 3u);
  ASSERT_EQ(images.size(), 3u);
  const RectF page{0, 0, 100, 100};
  EXPECT_EQ(
      tree->GetLinksByViewRect(page),
      (std::vector<const MarkdownRenderTree::Link*>{&links[0], &links[1]}));
  EXPECT_EQ(tree->GetImageByViewRect(page),
            (std::vector<const MarkdownImage*>{&images[0], &images[1]}));
  ASSERT_TRUE(inner->SetScrollXOffset(-20));
  EXPECT_EQ(
      tree->GetLinksByViewRect(page),
      (std::vector<const MarkdownRenderTree::Link*>{&links[1], &links[2]}));
  EXPECT_EQ(tree->GetImageByViewRect(page),
            (std::vector<const MarkdownImage*>{&images[1], &images[2]}));
  ASSERT_TRUE(outer->SetScrollXOffset(-10));
  // The second image now spans [-3, 17), clipped by the outer viewport at 3.
  EXPECT_TRUE(tree->GetLinksByViewRect({0, 0, 3, 100}).empty());
  EXPECT_TRUE(tree->GetImageByViewRect({0, 0, 3, 100}).empty());
  EXPECT_EQ(tree->GetImageByViewRect({3, 0, 1, 100}),
            (std::vector<const MarkdownImage*>{&images[1]}));
  EXPECT_EQ(tree->GetCharIndexByPoint({1, 8}), 1);
  EXPECT_EQ(tree->GetClickTargetByPoint({1, 8}).link_, nullptr);
  EXPECT_EQ(tree->GetClickTargetByPoint({5, 8}).link_, &links[1]);
  ASSERT_TRUE(outer->SetScrollXOffset(-40));
  EXPECT_TRUE(tree->GetLinksByViewRect(page).empty());
  EXPECT_TRUE(tree->GetImageByViewRect(page).empty());
}

TEST(MarkdownRenderTreeTest, ClickPrefersLinkThenImageThenAttachment) {
  MockMarkdownResourceLoader loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto tree = RenderSource("[甲![图](a)](url)![乙](b)丙", context.get());
  ASSERT_EQ(tree->GetLinks().size(), 1u);
  ASSERT_EQ(tree->GetImages().size(), 2u);
  std::vector<std::unique_ptr<MarkdownTextAttachment>> marks;
  auto& mark = marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
  mark->end_index_ = 4;
  mark->id_ = "all";
  tree->AddTextAttachments(std::move(marks));

  for (int index : {0, 1}) {
    const auto hit = tree->GetClickTargetByPoint(CharCenter(*tree, index));
    EXPECT_EQ(hit.link_, &tree->GetLinks().front());
    EXPECT_EQ(hit.image_, nullptr);
    EXPECT_EQ(hit.attachment_, nullptr);
  }
  const auto image = CharCenter(*tree, 2);
  const auto hit = tree->GetClickTargetByPoint(image);
  EXPECT_EQ(hit.link_, nullptr);
  EXPECT_EQ(hit.image_, &tree->GetImages()[1]);
  EXPECT_EQ(hit.attachment_, nullptr);
  EXPECT_EQ(tree->GetClickTargetByPoint(image, 2).image_, nullptr);
  EXPECT_EQ(tree->GetClickTargetByPoint(CharCenter(*tree, 0), 0).link_,
            nullptr);

  const auto last = CharCenter(*tree, 3);
  EXPECT_EQ(tree->GetClickTargetByPoint(last).attachment_,
            tree->GetTextAttachments().front().get());
  const PointF trailing{450, last.y_};
  EXPECT_EQ(tree->GetCharIndexByPoint(trailing), 3);
  EXPECT_EQ(tree->GetClickTargetByPoint(trailing).attachment_, nullptr);
}

TEST(MarkdownRenderTreeTest, ClickResolvesAttachmentsInRegistrationOrder) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource("甲**乙**丙丁", context.get());
  std::vector<std::unique_ptr<MarkdownTextAttachment>> marks;
  auto& decoration =
      marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
  decoration->end_index_ = 4;
  auto& source = marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
  source->index_type_ = CharIndexType::kSource;
  source->start_index_ = 3;
  source->end_index_ = 4;
  source->id_ = "bold";
  auto& tail = marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
  tail->start_index_ = -2;
  tail->end_index_ = -1;
  tail->id_ = "last";
  tree->AddTextAttachments(std::move(marks));
  const auto& attachments = tree->GetTextAttachments();
  const auto second = CharCenter(*tree, 1);
  const auto third = CharCenter(*tree, 2);
  const auto last = CharCenter(*tree, 3);
  EXPECT_EQ(tree->GetClickTargetByPoint(second, 2).attachment_,
            attachments[1].get());
  EXPECT_EQ(tree->GetClickTargetByPoint(third, 3).attachment_,
            attachments[2].get());
  EXPECT_EQ(tree->GetClickTargetByPoint(last, 3).attachment_, nullptr);
  EXPECT_EQ(tree->GetClickTargetByPoint(third).attachment_, nullptr);
  EXPECT_EQ(tree->GetClickTargetByPoint(last).attachment_,
            attachments[2].get());
  tree->ClearAttachments();
  EXPECT_EQ(tree->GetClickTargetByPoint(last).attachment_, nullptr);
}

TEST(MarkdownRenderTreeTest, CollectsLoadedViewsInDocumentOrder) {
  class Loader final : public MockMarkdownResourceLoader {
   public:
    std::shared_ptr<MarkdownDrawable> LoadInlineView(const char* id,
                                                     float width,
                                                     float height) override {
      auto view = LoadImage(id, 12, 14, width, height, 0);
      loaded.push_back(view);
      return view;
    }
    std::vector<std::weak_ptr<MarkdownDrawable>> loaded;
  } loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  auto tree = RenderSource(
      "前😀![徽](inlineview://badge)\n\n![卡](blockview://card)\n\n"
      "|甲|![按钮](blockview://badge)|\n|-|-|\n|![图](pic)|$x$|\n\n"
      "- ![列表](blockview://card)",
      context.get());
  const auto& views = tree->GetInlineViews();
  ASSERT_EQ(views.size(), 4u);
  EXPECT_EQ(views[0].id_, "badge");
  EXPECT_EQ(views[0].char_index_, 2);
  EXPECT_FALSE(views[0].is_block_view_);
  EXPECT_EQ(views[0].view_, loader.loaded[0].lock().get());
  EXPECT_EQ(views[1].id_, "card");
  EXPECT_EQ(views[1].char_index_, 3);
  EXPECT_TRUE(views[1].is_block_view_);
  EXPECT_EQ(views[1].view_, loader.loaded[1].lock().get());
  // Block views in table cells and at list starts lay out inline.
  EXPECT_EQ(views[2].id_, "badge");
  EXPECT_EQ(views[2].char_index_, 5);
  EXPECT_FALSE(views[2].is_block_view_);
  EXPECT_NE(views[2].view_, views[0].view_);
  EXPECT_EQ(views[3].id_, "card");
  EXPECT_EQ(views[3].char_index_, 8);
  EXPECT_FALSE(views[3].is_block_view_);
  EXPECT_EQ(views[3].view_, loader.loaded.back().lock().get());
  ASSERT_EQ(tree->GetImages().size(), 1u);
  EXPECT_EQ(tree->GetImages()[0].char_index_, 6);
}

TEST(MarkdownRenderTreeTest, RegistersReplacementViewsByNodeIdPerLayout) {
  class Loader final : public MockMarkdownResourceLoader {
   public:
    MarkdownReplacementView LoadReplacementView(void*, int32_t id, float width,
                                                float height) override {
      if (id == 18) {
        return {};
      }
      auto view = LoadImage("replacement", 12, 14, width, height, 0);
      loaded.push_back(view);
      return {std::move(view), "替换"};
    }
    std::vector<std::weak_ptr<MarkdownDrawable>> loaded;
  } loader;
  auto context = CreateTestMarkdownSharedContext();
  context->SetResourceLoader(&loader);
  MarkdownLayoutTree layout;
  auto* p = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  MarkdownLayoutTreeBuilder::AppendText(layout, p, "甲");
  for (int id : {17, 18}) {
    MarkdownLayoutTreeBuilder::AppendPlaceholder(
        layout, p, LayoutPlaceholder::Replacement{nullptr, id});
  }
  auto* block = layout.AppendChild<LayoutParagraph>(layout.GetRoot());
  MarkdownLayoutTreeBuilder::AppendPlaceholder(
      layout, block, LayoutPlaceholder::Replacement{nullptr, 19, true});
  layout.Layout({300, 200, -1, context.get()});
  auto full = layout.BuildRenderTree();
  const auto& views = full->GetInlineViews();
  ASSERT_EQ(views.size(), 2u);
  EXPECT_EQ(views[0].id_, "17");
  EXPECT_EQ(views[0].char_index_, 1);
  EXPECT_FALSE(views[0].is_block_view_);
  EXPECT_EQ(views[1].id_, "19");
  EXPECT_EQ(views[1].char_index_, 3);
  EXPECT_TRUE(views[1].is_block_view_);

  layout.Layout({300, 200, 1, context.get()});
  auto limited = layout.BuildRenderTree();
  ASSERT_EQ(limited->GetInlineViews().size(), 1u);
  EXPECT_EQ(limited->GetInlineViews()[0].id_, "17");
  EXPECT_NE(limited->GetInlineViews()[0].view_, views[0].view_);
  EXPECT_EQ(views[0].view_, loader.loaded[0].lock().get());
  EXPECT_EQ(views[1].view_, loader.loaded[1].lock().get());
  full.reset();
  EXPECT_TRUE(loader.loaded[0].expired());
}

TEST(MarkdownRenderTreeTest, UpdatesBlockBackgroundAndMarkerBounds) {
  class Drawable final : public MarkdownBackgroundDrawable {
   public:
    MeasureResult OnMeasure(MeasureSpec) override { return {}; }
    void SetBounds(RectF bounds) override { bounds_ = bounds; }
    void DrawOnRect(tttext::ICanvasHelper*, RectF, tttext::Painter*) override {}
    void DrawOnPath(tttext::ICanvasHelper*, MarkdownPath*, RectF,
                    tttext::Painter*) override {}
    RectF bounds_;
  };
  MarkdownRenderTree tree(RectF(5, 7, 100, 50));
  auto* root = tree.GetRoot();
  root->scroll_x_ = true;
  root->content_width_ = 150;
  auto background = std::make_shared<Drawable>();
  root->background_drawable_ = background;
  auto marker = std::make_shared<Drawable>();
  root->marker_ = std::make_unique<RenderListMarker>();
  root->marker_->drawable_ = marker;
  root->marker_->rect_ = {3, 4, 12, 20};

  tree.UpdateDrawableBounds();
  EXPECT_EQ(background->bounds_, RectF(5, 7, 150, 50));
  EXPECT_EQ(marker->bounds_, RectF(8, 11, 12, 20));
  ASSERT_TRUE(root->SetScrollXOffset(-20));
  EXPECT_EQ(background->bounds_, RectF(-15, 7, 150, 50));
  EXPECT_EQ(marker->bounds_, RectF(-12, 11, 12, 20));
}

void ExpectRegionRange(Range range, int32_t first, int32_t last) {
  EXPECT_EQ(range.start_, first);
  EXPECT_EQ(range.end_, last);
}

TEST(MarkdownRenderTreeTest, RegionsUseRootChildrenAndKeepTableTogether) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource("甲\n\n|a|b|\n|-|-|\n|文|x|\n\n乙", context.get());
  const auto* root = tree->GetRoot();
  ASSERT_EQ(tree->GetRegionCount(), 3);
  EXPECT_EQ(&tree->GetRegions(), &root->GetChildren());
  EXPECT_EQ(tree->GetRegionIndexByNode(*root), -1);
  const auto* table = tree->GetRegion(1);
  ASSERT_EQ(table->GetChildCount(), 2);
  EXPECT_EQ(tree->GetRegionIndexByNode(*table), 1);
  const auto* cell = table->GetLastChild()->GetLastChild();
  ASSERT_NE(cell, nullptr);
  EXPECT_EQ(tree->GetRegionIndexByNode(*cell), 1);
  EXPECT_EQ(tree->GetRegionIndexByNode(*cell->GetFirstChild()), 1);
  EXPECT_EQ(tree->GetRegion(2), root->GetLastChild());
  EXPECT_GT(tree->GetRegion(2)->GetId(), 3u);
  EXPECT_EQ(tree->GetRegionIndexByCharIndex(-1), -1);
  EXPECT_EQ(tree->GetRegionIndexByCharIndex(0), 0);
  for (int i = 1; i < 5; ++i) {
    EXPECT_EQ(tree->GetRegionIndexByCharIndex(i), 1);
  }
  EXPECT_EQ(tree->GetRegionIndexByCharIndex(5), 2);
  EXPECT_EQ(tree->GetRegionIndexByCharIndex(6), -1);
}

TEST(MarkdownRenderTreeTest, FindsRegionsInPageCoordinatesAcrossGaps) {
  MarkdownRenderTree tree(RectF(5, 7, 80, 80), {0, 4});
  auto* root = tree.GetRoot();
  root->scroll_x_ = true;
  root->content_width_ = 150;
  auto* region =
      tree.AppendChild<RenderBlock>(root, {3, 2, 90, 10}, Range{0, 2});
  region->scroll_x_ = true;
  region->content_width_ = 130;
  tree.AppendChild<RenderBlock>(root, {3, 20, 30, 2}, Range{2, 2});
  tree.AppendChild<RenderBlock>(root, {3, 30, 50, 10}, Range{2, 4});
  EXPECT_EQ(tree.GetRegionRect(0), RectF(8, 9, 90, 10));
  ASSERT_TRUE(region->SetScrollXOffset(-10));
  ASSERT_TRUE(root->SetScrollXOffset(-20));
  EXPECT_EQ(tree.GetRegionRect(0), RectF(-12, 9, 90, 10));
  EXPECT_EQ(tree.GetRegionIndexByCharIndex(2), 2);
  ExpectRegionRange(tree.GetShowedRegions(10, 19), 0, 0);
  ExpectRegionRange(tree.GetShowedRegions(20, 25), 0, 1);
  ExpectRegionRange(tree.GetShowedRegions(27, 29), 1, 1);
  ExpectRegionRange(tree.GetShowedRegions(35, 21), 0, 2);
  ExpectRegionRange(tree.GetShowedRegions(31, 43), 1, 2);
  ExpectRegionRange(tree.GetShowedRegions(-20, 0), 0, 0);
  ExpectRegionRange(tree.GetShowedRegions(60, 90), 2, 2);
}

TEST(MarkdownRenderTreeTest,
     ChangedRegionsFollowAnimationAndRelativeAttachments) {
  auto context = CreateTestMarkdownSharedContext();
  auto tree = RenderSource("甲乙\n\n丙丁\n\n戊己\n\n庚辛", context.get());
  ASSERT_EQ(tree->GetRegionCount(), 4);
  ExpectRegionRange(tree->GetChangedRegionsWhenAnimationUpdated(1, 4), 0, 2);
  ExpectRegionRange(tree->GetChangedRegionsWhenAnimationUpdated(8, 5), 2, 3);
  ExpectRegionRange(tree->GetChangedRegionsWhenAnimationUpdated(5, 5), 2, 2);
  std::vector<std::unique_ptr<MarkdownTextAttachment>> marks;
  auto& mark = marks.emplace_back(std::make_unique<MarkdownTextAttachment>());
  mark->start_index_ = -3;
  mark->end_index_ = -1;
  tree->AddTextAttachments(std::move(marks));
  ExpectRegionRange(tree->GetChangedRegionsWhenAnimationUpdated(8, 5), 1, 3);
  ExpectRegionRange(tree->GetChangedRegionsWhenAnimationUpdated(2, 4), 0, 2);
  tree->ClearAttachments();
  ExpectRegionRange(tree->GetChangedRegionsWhenAnimationUpdated(5, 8), 2, 3);
}

TEST(MarkdownRenderTreeTest, EmptyTreeHasNoRegions) {
  MarkdownRenderTree tree;
  EXPECT_EQ(tree.GetRegionCount(), 0);
  EXPECT_EQ(tree.GetRegionIndexByCharIndex(0), -1);
  ExpectRegionRange(tree.GetShowedRegions(0, 100), -1, -1);
  ExpectRegionRange(tree.GetChangedRegionsWhenAnimationUpdated(0, 1), -1, -1);
}

}  // namespace
}  // namespace serval::markdown::testing
