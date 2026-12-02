// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_node.h"

#include <memory>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/layout/markdown_layout_paragraph.h"
#include "markdown/layout/markdown_layout_table.h"
#include "markdown/render/markdown_render_node.h"
#include "testing/markdown/markdown_render_test_utils.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_canvas.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"

namespace serval::markdown {
namespace {

std::unique_ptr<tttext::Paragraph> MakeScrollText(const char* content) {
  auto paragraph = tttext::Paragraph::Create();
  tttext::Style style;
  style.SetTextSize(10);
  paragraph->AddTextRun(&style, content);
  return paragraph;
}

class ScrollDrawable : public MarkdownDrawable {
 public:
  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override {
    auto painter = canvas->CreatePainter();
    painter->SetFillColor(0xff123456);
    canvas->DrawRect(x, y, x + 10, y + 8, painter.get());
  }

 protected:
  MeasureResult OnMeasure(MeasureSpec) override {
    return {.width_ = 10, .height_ = 8, .baseline_ = 6};
  }
};

class MarkdownRenderScrollTest : public ::testing::Test {
 protected:
  MarkdownLayoutNode::LayoutResult Layout(
      MarkdownLayoutNode* node, float width = 40, float height = 200,
      int32_t max_lines = 100,
      tttext::LayoutMode width_mode = tttext::LayoutMode::kAtMost) {
    render_.Reset();
    const auto result =
        node->Layout({.width = width,
                      .width_mode = width_mode,
                      .height = height,
                      .height_mode = tttext::LayoutMode::kAtMost,
                      .max_lines = max_lines});
    render_.Take(node, {.absolute_position = {10, 20}, .absolute_char_pos = 7});
    return result;
  }

  void Render(MarkdownLayoutNode* node) {
    canvas_.StartPaint();
    render_.Get(node)->Render({.canvas = &canvas_, .cursor = nullptr});
    canvas_.EndPaint();
  }

  std::vector<RectF> Rects(MarkdownLayoutNode* node, int32_t start, int32_t end,
                           MarkdownRenderNode::RectType type =
                               MarkdownRenderNode::RectType::kSelection,
                           MarkdownRenderNode::RectCoordinate coordinate =
                               MarkdownRenderNode::RectCoordinate::kAbsolute) {
    std::vector<RectF> result;
    render_.Get(node)->GetSelectionRectByCharPos(&result, 7 + start, 7 + end,
                                                 type, coordinate);
    return result;
  }

  testing::RenderTreeForTest render_;
  std::shared_ptr<MarkdownContext> context_ =
      testing::CreateTestMarkdownSharedContext();
  testing::MockMarkdownResourceLoader loader_;
  testing::MockMarkdownCanvas canvas_{&loader_};
};

TEST_F(MarkdownRenderScrollTest, MeasuresUnwrappedContentInsideViewport) {
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeScrollText("abcdefghij"));
  paragraph.SetScrollX(true);

  const auto result = Layout(&paragraph);

  EXPECT_EQ(result.line_count, 1);
  EXPECT_EQ(result.char_count, 10);
  EXPECT_FALSE(result.overflow);
  EXPECT_FLOAT_EQ(result.width, 40);
  EXPECT_FLOAT_EQ(paragraph.GetContentRect().GetWidth(), 100);
  EXPECT_FLOAT_EQ(paragraph.GetViewportRect().GetWidth(), 40);
  EXPECT_FLOAT_EQ(render_.Get(&paragraph)->GetMinScrollXOffset(), -60);
  EXPECT_TRUE(paragraph.ClipToBounds());
}

TEST_F(MarkdownRenderScrollTest, ContainerKeepsBoxEdgesAndParentConstraints) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutNode scroller(context_.get());
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeScrollText("abcdefghij"));
  scroller.SetScrollX(true);
  scroller.SetMargins({7, 11, 13, 17});
  scroller.SetPaddings({2, 3, 4, 5});
  BorderSide border{};
  border.type_ = MarkdownBorderType::kSolid;
  border.width_ = 1;
  scroller.SetBorders({border, border, border, border});
  scroller.AppendChild(&paragraph);
  root.AppendChild(&scroller);

  const auto result = Layout(&root, 60);

  EXPECT_FLOAT_EQ(result.width, 60);
  EXPECT_FLOAT_EQ(scroller.GetLayoutRect().GetLeft(), 7);
  EXPECT_FLOAT_EQ(scroller.GetLayoutRect().GetWidth(), 40);
  EXPECT_FLOAT_EQ(scroller.GetContentRect().GetWidth(), 108);
  EXPECT_FLOAT_EQ(paragraph.GetLayoutRect().GetWidth(), 100);
  EXPECT_EQ(paragraph.GetLineCount(), 1);
  ASSERT_TRUE(render_.Get(&scroller)->SetScrollXOffset(-20));
  const auto range = render_.Get(&root)->GetCharRangeByPoint(
      {12, 16}, MarkdownRenderNode::CharRangeType::kChar);
  EXPECT_EQ(range.start_, 9);
  const auto rects =
      Rects(&root, 0, 1, MarkdownRenderNode::RectType::kCharBounding);
  ASSERT_EQ(rects.size(), 1u);
  EXPECT_FLOAT_EQ(rects[0].GetLeft(), 0);
}

TEST_F(MarkdownRenderScrollTest,
       ClampsOffsetsAndKeepsNewRenderStateIndependent) {
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeScrollText("abcdefghij"));
  paragraph.SetScrollX(true);
  Layout(&paragraph);

  EXPECT_FALSE(render_.Get(&paragraph)->SetScrollXOffset(10));
  EXPECT_TRUE(render_.Get(&paragraph)->SetScrollXOffset(-25));
  EXPECT_FALSE(render_.Get(&paragraph)->SetScrollXOffset(-25));
  EXPECT_FLOAT_EQ(render_.Get(&paragraph)->GetScrollXOffset(), -25);
  Layout(&paragraph);
  EXPECT_FLOAT_EQ(render_.Get(&paragraph)->GetScrollXOffset(), 0);
  EXPECT_TRUE(render_.Get(&paragraph)->SetScrollXOffset(-200));
  EXPECT_FLOAT_EQ(render_.Get(&paragraph)->GetScrollXOffset(), -60);

  Layout(&paragraph, 60);
  EXPECT_FLOAT_EQ(render_.Get(&paragraph)->GetScrollXOffset(), 0);
  paragraph.SetParagraph(MakeScrollText("ab"));
  const auto result = Layout(&paragraph, 60);
  EXPECT_FLOAT_EQ(result.width, 20);
  EXPECT_FLOAT_EQ(render_.Get(&paragraph)->GetScrollXOffset(), 0);
  EXPECT_FLOAT_EQ(render_.Get(&paragraph)->GetMinScrollXOffset(), 0);
}

TEST_F(MarkdownRenderScrollTest, DisablingScrollRestoresWrapping) {
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeScrollText("abcdefghij"));
  paragraph.SetScrollX(true);
  Layout(&paragraph);
  render_.Get(&paragraph)->SetScrollXOffset(-20);

  paragraph.SetScrollX(false);
  const auto result = Layout(&paragraph);

  EXPECT_FALSE(paragraph.ScrollX());
  EXPECT_FALSE(paragraph.ClipToBounds());
  EXPECT_FLOAT_EQ(render_.Get(&paragraph)->GetScrollXOffset(), 0);
  EXPECT_GT(result.line_count, 1);
  EXPECT_LE(result.width, 40);
}

TEST_F(MarkdownRenderScrollTest, HitTestingUsesScrolledViewportCoordinates) {
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeScrollText("abcdefghij"));
  paragraph.SetScrollX(true);
  Layout(&paragraph);
  render_.Get(&paragraph)->SetScrollXOffset(-20);

  auto range = render_.Get(&paragraph)
                   ->GetCharRangeByPoint(
                       {5, 5}, MarkdownRenderNode::CharRangeType::kChar);
  EXPECT_EQ(range.start_, 9);
  EXPECT_EQ(range.end_, 10);
  range = render_.Get(&paragraph)
              ->GetCharRangeByPoint({-100, 5},
                                    MarkdownRenderNode::CharRangeType::kChar);
  EXPECT_EQ(range.start_, 9);
  range = render_.Get(&paragraph)
              ->GetCharRangeByPoint({200, 5},
                                    MarkdownRenderNode::CharRangeType::kChar);
  EXPECT_EQ(range.start_, 12);
}

TEST_F(MarkdownRenderScrollTest, ClipsSelectionAndPreservesRawBoundingRects) {
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeScrollText("abcdefghij"));
  paragraph.SetScrollX(true);
  Layout(&paragraph);
  render_.Get(&paragraph)->SetScrollXOffset(-20);

  auto rects = Rects(&paragraph, 0, 10);
  ASSERT_EQ(rects.size(), 1u);
  EXPECT_FLOAT_EQ(rects[0].GetLeft(), 10);
  EXPECT_FLOAT_EQ(rects[0].GetRight(), 50);
  EXPECT_TRUE(Rects(&paragraph, 0, 1).empty());
  rects = Rects(&paragraph, 0, 1, MarkdownRenderNode::RectType::kCharBounding);
  ASSERT_EQ(rects.size(), 1u);
  EXPECT_FLOAT_EQ(rects[0].GetLeft(), -10);
  EXPECT_FLOAT_EQ(rects[0].GetRight(), 0);
  rects = Rects(&paragraph, 0, 10, MarkdownRenderNode::RectType::kSelection,
                MarkdownRenderNode::RectCoordinate::kRelative);
  ASSERT_EQ(rects.size(), 1u);
  EXPECT_FLOAT_EQ(rects[0].GetLeft(), 20);
  EXPECT_FLOAT_EQ(rects[0].GetRight(), 60);

  render_.Get(&paragraph)->SetScrollXOffset(-25);
  rects = Rects(&paragraph, 2, 3);
  ASSERT_EQ(rects.size(), 1u);
  EXPECT_FLOAT_EQ(rects[0].GetLeft(), 10);
  EXPECT_FLOAT_EQ(rects[0].GetWidth(), 5);
}

TEST_F(MarkdownRenderScrollTest, EnclosesSelectionAcrossMovedAndScrolledNodes) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutParagraph first(context_.get(), MakeScrollText("abcdefghij"));
  MarkdownLayoutParagraph second(context_.get(), MakeScrollText("kl"));
  first.SetScrollX(true);
  root.AppendChild(&first);
  root.AppendChild(&second);
  Layout(&root);
  render_.Get(&first)->SetPosition({30, 0});
  render_.Get(&second)->SetPosition({-5, 25});
  ASSERT_TRUE(render_.Get(&first)->SetScrollXOffset(-20));

  auto* render = render_.Root();
  const auto rects = Rects(&root, 0, 12);
  ASSERT_EQ(rects.size(), 2u);
  EXPECT_EQ(
      render->GetSelectionClosedRectByCharPos(7, 19),
      RectF::MakeLTRB(5, rects.front().GetTop(), 80, rects.back().GetBottom()));
  EXPECT_TRUE(render->GetSelectionClosedRectByCharPos(7, 8).IsEmpty());
  EXPECT_TRUE(render->GetSelectionClosedRectByCharPos(17, 17).IsEmpty());
  auto* scroller = render_.Get(&first);
  const auto raw = scroller->GetSelectionClosedRectByCharPos(
      7, 8, MarkdownRenderNode::RectType::kCharBounding);
  EXPECT_FLOAT_EQ(raw.GetLeft(), 20);
  EXPECT_FLOAT_EQ(raw.GetWidth(), 10);
  const auto local = scroller->GetSelectionClosedRectByCharPos(
      7, 8, MarkdownRenderNode::RectType::kCharBounding,
      MarkdownRenderNode::RectCoordinate::kRelative);
  EXPECT_FLOAT_EQ(local.GetLeft(), 0);
  EXPECT_FLOAT_EQ(local.GetWidth(), raw.GetWidth());
}

TEST_F(MarkdownRenderScrollTest, ClipsHeightWithoutEnablingHorizontalScroll) {
  MarkdownLayoutParagraph paragraph(context_.get(), MakeScrollText("a"));
  paragraph.SetClipToBounds(true);

  const auto result = Layout(&paragraph, 40, 5);

  EXPECT_FALSE(paragraph.ScrollX());
  EXPECT_FLOAT_EQ(result.height, 5);
  EXPECT_GT(paragraph.GetContentRect().GetHeight(), 5);
  const auto rects = Rects(&paragraph, 0, 1);
  ASSERT_EQ(rects.size(), 1u);
  EXPECT_FLOAT_EQ(rects[0].GetTop(), 20);
  EXPECT_FLOAT_EQ(rects[0].GetBottom(), 25);
  Render(&paragraph);
  const auto& clip = canvas_.GetJson()[0][0];
  ASSERT_STREQ(clip["op"].GetString(), "clip");
  EXPECT_FLOAT_EQ(clip["rect"]["bottom"].GetFloat(), 5);
}

TEST_F(MarkdownRenderScrollTest, IntersectsNestedViewports) {
  MarkdownLayoutNode root(context_.get());
  root.SetClipToBounds(true);
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeScrollText("abcdefghij"));
  paragraph.SetScrollX(true);
  paragraph.SetMargins({15, 0, -15, 0});
  root.AppendChild(&paragraph);
  Layout(&root);
  render_.Get(&paragraph)->SetScrollXOffset(-20);

  const auto visible = render_.Get(&paragraph)->GetVisibleRect();
  EXPECT_FLOAT_EQ(visible.GetLeft(), 25);
  EXPECT_FLOAT_EQ(visible.GetRight(), 50);
  const auto rects = Rects(&root, 0, 10);
  ASSERT_EQ(rects.size(), 1u);
  EXPECT_FLOAT_EQ(rects[0].GetLeft(), 25);
  EXPECT_FLOAT_EQ(rects[0].GetRight(), 50);
  Render(&root);
  const auto& ops = canvas_.GetJson()[0];
  ASSERT_STREQ(ops[0]["op"].GetString(), "clip");
  bool found_inner_clip = false;
  for (const auto& op : ops.GetArray()) {
    if (std::string(op["op"].GetString()) == "clip" &&
        op["rect"]["left"].GetFloat() == 15) {
      EXPECT_FLOAT_EQ(op["rect"]["right"].GetFloat(), 55);
      found_inner_clip = true;
    }
  }
  EXPECT_TRUE(found_inner_clip);
}

TEST_F(MarkdownRenderScrollTest, QueriesScrollViewportByAbsoluteCharIndex) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutParagraph prefix(context_.get(), MakeScrollText("abc"));
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeScrollText("abcdefghij"));
  paragraph.SetScrollX(true);
  root.AppendChild(&prefix);
  root.AppendChild(&paragraph);
  Layout(&root);
  render_.Root()->SetPosition({100, 200});
  render_.Get(&prefix)->SetPosition({2, 1});
  render_.Get(&paragraph)->SetBounds(RectF::MakeLTWH(8, 16, 30, 8));
  ASSERT_TRUE(render_.Get(&paragraph)->SetScrollXOffset(-20));

  const auto unscrolled = render_.Root()->GetScrollViewportByCharPos(9);
  EXPECT_EQ(unscrolled.scroll_offset, (PointF{0, 0}));
  EXPECT_EQ(unscrolled.content_origin, (PointF{102, 201}));
  EXPECT_FALSE(unscrolled.viewport.has_value());

  for (const int32_t index : {10, 19}) {
    const auto info = render_.Root()->GetScrollViewportByCharPos(index);
    EXPECT_EQ(info.scroll_offset, (PointF{-20, 0}));
    EXPECT_EQ(info.content_origin, (PointF{88, 216}));
    ASSERT_TRUE(info.viewport.has_value());
    EXPECT_EQ(*info.viewport, RectF::MakeLTWH(108, 216, 30, 8));
  }
}

TEST_F(MarkdownRenderScrollTest, QueriesNestedScrollViewportFromSubtree) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutNode scroller(context_.get());
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeScrollText("abcdefghij"));
  root.SetScrollX(true);
  scroller.SetScrollX(true);
  paragraph.SetScrollX(true);
  scroller.AppendChild(&paragraph);
  root.AppendChild(&scroller);
  Layout(&root, 60);
  render_.Root()->SetBounds(RectF::MakeLTWH(100, 200, 60, 30));
  render_.Get(&scroller)->SetBounds(RectF::MakeLTWH(15, 4, 50, 20));
  render_.Get(&paragraph)->SetBounds(RectF::MakeLTWH(8, 3, 40, 12));
  ASSERT_TRUE(render_.Root()->SetScrollXOffset(-10));
  ASSERT_TRUE(render_.Get(&scroller)->SetScrollXOffset(-15));
  ASSERT_TRUE(render_.Get(&paragraph)->SetScrollXOffset(-20));

  for (const auto* node : {render_.Root(), render_.Get(&scroller)}) {
    const auto info = node->GetScrollViewportByCharPos(7);
    EXPECT_EQ(info.scroll_offset, (PointF{-45, 0}));
    EXPECT_EQ(info.content_origin, (PointF{78, 207}));
    ASSERT_TRUE(info.viewport.has_value());
    EXPECT_EQ(*info.viewport, RectF::MakeLTRB(105, 207, 138, 219));
  }

  render_.Get(&paragraph)->SetPosition({8, 40});
  const auto hidden = render_.Root()->GetScrollViewportByCharPos(7);
  EXPECT_EQ(hidden.scroll_offset, (PointF{-45, 0}));
  EXPECT_EQ(hidden.content_origin, (PointF{78, 244}));
  ASSERT_TRUE(hidden.viewport.has_value());
  EXPECT_TRUE(hidden.viewport->IsEmpty());
}

TEST_F(MarkdownRenderScrollTest,
       ChildRenderingClipsBeforeApplyingScrollOffset) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeScrollText("abcdefghij"));
  paragraph.SetScrollX(true);
  paragraph.SetMargins({5, 0, 0, 0});
  root.AppendChild(&paragraph);
  Layout(&root, 45);
  render_.Get(&paragraph)->SetScrollXOffset(-20);

  Render(&root);

  bool found_clip = false;
  bool found_text = false;
  for (const auto& op : canvas_.GetJson()[0].GetArray()) {
    const std::string type = op["op"].GetString();
    if (type == "clip") {
      EXPECT_FLOAT_EQ(op["rect"]["left"].GetFloat(), 5);
      EXPECT_FLOAT_EQ(op["rect"]["right"].GetFloat(), 45);
      found_clip = true;
    } else if (type == "glyphs") {
      EXPECT_TRUE(found_clip);
      EXPECT_FLOAT_EQ(op["origin"]["x"].GetFloat(), -15);
      found_text = true;
    }
  }
  EXPECT_TRUE(found_clip);
  EXPECT_TRUE(found_text);
}

TEST_F(MarkdownRenderScrollTest, TablesKeepIntrinsicColumnWidths) {
  MarkdownLayoutTable table(context_.get());
  MarkdownLayoutTableRow row(context_.get());
  MarkdownLayoutTableCell first_cell(context_.get());
  MarkdownLayoutTableCell second_cell(context_.get());
  MarkdownLayoutParagraph first(context_.get(), MakeScrollText("abcd"));
  MarkdownLayoutParagraph second(context_.get(), MakeScrollText("efgh"));
  first_cell.AppendChild(&first);
  second_cell.AppendChild(&second);
  row.AppendChild(&first_cell);
  row.AppendChild(&second_cell);
  table.AppendChild(&row);
  table.SetScrollX(true);

  const auto result = Layout(&table);

  EXPECT_FLOAT_EQ(result.width, 40);
  EXPECT_FLOAT_EQ(table.GetContentRect().GetWidth(), 80);
  EXPECT_EQ(first.GetLineCount(), 1);
  EXPECT_EQ(second.GetLineCount(), 1);
  render_.Get(&table)->SetScrollXOffset(-40);
  const auto range = render_.Get(&table)->GetCharRangeByPoint(
      {5, 5}, MarkdownRenderNode::CharRangeType::kChar);
  EXPECT_EQ(range.start_, 11);
  EXPECT_TRUE(Rects(&table, 0, 4).empty());
  const auto rects = Rects(&table, 4, 8);
  ASSERT_EQ(rects.size(), 1u);
  EXPECT_FLOAT_EQ(rects[0].GetLeft(), 10);
  EXPECT_FLOAT_EQ(rects[0].GetRight(), 50);
}

TEST_F(MarkdownRenderScrollTest, CellScrollUsesAssignedColumnAsViewport) {
  MarkdownLayoutTable table(context_.get());
  MarkdownLayoutTableRow row(context_.get());
  MarkdownLayoutTableCell first_cell(context_.get());
  MarkdownLayoutTableCell second_cell(context_.get());
  MarkdownLayoutParagraph first(context_.get(), MakeScrollText("abcdefghij"));
  MarkdownLayoutParagraph second(context_.get(), MakeScrollText("klmnopqrst"));
  first_cell.SetScrollX(true);
  first_cell.AppendChild(&first);
  second_cell.AppendChild(&second);
  row.AppendChild(&first_cell);
  row.AppendChild(&second_cell);
  table.AppendChild(&row);

  const auto result = Layout(&table);

  EXPECT_FLOAT_EQ(result.width, 40);
  EXPECT_FLOAT_EQ(first_cell.GetViewportRect().GetWidth(), 20);
  EXPECT_FLOAT_EQ(first_cell.GetContentRect().GetWidth(), 100);
  EXPECT_EQ(first.GetLineCount(), 1);
  EXPECT_GT(second.GetLineCount(), 1);
  render_.Get(&first_cell)->SetScrollXOffset(-80);
  const auto rects = Rects(&table, 8, 10);
  ASSERT_EQ(rects.size(), 1u);
  EXPECT_FLOAT_EQ(rects[0].GetLeft(), 10);
  EXPECT_FLOAT_EQ(rects[0].GetRight(), 30);
}

TEST_F(MarkdownRenderScrollTest, InlineDrawablesMoveWithContent) {
  auto text = MakeScrollText("ab");
  auto drawable = std::make_shared<ScrollDrawable>();
  tttext::Style style;
  style.SetTextSize(10);
  text->AddShapeRun(&style, drawable, false);
  text->AddTextRun(&style, "cd");
  MarkdownLayoutParagraph paragraph(context_.get(), std::move(text));
  paragraph.SetScrollX(true);
  Layout(&paragraph, 30);
  render_.Get(&paragraph)->SetScrollXOffset(-20);

  Render(&paragraph);

  bool found_drawable = false;
  for (const auto& op : canvas_.GetJson()[0].GetArray()) {
    if (std::string(op["op"].GetString()) == "rect" &&
        op["painter"]["fill_color"].GetUint() == 0xff123456) {
      EXPECT_FLOAT_EQ(op["rect"]["left"].GetFloat(), 0);
      EXPECT_FLOAT_EQ(op["rect"]["right"].GetFloat(), 10);
      found_drawable = true;
    }
  }
  EXPECT_TRUE(found_drawable);
  const auto rects =
      Rects(&paragraph, 2, 3, MarkdownRenderNode::RectType::kCharBounding);
  ASSERT_EQ(rects.size(), 1u);
  EXPECT_FLOAT_EQ(rects[0].GetLeft(), 10);
}

TEST_F(MarkdownRenderScrollTest, CustomTruncationDoesNotExpandParentViewport) {
  MarkdownLayoutNode root(context_.get());
  auto text = MakeScrollText("abc");
  text->GetParagraphStyle().SetEllipsis(std::make_shared<ScrollDrawable>());
  MarkdownLayoutParagraph paragraph(context_.get(), std::move(text));
  paragraph.SetTextOverflow(MarkdownTextOverflow::kEllipsis);
  paragraph.SetScrollX(true);
  MarkdownLayoutParagraph hidden(context_.get(), MakeScrollText("hidden"));
  root.AppendChild(&paragraph);
  root.AppendChild(&hidden);

  const auto result = Layout(&root, 20, 200, 1);

  EXPECT_TRUE(result.truncated);
  EXPECT_FLOAT_EQ(result.width, 20);
  EXPECT_FLOAT_EQ(paragraph.GetContentRect().GetWidth(), 40);
  EXPECT_FLOAT_EQ(paragraph.GetLayoutRect().GetWidth(), 20);
  EXPECT_FLOAT_EQ(render_.Get(&paragraph)->GetMinScrollXOffset(), -20);
  render_.Get(&paragraph)->SetScrollXOffset(-20);
  Render(&root);
  bool found_truncation = false;
  for (const auto& op : canvas_.GetJson()[0].GetArray()) {
    if (std::string(op["op"].GetString()) == "rect" &&
        op["painter"]["fill_color"].GetUint() == 0xff123456) {
      EXPECT_FLOAT_EQ(op["rect"]["left"].GetFloat(), 10);
      EXPECT_FLOAT_EQ(op["rect"]["right"].GetFloat(), 20);
      found_truncation = true;
    }
  }
  EXPECT_TRUE(found_truncation);
}

TEST_F(MarkdownRenderScrollTest,
       HiddenAncestorsHaveNoVisibleRectAfterRelayout) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutParagraph first(context_.get(), MakeScrollText("abcd"));
  MarkdownLayoutNode scroller(context_.get());
  MarkdownLayoutParagraph second(context_.get(), MakeScrollText("efghij"));
  scroller.SetScrollX(true);
  scroller.AppendChild(&second);
  root.AppendChild(&first);
  root.AppendChild(&scroller);
  Layout(&root, 20);
  ASSERT_FALSE(render_.Get(&second)->GetVisibleRect().IsEmpty());

  Layout(&root, 20, 200, 1);

  EXPECT_FALSE(scroller.HasLayout());
  EXPECT_EQ(render_.Root()->GetChildCount(), 1);
  EXPECT_EQ(render_.Root()->GetFirstChild()->GetNext(), nullptr);
  EXPECT_FALSE(render_.Get(&root)->GetVisibleRect().IsEmpty());
}

TEST_F(MarkdownRenderScrollTest, IndefiniteWidthDoesNotCreateScrollRange) {
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeScrollText("abcdefghij"));
  paragraph.SetScrollX(true);

  const auto result =
      Layout(&paragraph, 0, 200, 100, tttext::LayoutMode::kIndefinite);

  EXPECT_FLOAT_EQ(result.width, 100);
  EXPECT_FLOAT_EQ(paragraph.GetViewportRect().GetWidth(), 100);
  EXPECT_FLOAT_EQ(render_.Get(&paragraph)->GetMinScrollXOffset(), 0);
  EXPECT_FALSE(render_.Get(&paragraph)->SetScrollXOffset(-10));
}

}  // namespace
}  // namespace serval::markdown
