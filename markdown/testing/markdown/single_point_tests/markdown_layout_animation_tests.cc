// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_paragraph.h"

#include <algorithm>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/layout/markdown_layout_node_owner.h"
#include "markdown/layout/markdown_layout_table.h"
#include "markdown/render/markdown_render_node_owner.h"
#include "markdown/utils/markdown_platform.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_canvas.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"
#include "testing/markdown/mock_platform/mock_markdown_shaper.h"

namespace serval::markdown {
namespace {

std::unique_ptr<tttext::Paragraph> MakeAnimationText(const char* text) {
  auto paragraph = tttext::Paragraph::Create();
  tttext::Style style;
  style.SetTextSize(10);
  paragraph->AddTextRun(&style, text);
  return paragraph;
}

class AnimationParagraph : public MarkdownLayoutParagraph {
 public:
  using MarkdownLayoutParagraph::MarkdownLayoutParagraph;
  const tttext::TextLine* Line(uint32_t index) const {
    return layout_region_->GetLine(index);
  }
};

class FixedMetricsLine : public tttext::TextLine {
 public:
  FixedMetricsLine(tttext::Paragraph* paragraph, uint32_t start, uint32_t end,
                   float top)
      : paragraph_(paragraph), start_(start), end_(end) {
    line_top_ = top;
    max_ascent_ = 10;
    max_descent_ = 1;
    if (IsEmpty()) {
      top_extra_ = 2;
      bottom_extra_ = 3;
    }
  }
  bool IsEmpty() const override { return start_ == end_; }
  float GetLineLeft() const override { return 5; }
  float GetLineRight() const override { return IsEmpty() ? 5 : 25; }
  uint32_t GetStartCharPos() const override { return start_; }
  uint32_t GetEndCharPos() const override { return end_; }
  bool IsLastLineOfParagraph() const override { return IsEmpty(); }
  tttext::Paragraph* GetParagraph() const override { return paragraph_; }
  void UpdateXMax(float) override {}
  void ApplyAlignment() override {}
  void StripByEllipsis(const char32_t*) override {}
  void ModifyHorizontalAlignment(
      tttext::ParagraphHorizontalAlignment) override {}
  void GetBoundingRectByCharRange(float bounds[4], uint32_t,
                                  uint32_t) const override {
    ADD_FAILURE() << "Completed cursor must not query character bounds";
    std::fill(bounds, bounds + 4, 0);
  }
  void GetTightBoundingRectByCharRange(float bounds[4], uint32_t start,
                                       uint32_t end) const override {
    GetBoundingRectByCharRange(bounds, start, end);
  }
  uint32_t GetCharPosByCoordinateX(float) const override {
    ADD_FAILURE() << "Completed cursor must not hit-test a character";
    return 0;
  }

 private:
  tttext::Paragraph* paragraph_;
  uint32_t start_;
  uint32_t end_;
};

class TrailingEmptyLineRegion : public tttext::LayoutRegion {
 public:
  explicit TrailingEmptyLineRegion(tttext::Paragraph* paragraph)
      : LayoutRegion(100, 200) {
    line_lst_.push_back(std::make_unique<FixedMetricsLine>(paragraph, 0, 2, 0));
    line_lst_.push_back(
        std::make_unique<FixedMetricsLine>(paragraph, 2, 2, 11));
  }
};

class TrailingEmptyLineParagraph : public AnimationParagraph {
 public:
  using AnimationParagraph::AnimationParagraph;

 protected:
  LayoutResult OnLayout(LayoutParams) override {
    layout_region_ =
        std::make_shared<TrailingEmptyLineRegion>(paragraph_.get());
    return {.width = 25,
            .height = layout_region_->GetLine(1)->GetLineBottom(),
            .baseline = 10,
            .char_count = 2,
            .line_count = 2};
  }
};

class CountingAnimationParagraph : public AnimationParagraph {
 public:
  using AnimationParagraph::AnimationParagraph;
  mutable int query_count{0};
  mutable int32_t queried_char_pos{0};

 protected:
  TypewriterInfo OnCalculateTypewriterInfo(
      int32_t char_pos, const TypewriterCursorMetrics* cursor) const override {
    query_count++;
    queried_char_pos = char_pos;
    return MarkdownLayoutParagraph::OnCalculateTypewriterInfo(char_pos, cursor);
  }
};

class CountingLayoutNode : public MarkdownLayoutNode {
 public:
  using MarkdownLayoutNode::MarkdownLayoutNode;
  mutable int query_count{0};

 protected:
  TypewriterInfo OnCalculateTypewriterInfo(
      int32_t char_pos, const TypewriterCursorMetrics* cursor) const override {
    query_count++;
    return MarkdownLayoutNode::OnCalculateTypewriterInfo(char_pos, cursor);
  }
};

class FixedBidiShaper : public testing::MockMarkdownShaper {
 public:
  FixedBidiShaper(std::vector<uint32_t> order, std::vector<uint8_t> levels)
      : order_(std::move(order)), levels_(std::move(levels)) {}
  void ProcessBidirection(const char32_t*, uint32_t length,
                          tttext::WriteDirection, uint32_t* visual,
                          uint32_t* logical, uint8_t* levels) override {
    for (uint32_t index = 0; index < length; index++) {
      visual[index] = order_[index];
      logical[order_[index]] = index;
      levels[index] = levels_[index];
    }
  }

 private:
  std::vector<uint32_t> order_;
  std::vector<uint8_t> levels_;
};

class FixedBidiPlatform : public MarkdownPlatform {
 public:
  FixedBidiPlatform(std::vector<uint32_t> order, std::vector<uint8_t> levels)
      : layout_(std::make_unique<FixedBidiShaper>(std::move(order),
                                                  std::move(levels))) {}
  tttext::TextLayout* GetTextLayout() override { return &layout_; }

 private:
  tttext::TextLayout layout_;
};

class BoundsCursor : public MarkdownDrawable {
 public:
  void SetBounds(RectF value) override { bounds = value; }
  void Draw(tttext::ICanvasHelper*, float x, float y) override {
    draw_count++;
    position = {x, y};
  }
  int measure_count{0};
  int draw_count{0};
  RectF bounds;
  PointF position;

 protected:
  MeasureResult OnMeasure(MeasureSpec) override {
    measure_count++;
    return {.width_ = 2, .height_ = 6, .baseline_ = 4};
  }
};

template <typename T, typename = void>
struct HasLineEndQuery : std::false_type {};
template <typename T>
struct HasLineEndQuery<
    T, std::void_t<decltype(std::declval<const T&>().GetLineEndCharIndices(
           std::declval<std::vector<int32_t>*>()))>> : std::true_type {};
static_assert(HasLineEndQuery<MarkdownLayoutNode>::value);
static_assert(!HasLineEndQuery<MarkdownRenderNode>::value);

class MarkdownLayoutAnimationTest : public ::testing::Test {
 protected:
  void Layout(MarkdownLayoutNode* node, float width = 20,
              int32_t max_lines = 100) {
    node->Layout({.width = width,
                  .height = 200,
                  .height_mode = tttext::LayoutMode::kAtMost,
                  .max_lines = max_lines});
    node->Align({});
  }
  std::shared_ptr<MarkdownContext> context_ =
      testing::CreateTestMarkdownSharedContext();
};

TEST_F(MarkdownLayoutAnimationTest, CollectsLineEndsBeforeAlignment) {
  MarkdownLayoutNode root(context_.get());
  AnimationParagraph first(context_.get(), MakeAnimationText("abcd"));
  AnimationParagraph second(context_.get(), MakeAnimationText("ef"));
  root.AppendChild(&first);
  root.AppendChild(&second);
  root.Layout(
      {.width = 20, .height = 200, .height_mode = tttext::LayoutMode::kAtMost});

  std::vector<int32_t> ends;
  root.GetLineEndCharIndices(&ends);
  EXPECT_EQ(ends, (std::vector<int32_t>{2, 4, 6}));
  EXPECT_EQ(root.GetLineTexts(), (std::vector<std::string>{"ab", "cd", "ef"}));
  root.Align({.absolute_position = {100, 200}, .absolute_char_pos = 7});
  ends.clear();
  root.GetLineEndCharIndices(&ends);
  EXPECT_EQ(ends, (std::vector<int32_t>{9, 11, 13}));
}

TEST_F(MarkdownLayoutAnimationTest, MapsLineEndsIncludingEmptyLines) {
  MarkdownLayoutNode root(context_.get());
  TrailingEmptyLineParagraph first(context_.get(), MakeAnimationText("ab"));
  AnimationParagraph second(context_.get(), MakeAnimationText("cd"));
  first.SetShapeRunAltString(0, "\r\n甲乙");
  first.SetShapeRunAltString(1, " \r\n");
  root.AppendChild(&first);
  root.AppendChild(&second);
  Layout(&root, 100);
  root.Align({.absolute_char_pos = 7});

  EXPECT_EQ(root.GetLineTexts(), (std::vector<std::string>{"甲乙 ", "", "cd"}));
  EXPECT_EQ(root.GetCharIndexByLineIndex(-1), 7);
  EXPECT_EQ(root.GetCharIndexByLineIndex(0), 9);
  EXPECT_EQ(root.GetCharIndexByLineIndex(1), 9);
  EXPECT_EQ(root.GetCharIndexByLineIndex(2), 11);
  EXPECT_EQ(root.GetCharIndexByLineIndex(3), 11);
  EXPECT_EQ(root.GetLineIndexByCharIndex(-1), 0);
  EXPECT_EQ(root.GetLineIndexByCharIndex(7), 0);
  EXPECT_EQ(root.GetLineIndexByCharIndex(9), 0);
  EXPECT_EQ(root.GetLineIndexByCharIndex(10), 2);
  EXPECT_EQ(root.GetLineIndexByCharIndex(11), 3);
  EXPECT_EQ(root.GetLineIndexByCharIndex(12), 3);
  EXPECT_EQ(first.GetLineIndexByCharIndex(9), 2);
}

TEST_F(MarkdownLayoutAnimationTest, OmittedRowHasNoQueryableLines) {
  MarkdownLayoutTableRow row(context_.get());
  Layout(&row, 40, 0);
  row.Align({.absolute_char_pos = 7});
  EXPECT_TRUE(row.GetLineTexts().empty());
  EXPECT_EQ(row.GetCharIndexByLineIndex(0), 7);
  EXPECT_EQ(row.GetLineIndexByCharIndex(7), 0);
}

TEST_F(MarkdownLayoutAnimationTest, QueriesOnlyElementOnTargetPath) {
  MarkdownLayoutNode root(context_.get());
  CountingLayoutNode previous(context_.get()), target_group(context_.get());
  CountingLayoutNode empty(context_.get());
  CountingAnimationParagraph first(context_.get(), MakeAnimationText("abcd"));
  CountingAnimationParagraph target(context_.get(), MakeAnimationText("efgh"));
  CountingAnimationParagraph following(context_.get(), MakeAnimationText("ij"));
  previous.AppendChild(&first);
  target_group.AppendChild(&empty);
  target_group.AppendChild(&target);
  root.AppendChild(&previous);
  root.AppendChild(&target_group);
  root.AppendChild(&following);
  target_group.SetMargins({5, 7, 0, 0});
  target.SetPaddings({2, 3, 0, 0});
  Layout(&root, 100);
  root.Align({.absolute_position = {100, 200}, .absolute_char_pos = 11});
  const MarkdownLayoutNode::TypewriterCursorMetrics cursor{
      .size = {.width_ = 2, .height_ = 6, .baseline_ = 4}};

  const auto info = root.CalculateTypewriterInfo(5, &cursor);
  EXPECT_EQ(previous.query_count, 0);
  EXPECT_EQ(first.query_count, 0);
  EXPECT_EQ(empty.query_count, 0);
  EXPECT_EQ(target_group.query_count, 1);
  EXPECT_EQ(target.query_count, 1);
  EXPECT_EQ(following.query_count, 0);
  EXPECT_EQ(target.queried_char_pos, 16);
  ASSERT_TRUE(info.has_cursor);
  float bounds[4];
  target.Line(0)->GetCharBoundingRect(bounds, 1);
  EXPECT_FLOAT_EQ(info.cursor_position.x_,
                  target.GetAbsolutePosition().x_ - 100 + 2 + bounds[0]);
  EXPECT_FLOAT_EQ(info.cursor_position.y_,
                  target.GetAbsolutePosition().y_ - 200 + 3 +
                      target.Line(0)->GetLineBaseLine() - 4);
  EXPECT_FLOAT_EQ(info.cursor_bounds.GetLeft(), 2 + bounds[0]);
  EXPECT_FLOAT_EQ(
      info.max_height,
      target.GetAbsolutePosition().y_ - 200 + 3 +
          std::max(target.Line(0)->GetLineBottom(),
                   target.Line(0)->GetLineBaseLine() - cursor.size.baseline_ +
                       cursor.size.height_));

  const auto subtree = target_group.CalculateTypewriterInfo(1, &cursor);
  EXPECT_EQ(target.queried_char_pos, 16);
  EXPECT_FLOAT_EQ(subtree.cursor_position.x_, info.cursor_position.x_ - 5);
  EXPECT_FLOAT_EQ(
      subtree.cursor_position.y_,
      info.cursor_position.y_ - (target_group.GetAbsolutePosition().y_ - 200));
}

TEST_F(MarkdownLayoutAnimationTest, SelectsOnlyBoundaryOrCompletedElement) {
  MarkdownLayoutNode root(context_.get());
  CountingAnimationParagraph first(context_.get(), MakeAnimationText("ab"));
  CountingAnimationParagraph second(context_.get(), MakeAnimationText("cd"));
  CountingAnimationParagraph omitted(context_.get(), MakeAnimationText("ef"));
  root.AppendChild(&first);
  root.AppendChild(&second);
  root.AppendChild(&omitted);
  Layout(&root, 100, 2);
  root.Align({.absolute_position = {10, 20}, .absolute_char_pos = 7});
  ASSERT_FALSE(omitted.HasLayout());
  const MarkdownLayoutNode::TypewriterCursorMetrics cursor{
      .size = {.width_ = 2, .height_ = 6, .baseline_ = 4}};
  struct Case {
    int32_t step;
    bool cursor;
    int first_calls;
    int second_calls;
  };
  for (const auto& test :
       {Case{0, false, 0, 0}, Case{0, true, 1, 0}, Case{2, false, 1, 0},
        Case{2, true, 0, 1}, Case{4, true, 0, 1}, Case{100, true, 0, 1}}) {
    SCOPED_TRACE(test.step);
    SCOPED_TRACE(test.cursor);
    first.query_count = second.query_count = 0;
    const auto info = root.CalculateTypewriterInfo(
        test.step, test.cursor ? &cursor : nullptr);
    EXPECT_EQ(first.query_count, test.first_calls);
    EXPECT_EQ(second.query_count, test.second_calls);
    EXPECT_EQ(omitted.query_count, 0);
    EXPECT_EQ(info.has_cursor, test.cursor);
  }
}

TEST_F(MarkdownLayoutAnimationTest, ExcludesLinesOmittedByTruncation) {
  MarkdownLayoutNode root(context_.get());
  AnimationParagraph first(context_.get(), MakeAnimationText("abcd"));
  AnimationParagraph second(context_.get(), MakeAnimationText("ef"));
  root.AppendChild(&first);
  root.AppendChild(&second);
  Layout(&root, 20, 1);

  std::vector<int32_t> ends;
  root.GetLineEndCharIndices(&ends);
  EXPECT_EQ(ends, (std::vector<int32_t>{2}));
  EXPECT_EQ(root.GetLineTexts(), (std::vector<std::string>{"ab"}));
  EXPECT_EQ(root.GetCharIndexByLineIndex(2), 2);
  EXPECT_EQ(root.GetLineIndexByCharIndex(3), 1);
  EXPECT_FALSE(second.HasLayout());
  EXPECT_EQ(root.GetCharCount(), 2);
}

TEST_F(MarkdownLayoutAnimationTest,
       ComputesVisibleHeightAndCursorBeforeRender) {
  MarkdownLayoutNode root(context_.get());
  AnimationParagraph paragraph(context_.get(), MakeAnimationText("abcd"));
  paragraph.SetMargins({5, 7, 0, 0});
  paragraph.SetPaddings({2, 3, 0, 0});
  root.AppendChild(&paragraph);
  Layout(&root, 27);
  ASSERT_EQ(paragraph.GetLineCount(), 2);

  const auto hidden = root.CalculateTypewriterInfo(0);
  EXPECT_FLOAT_EQ(hidden.max_height, 0);
  const auto first = root.CalculateTypewriterInfo(1);
  EXPECT_FLOAT_EQ(first.max_height, 10 + paragraph.Line(0)->GetLineBottom());

  MarkdownLayoutNode::TypewriterCursorMetrics cursor{
      .size = {.width_ = 16, .height_ = 30, .baseline_ = 4}};
  const auto next_line = root.CalculateTypewriterInfo(2, &cursor);
  ASSERT_TRUE(next_line.has_cursor);
  EXPECT_FLOAT_EQ(next_line.cursor_position.x_, 7);
  EXPECT_FLOAT_EQ(next_line.cursor_position.y_,
                  10 + paragraph.Line(1)->GetLineBaseLine() - 4);
  EXPECT_FLOAT_EQ(
      next_line.max_height,
      next_line.cursor_position.y_ + next_line.cursor_bounds.GetHeight());
  EXPECT_FLOAT_EQ(first.max_height, 10 + paragraph.Line(0)->GetLineBottom());
  EXPECT_FLOAT_EQ(root.CalculateTypewriterInfo(100).max_height,
                  root.GetViewportRect().GetHeight());
}

TEST_F(MarkdownLayoutAnimationTest, AlignsToIndexedCharacterBaseline) {
  auto text = MakeAnimationText("a");
  tttext::Style large;
  large.SetTextSize(20);
  text->AddTextRun(&large, "b");
  AnimationParagraph paragraph(context_.get(), std::move(text));
  Layout(&paragraph, 100);
  const MarkdownLayoutNode::TypewriterCursorMetrics cursor{
      .size = {.width_ = 2, .height_ = 6, .baseline_ = 4}};
  const auto* line = paragraph.Line(0);
  for (int index : {0, 1}) {
    SCOPED_TRACE(index);
    float bounds[4];
    line->GetCharBoundingRect(bounds, index);
    const auto info = paragraph.CalculateTypewriterInfo(index, &cursor);
    ASSERT_TRUE(info.has_cursor);
    EXPECT_FLOAT_EQ(info.cursor_bounds.GetLeft(), bounds[0]);
    EXPECT_FLOAT_EQ(info.cursor_bounds.GetTop() + cursor.size.baseline_,
                    line->GetLineBaseLine());
    EXPECT_FLOAT_EQ(info.cursor_bounds.GetWidth(), 2);
    EXPECT_FLOAT_EQ(info.cursor_bounds.GetHeight(), 6);
  }
}

TEST_F(MarkdownLayoutAnimationTest, AlignsVerticallyToCharacterMetrics) {
  auto text = MakeAnimationText("a");
  tttext::Style large;
  large.SetTextSize(30);
  text->AddTextRun(&large, "B");
  tttext::Style small;
  small.SetTextSize(10);
  text->AddTextRun(&small, "c");
  AnimationParagraph paragraph(context_.get(), std::move(text));
  Layout(&paragraph, 100);
  const auto* line = paragraph.Line(0);
  for (int count : {0, 1, 2}) {
    SCOPED_TRACE(count);
    float bounds[4];
    line->GetCharBoundingRect(bounds, std::min(count, 2));
    if (count != 1) {
      ASSERT_GT(bounds[1], line->GetLineTop());
    }
    const std::vector<std::pair<MarkdownVerticalAlign, float>> cases = {
        {MarkdownVerticalAlign::kBaseline, line->GetLineBaseLine() - 4},
        {MarkdownVerticalAlign::kTop, bounds[1]},
        {MarkdownVerticalAlign::kCenter, bounds[1] + (bounds[3] - 6) / 2},
        {MarkdownVerticalAlign::kBottom, bounds[1] + bounds[3] - 6},
        {MarkdownVerticalAlign::kTextTop, bounds[1]},
        {MarkdownVerticalAlign::kTextBottom, bounds[1] + bounds[3] - 6},
        {MarkdownVerticalAlign::kLength, line->GetLineBaseLine() - 7}};
    for (const auto& [align, expected_y] : cases) {
      SCOPED_TRACE(static_cast<int>(align));
      const MarkdownLayoutNode::TypewriterCursorMetrics cursor{
          .size = {.width_ = 2, .height_ = 6, .baseline_ = 4},
          .vertical_align = align,
          .vertical_align_length = 3};
      const auto info = paragraph.CalculateTypewriterInfo(count, &cursor);
      EXPECT_FLOAT_EQ(info.cursor_bounds.GetTop(), expected_y);
    }
  }
}

TEST_F(MarkdownLayoutAnimationTest,
       PlacesCompletedRtlCursorLeftOfLastCharacter) {
  auto context =
      std::make_shared<MarkdownContext>(std::make_unique<FixedBidiPlatform>(
          std::vector<uint32_t>{2, 1, 0}, std::vector<uint8_t>{1, 1, 1}));
  auto text = MakeAnimationText("אבג");
  text->GetParagraphStyle().SetWriteDirection(tttext::WriteDirection::kRTL);
  AnimationParagraph paragraph(context.get(), std::move(text));
  Layout(&paragraph, 100);
  const MarkdownLayoutNode::TypewriterCursorMetrics cursor{
      .size = {.width_ = 2, .height_ = 6, .baseline_ = 4}};
  float bounds[4];
  paragraph.Line(0)->GetCharBoundingRect(bounds, 2);
  for (int count : {3, 100}) {
    SCOPED_TRACE(count);
    const auto info = paragraph.CalculateTypewriterInfo(count, &cursor);
    ASSERT_TRUE(info.has_cursor);
    EXPECT_FLOAT_EQ(info.cursor_bounds.GetRight(), bounds[0]);
    EXPECT_FLOAT_EQ(info.cursor_bounds.GetTop() + cursor.size.baseline_,
                    paragraph.Line(0)->GetLineBaseLine());
  }
}

TEST_F(MarkdownLayoutAnimationTest, UsesVisualEndInMixedLtrParagraph) {
  auto context =
      std::make_shared<MarkdownContext>(std::make_unique<FixedBidiPlatform>(
          std::vector<uint32_t>{0, 1, 3, 2}, std::vector<uint8_t>{0, 0, 1, 1}));
  auto text = MakeAnimationText("abאב");
  text->GetParagraphStyle().SetWriteDirection(tttext::WriteDirection::kLTR);
  AnimationParagraph paragraph(context.get(), std::move(text));
  Layout(&paragraph, 100);
  const MarkdownLayoutNode::TypewriterCursorMetrics cursor{
      .size = {.width_ = 2, .height_ = 6, .baseline_ = 4}};
  float visual_last[4], logical_last[4];
  paragraph.Line(0)->GetCharBoundingRect(visual_last, 2);
  paragraph.Line(0)->GetCharBoundingRect(logical_last, 3);
  ASSERT_GT(visual_last[0], logical_last[0]);
  const auto active = paragraph.CalculateTypewriterInfo(3, &cursor);
  EXPECT_FLOAT_EQ(active.cursor_bounds.GetLeft(), logical_last[0]);
  for (int count : {4, 100}) {
    SCOPED_TRACE(count);
    const auto complete = paragraph.CalculateTypewriterInfo(count, &cursor);
    EXPECT_FLOAT_EQ(complete.cursor_bounds.GetLeft(),
                    visual_last[0] + visual_last[2]);
  }
}

TEST_F(MarkdownLayoutAnimationTest, UsesVisualEndInMixedRtlParagraph) {
  auto context =
      std::make_shared<MarkdownContext>(std::make_unique<FixedBidiPlatform>(
          std::vector<uint32_t>{3, 2, 0, 1}, std::vector<uint8_t>{1, 1, 2, 2}));
  auto text = MakeAnimationText("אבab");
  text->GetParagraphStyle().SetWriteDirection(tttext::WriteDirection::kRTL);
  AnimationParagraph paragraph(context.get(), std::move(text));
  Layout(&paragraph, 100);
  const MarkdownLayoutNode::TypewriterCursorMetrics cursor{
      .size = {.width_ = 2, .height_ = 6, .baseline_ = 4}};
  float visual_last[4], logical_last[4];
  paragraph.Line(0)->GetCharBoundingRect(visual_last, 2);
  paragraph.Line(0)->GetCharBoundingRect(logical_last, 3);
  ASSERT_LT(visual_last[0], logical_last[0]);
  const auto active = paragraph.CalculateTypewriterInfo(3, &cursor);
  EXPECT_FLOAT_EQ(active.cursor_bounds.GetLeft(), logical_last[0]);
  for (int count : {4, 100}) {
    SCOPED_TRACE(count);
    const auto complete = paragraph.CalculateTypewriterInfo(count, &cursor);
    EXPECT_FLOAT_EQ(complete.cursor_bounds.GetRight(), visual_last[0]);
  }
}

TEST_F(MarkdownLayoutAnimationTest, CompletesAtLastLaidOutLine) {
  AnimationParagraph paragraph(context_.get(), MakeAnimationText("abcdef"));
  Layout(&paragraph, 20, 2);
  ASSERT_EQ(paragraph.GetCharCount(), 4);
  ASSERT_EQ(paragraph.GetLineCount(), 2);
  const MarkdownLayoutNode::TypewriterCursorMetrics cursor{
      .size = {.width_ = 2, .height_ = 6, .baseline_ = 4}};
  float bounds[4];
  paragraph.Line(1)->GetCharBoundingRect(bounds, 3);
  for (int count : {4, 100}) {
    SCOPED_TRACE(count);
    const auto info = paragraph.CalculateTypewriterInfo(count, &cursor);
    EXPECT_FLOAT_EQ(info.cursor_bounds.GetLeft(), bounds[0] + bounds[2]);
    EXPECT_FLOAT_EQ(info.cursor_bounds.GetTop() + cursor.size.baseline_,
                    paragraph.Line(1)->GetLineBaseLine());
  }
}

TEST_F(MarkdownLayoutAnimationTest, CompletesAtLastLineAfterNewline) {
  AnimationParagraph paragraph(context_.get(), MakeAnimationText("ab\n"));
  Layout(&paragraph, 100);
  const MarkdownLayoutNode::TypewriterCursorMetrics cursor{
      .size = {.width_ = 2, .height_ = 6, .baseline_ = 4}};
  const auto* line = paragraph.Line(paragraph.GetLineCount() - 1);
  const auto info =
      paragraph.CalculateTypewriterInfo(paragraph.GetCharCount(), &cursor);
  EXPECT_FLOAT_EQ(info.cursor_bounds.GetLeft(), line->GetLineRight());
  EXPECT_FLOAT_EQ(info.cursor_bounds.GetTop() + cursor.size.baseline_,
                  line->GetLineBaseLine());
}

TEST_F(MarkdownLayoutAnimationTest, AlignsCompletedCursorToLineMetrics) {
  auto text = MakeAnimationText("a");
  tttext::Style large;
  large.SetTextSize(30);
  text->AddTextRun(&large, "B");
  tttext::Style small;
  small.SetTextSize(10);
  text->AddTextRun(&small, "c");
  AnimationParagraph paragraph(context_.get(), std::move(text));
  Layout(&paragraph, 100);
  const auto* line = paragraph.Line(0);
  float last_char[4];
  line->GetCharBoundingRect(last_char, 2);
  ASSERT_GT(last_char[1], line->GetLineTop());
  const std::vector<std::pair<MarkdownVerticalAlign, float>> cases = {
      {MarkdownVerticalAlign::kBaseline, line->GetLineBaseLine() - 4},
      {MarkdownVerticalAlign::kTop, line->GetLineTop()},
      {MarkdownVerticalAlign::kCenter,
       (line->GetLineTop() + line->GetLineBottom() - 6) / 2},
      {MarkdownVerticalAlign::kBottom, line->GetLineBottom() - 6},
      {MarkdownVerticalAlign::kTextTop,
       line->GetLineBaseLine() - line->GetMaxAscent()},
      {MarkdownVerticalAlign::kTextBottom,
       line->GetLineBaseLine() + line->GetMaxDescent() - 6},
      {MarkdownVerticalAlign::kLength, line->GetLineBaseLine() - 7}};
  for (int count : {3, 100}) {
    SCOPED_TRACE(count);
    for (const auto& [align, expected_y] : cases) {
      SCOPED_TRACE(static_cast<int>(align));
      const MarkdownLayoutNode::TypewriterCursorMetrics cursor{
          .size = {.width_ = 2, .height_ = 6, .baseline_ = 4},
          .vertical_align = align,
          .vertical_align_length = 3};
      const auto info = paragraph.CalculateTypewriterInfo(count, &cursor);
      EXPECT_FLOAT_EQ(info.cursor_bounds.GetLeft(), line->GetLineRight());
      EXPECT_FLOAT_EQ(info.cursor_bounds.GetTop(), expected_y);
    }
  }
}

TEST_F(MarkdownLayoutAnimationTest,
       KeepsCursorOnEmptyLastLineWithoutCharQueries) {
  for (auto direction :
       {tttext::WriteDirection::kLTR, tttext::WriteDirection::kRTL}) {
    SCOPED_TRACE(static_cast<int>(direction));
    auto text = MakeAnimationText("ab");
    text->GetParagraphStyle().SetWriteDirection(direction);
    TrailingEmptyLineParagraph paragraph(context_.get(), std::move(text));
    Layout(&paragraph, 100);
    paragraph.Align({.absolute_position = {10, 20}, .absolute_char_pos = 7});
    const auto* line = paragraph.Line(1);
    ASSERT_EQ(line->GetCharCount(), 0);
    ASSERT_TRUE(line->IsEmpty());
    const std::vector<std::pair<MarkdownVerticalAlign, float>> cases = {
        {MarkdownVerticalAlign::kBaseline, line->GetLineBaseLine() - 4},
        {MarkdownVerticalAlign::kTop, line->GetLineTop()},
        {MarkdownVerticalAlign::kCenter,
         (line->GetLineTop() + line->GetLineBottom() - 6) / 2},
        {MarkdownVerticalAlign::kBottom, line->GetLineBottom() - 6},
        {MarkdownVerticalAlign::kTextTop,
         line->GetLineBaseLine() - line->GetMaxAscent()},
        {MarkdownVerticalAlign::kTextBottom,
         line->GetLineBaseLine() + line->GetMaxDescent() - 6},
        {MarkdownVerticalAlign::kLength, line->GetLineBaseLine() - 7}};
    for (int count : {2, 100}) {
      SCOPED_TRACE(count);
      for (const auto& [align, expected_y] : cases) {
        SCOPED_TRACE(static_cast<int>(align));
        const MarkdownLayoutNode::TypewriterCursorMetrics cursor{
            .size = {.width_ = 2, .height_ = 6, .baseline_ = 4},
            .vertical_align = align,
            .vertical_align_length = 3};
        const auto info = paragraph.CalculateTypewriterInfo(count, &cursor);
        ASSERT_TRUE(info.has_cursor);
        EXPECT_FLOAT_EQ(info.cursor_bounds.GetLeft(),
                        direction == tttext::WriteDirection::kRTL
                            ? line->GetLineLeft() - 2
                            : line->GetLineRight());
        EXPECT_FLOAT_EQ(info.cursor_bounds.GetTop(), expected_y);
        EXPECT_FLOAT_EQ(info.max_height,
                        std::max(paragraph.GetViewportRect().GetHeight(),
                                 expected_y + cursor.size.height_));
      }
      const auto no_cursor = paragraph.CalculateTypewriterInfo(count);
      EXPECT_FALSE(no_cursor.has_cursor);
      EXPECT_FLOAT_EQ(no_cursor.max_height,
                      paragraph.GetViewportRect().GetHeight());
    }
  }
}

TEST_F(MarkdownLayoutAnimationTest, UsesTableRowsForLineEndsAndVisibleHeight) {
  MarkdownLayoutTable table(context_.get());
  MarkdownLayoutTableRow first(context_.get()), second(context_.get());
  MarkdownLayoutTableCell cells[] = {MarkdownLayoutTableCell(context_.get()),
                                     MarkdownLayoutTableCell(context_.get()),
                                     MarkdownLayoutTableCell(context_.get())};
  AnimationParagraph short_text(context_.get(), MakeAnimationText("a"));
  AnimationParagraph tall_text(context_.get(), MakeAnimationText("bcdef"));
  AnimationParagraph next_text(context_.get(), MakeAnimationText("gh"));
  cells[0].AppendChild(&short_text);
  cells[1].AppendChild(&tall_text);
  cells[2].AppendChild(&next_text);
  first.AppendChild(&cells[0]);
  first.AppendChild(&cells[1]);
  second.AppendChild(&cells[2]);
  table.AppendChild(&first);
  table.AppendChild(&second);
  Layout(&table, 40);
  ASSERT_GT(tall_text.GetLineCount(), 1);

  std::vector<int32_t> ends;
  table.GetLineEndCharIndices(&ends);
  EXPECT_EQ(ends, (std::vector<int32_t>{6, 8}));
  EXPECT_EQ(table.GetLineTexts(), (std::vector<std::string>{"a bcdef", "gh"}));
  EXPECT_EQ(table.GetCharIndexByLineIndex(0), 6);
  EXPECT_EQ(table.GetLineIndexByCharIndex(6), 0);
  EXPECT_EQ(table.GetLineIndexByCharIndex(7), 1);
  const auto partial = table.CalculateTypewriterInfo(1);
  EXPECT_FLOAT_EQ(partial.max_height, first.GetLayoutRect().GetBottom());
  EXPECT_FALSE(partial.has_cursor);
  const auto boundary = table.CalculateTypewriterInfo(6);
  EXPECT_FLOAT_EQ(boundary.max_height, first.GetLayoutRect().GetBottom());
  MarkdownLayoutNode::TypewriterCursorMetrics cursor{
      .size = {.width_ = 2, .height_ = 6, .baseline_ = 4}};
  const auto with_cursor = table.CalculateTypewriterInfo(6, &cursor);
  EXPECT_TRUE(with_cursor.has_cursor);
  const float cursor_bottom = second.GetLayoutRect().GetTop() +
                              cells[2].GetLayoutRect().GetTop() +
                              next_text.GetLayoutRect().GetTop() +
                              next_text.Line(0)->GetLineBaseLine() -
                              cursor.size.baseline_ + cursor.size.height_;
  EXPECT_FLOAT_EQ(with_cursor.max_height,
                  std::max(second.GetLayoutRect().GetBottom(), cursor_bottom));
}

TEST_F(MarkdownLayoutAnimationTest,
       SnapshotSurvivesLayoutOwnerAndDoesNotMeasure) {
  MarkdownLayoutNodeOwner layout_owner;
  auto* paragraph = layout_owner.CreateNode<AnimationParagraph>(
      context_.get(), MakeAnimationText("abcd"));
  paragraph->SetScrollX(true);
  Layout(paragraph);
  BoundsCursor cursor;
  const MarkdownLayoutNode::TypewriterCursorMetrics metrics{
      .size = cursor.Measure({})};
  const auto first = paragraph->CalculateTypewriterInfo(1, &metrics);
  const auto next = paragraph->CalculateTypewriterInfo(2, &metrics);
  MarkdownRenderNodeOwner render_owner;
  auto* render = paragraph->TakeRenderTree(&render_owner);
  layout_owner.Clear();

  render->SetPosition({10, 20});
  render->SetScrollXOffset(-10);
  testing::MockMarkdownResourceLoader loader;
  testing::MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  render->Render({.canvas = &canvas,
                  .max_char_count = 1,
                  .cursor = &cursor,
                  .cursor_bounds = first.cursor_bounds});
  EXPECT_EQ(cursor.measure_count, 1);
  EXPECT_EQ(cursor.draw_count, 1);
  EXPECT_FLOAT_EQ(cursor.position.x_, 0);
  EXPECT_FLOAT_EQ(cursor.bounds.GetLeft(), 10);
  EXPECT_FLOAT_EQ(cursor.bounds.GetTop(), 26);
  render->Render({.canvas = &canvas,
                  .max_char_count = 2,
                  .cursor = &cursor,
                  .cursor_bounds = next.cursor_bounds});
  EXPECT_EQ(cursor.measure_count, 1);
  EXPECT_EQ(cursor.draw_count, 2);
  EXPECT_FLOAT_EQ(cursor.bounds.GetLeft(), 20);
  EXPECT_FLOAT_EQ(first.cursor_bounds.GetLeft(), 10);
  canvas.EndPaint();
}

TEST_F(MarkdownLayoutAnimationTest, HidesCursorUsingLayoutFrame) {
  AnimationParagraph paragraph(context_.get(), MakeAnimationText("ab"));
  Layout(&paragraph);
  BoundsCursor cursor;
  const MarkdownLayoutNode::TypewriterCursorMetrics metrics{
      .size = cursor.Measure({})};
  const auto visible = paragraph.CalculateTypewriterInfo(1, &metrics);
  const auto hidden = paragraph.CalculateTypewriterInfo(0);
  MarkdownRenderNodeOwner owner;
  auto* render = paragraph.TakeRenderTree(&owner);
  testing::MockMarkdownResourceLoader loader;
  testing::MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  render->Render({.canvas = &canvas,
                  .max_char_count = 1,
                  .cursor = &cursor,
                  .cursor_bounds = visible.cursor_bounds});
  ASSERT_FALSE(cursor.bounds.IsEmpty());
  render->Render({.canvas = &canvas,
                  .max_char_count = 0,
                  .cursor = &cursor,
                  .cursor_bounds = hidden.cursor_bounds});
  EXPECT_TRUE(cursor.bounds.IsEmpty());
  EXPECT_EQ(cursor.draw_count, 1);
  EXPECT_EQ(cursor.measure_count, 1);
  canvas.EndPaint();
}

TEST_F(MarkdownLayoutAnimationTest, DrawsCursorAtRootWithoutParagraph) {
  MarkdownRenderNodeOwner owner;
  auto* root = owner.CreateNode();
  root->SetBounds(RectF::MakeLTWH(10, 20, 40, 20));
  BoundsCursor cursor;
  cursor.Measure({});
  testing::MockMarkdownResourceLoader loader;
  testing::MockMarkdownCanvas canvas(&loader);
  canvas.StartPaint();
  root->Render({.canvas = &canvas,
                .max_char_count = 0,
                .cursor = &cursor,
                .cursor_bounds = RectF::MakeLTWH(3, 4, 2, 6)});
  EXPECT_EQ(cursor.draw_count, 1);
  EXPECT_EQ(cursor.measure_count, 1);
  EXPECT_FLOAT_EQ(cursor.position.x_, 3);
  EXPECT_FLOAT_EQ(cursor.position.y_, 4);
  EXPECT_EQ(cursor.bounds, RectF::MakeLTWH(13, 24, 2, 6));
  canvas.EndPaint();
}

}  // namespace
}  // namespace serval::markdown
