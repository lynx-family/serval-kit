// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_paragraph.h"

#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/layout/markdown_layout_table.h"
#include "markdown/render/markdown_render_node.h"
#include "testing/markdown/markdown_render_test_utils.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_canvas.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"

namespace serval::markdown {
namespace {

std::unique_ptr<tttext::Paragraph> MakeText(const char* content) {
  auto paragraph = tttext::Paragraph::Create();
  tttext::Style style;
  style.SetTextSize(10);
  paragraph->AddTextRun(&style, content);
  return paragraph;
}

class TypewriterCursor : public MarkdownDrawable {
 public:
  explicit TypewriterCursor(float width = 2) : width_(width) {}

  void SetBounds(RectF bounds) override {
    bounds_update_count++;
    last_bounds = bounds;
  }

  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override {
    draw_count++;
    auto painter = canvas->CreatePainter();
    canvas->DrawRect(x, y, x + GetAdvance(), y + GetDescent() - GetAscent(),
                     painter.get());
  }

  int draw_count{0};
  int bounds_update_count{0};
  RectF last_bounds;

 protected:
  MeasureResult OnMeasure(MeasureSpec) override {
    return {.width_ = width_, .height_ = 6, .baseline_ = 4};
  }

 private:
  float width_;
};

class MarkdownRenderTypewriterTest : public ::testing::Test {
 protected:
  MarkdownLayoutNode::LayoutResult Layout(MarkdownLayoutNode* node,
                                          float width = 200) {
    render_.Reset();
    auto result = node->Layout({.width = width,
                                .height = 200,
                                .height_mode = tttext::LayoutMode::kAtMost});
    render_.Take(node, {});
    return result;
  }

  std::string Render(MarkdownLayoutNode* node, int32_t char_count,
                     MarkdownDrawable* cursor = nullptr) {
    MarkdownLayoutNode::TypewriterCursorMetrics metrics;
    if (cursor != nullptr) {
      metrics.size = cursor->Measure({});
      metrics.vertical_align = cursor->GetVerticalAlign();
      metrics.vertical_align_length = cursor->GetVerticalAlignLength();
    }
    const auto info = node->CalculateTypewriterInfo(
        char_count, cursor != nullptr ? &metrics : nullptr);
    canvas_.StartPaint();
    render_.Get(node)->Render({.canvas = &canvas_,
                               .max_char_count = char_count,
                               .cursor = cursor,
                               .cursor_bounds = info.cursor_bounds});
    canvas_.EndPaint();
    std::string text;
    for (const auto& batch : canvas_.GetJson().GetArray()) {
      for (const auto& op : batch.GetArray()) {
        if (std::string(op["op"].GetString()) == "glyphs") {
          text += op["text"].GetString();
        }
      }
    }
    return text;
  }

  const rapidjson::Value& LastRect() const {
    const auto& batch = canvas_.GetJson()[0];
    return batch[batch.Size() - 1]["rect"];
  }

  testing::RenderTreeForTest render_;
  std::shared_ptr<MarkdownContext> context_ =
      testing::CreateTestMarkdownSharedContext();
  testing::MockMarkdownResourceLoader loader_;
  testing::MockMarkdownCanvas canvas_{&loader_};
};

TEST_F(MarkdownRenderTypewriterTest, RevealsUnicodeCharactersAcrossFrames) {
  MarkdownLayoutParagraph paragraph(context_.get(), MakeText("你好abc"));
  Layout(&paragraph);
  const std::vector<std::string> frames = {"",      "你",     "你好",
                                           "你好a", "你好ab", "你好abc"};
  for (int32_t count = 0; count < frames.size(); count++) {
    SCOPED_TRACE(count);
    EXPECT_EQ(Render(&paragraph, count), frames[count]);
  }
  EXPECT_EQ(Render(&paragraph, 20), "你好abc");
  EXPECT_EQ(Render(&paragraph, 1), "你");
}

TEST_F(MarkdownRenderTypewriterTest, SpendsBudgetAcrossLinesAndParagraphs) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutParagraph first(context_.get(), MakeText("abcd"));
  MarkdownLayoutParagraph second(context_.get(), MakeText("XYZ"));
  root.AppendChild(&first);
  root.AppendChild(&second);
  Layout(&root, 20);
  ASSERT_GT(first.GetLineCount(), 1);
  const std::string content = "abcdXYZ";
  for (int32_t count = 0; count <= content.size(); count++) {
    SCOPED_TRACE(count);
    EXPECT_EQ(Render(&root, count), content.substr(0, count));
  }
}

TEST_F(MarkdownRenderTypewriterTest,
       RevealsNextParagraphDecorationsAtClosedBoundary) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutNode group(context_.get());
  MarkdownLayoutParagraph paragraphs[] = {
      MarkdownLayoutParagraph(context_.get(), MakeText("ab")),
      MarkdownLayoutParagraph(context_.get(), MakeText("cd")),
      MarkdownLayoutParagraph(context_.get(), MakeText("ef"))};
  group.AppendChild(&paragraphs[0]);
  group.AppendChild(&paragraphs[1]);
  root.AppendChild(&group);
  root.AppendChild(&paragraphs[2]);
  Layout(&root);
  for (int i = 0; i < 3; i++) {
    auto* node = render_.Get(&paragraphs[i]);
    node->SetBackground({static_cast<int32_t>(0xff123450u + i), nullptr});
    BorderSide border{};
    border.type_ = MarkdownBorderType::kSolid;
    border.width_ = 1;
    border.color_ = static_cast<int32_t>(0xff123460u + i);
    node->SetBorders({border, {}, {}, {}});
  }
  struct Frame {
    int32_t count;
    const char* text;
    int decoration_count;
  };
  const Frame frames[] = {
      {-1, "", 0},       {0, "", 1},
      {1, "a", 1},       {2, "ab", 2},
      {3, "abc", 2},     {4, "abcd", 3},
      {5, "abcde", 3},   {6, "abcdef", 3},
      {20, "abcdef", 3}, {std::numeric_limits<int32_t>::max(), "abcdef", 3}};
  TypewriterCursor cursor;
  MarkdownDrawable* cursors[] = {nullptr, &cursor};
  for (auto* active_cursor : cursors) {
    SCOPED_TRACE(active_cursor != nullptr);
    for (const auto& frame : frames) {
      SCOPED_TRACE(frame.count);
      EXPECT_EQ(Render(&root, frame.count, active_cursor), frame.text);
      int backgrounds[3]{};
      int borders[3]{};
      for (const auto& batch : canvas_.GetJson().GetArray()) {
        for (const auto& op : batch.GetArray()) {
          const std::string type = op["op"].GetString();
          for (int i = 0; i < 3; i++) {
            if (type == "rect" &&
                op["painter"]["fill_color"].GetUint() == 0xff123450u + i) {
              backgrounds[i]++;
            } else if (type == "line" &&
                       op["painter"]["stroke_color"].GetUint() ==
                           0xff123460u + i) {
              borders[i]++;
            }
          }
        }
      }
      for (int i = 0; i < 3; i++) {
        EXPECT_EQ(backgrounds[i], i < frame.decoration_count ? 1 : 0);
        EXPECT_EQ(borders[i], i < frame.decoration_count ? 1 : 0);
      }
    }
  }
}

TEST_F(MarkdownRenderTypewriterTest, DrawsOneCursorThroughNestedParagraphs) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutNode group(context_.get());
  MarkdownLayoutParagraph first(context_.get(), MakeText("ab"));
  MarkdownLayoutParagraph second(context_.get(), MakeText("cd"));
  first.SetMargins({7, 5, 0, 0});
  first.SetPaddings({2, 3, 0, 0});
  group.AppendChild(&first);
  group.AppendChild(&second);
  root.AppendChild(&group);
  Layout(&root);
  TypewriterCursor cursor;
  for (int32_t count = 0; count <= 4; count++) {
    SCOPED_TRACE(count);
    cursor.draw_count = 0;
    EXPECT_EQ(Render(&root, count, &cursor),
              std::string("abcd").substr(0, count));
    ASSERT_EQ(cursor.draw_count, 1);
    if (count < 2) {
      EXPECT_FLOAT_EQ(LastRect()["left"].GetFloat(), 9 + count * 10);
      EXPECT_FLOAT_EQ(LastRect()["top"].GetFloat(), 14);
    } else {
      EXPECT_FLOAT_EQ(LastRect()["left"].GetFloat(), (count - 2) * 10);
      EXPECT_FLOAT_EQ(LastRect()["top"].GetFloat(),
                      second.GetLayoutRect().GetTop() + 6);
    }
  }
  cursor.draw_count = 0;
  EXPECT_EQ(Render(&root, 20, &cursor), "abcd");
  ASSERT_EQ(cursor.draw_count, 1);
  EXPECT_FLOAT_EQ(LastRect()["left"].GetFloat(), 20);
  EXPECT_FLOAT_EQ(LastRect()["top"].GetFloat(),
                  second.GetLayoutRect().GetTop() + 6);
}

TEST_F(MarkdownRenderTypewriterTest, UpdatesCursorBoundsOncePerFrame) {
  MarkdownLayoutParagraph paragraph(context_.get(), MakeText("abcd"));
  Layout(&paragraph);
  TypewriterCursor cursor;
  int expected_updates = 0;
  for (int count : {0, 1, 4, 20}) {
    SCOPED_TRACE(count);
    EXPECT_EQ(Render(&paragraph, count, &cursor),
              std::string("abcd").substr(0, count));
    EXPECT_EQ(cursor.bounds_update_count, ++expected_updates);
    EXPECT_FALSE(cursor.last_bounds.IsEmpty());
  }
  EXPECT_EQ(cursor.draw_count, 4);

  canvas_.StartPaint();
  render_.Root()->Render(
      {.canvas = &canvas_, .max_char_count = 1, .cursor = &cursor});
  canvas_.EndPaint();
  EXPECT_EQ(cursor.bounds_update_count, ++expected_updates);
  EXPECT_TRUE(cursor.last_bounds.IsEmpty());
  EXPECT_EQ(cursor.draw_count, 4);

  EXPECT_EQ(Render(&paragraph, 1, &cursor), "a");
  EXPECT_EQ(cursor.bounds_update_count, ++expected_updates);
  EXPECT_FALSE(cursor.last_bounds.IsEmpty());
  EXPECT_EQ(cursor.draw_count, 5);

  EXPECT_EQ(Render(&paragraph, -1, &cursor), "");
  EXPECT_EQ(cursor.bounds_update_count, ++expected_updates);
  EXPECT_TRUE(cursor.last_bounds.IsEmpty());
  EXPECT_EQ(cursor.draw_count, 5);
}

TEST_F(MarkdownRenderTypewriterTest, DrawsRootCursorWithMovedScrolledChild) {
  MarkdownLayoutNode root(context_.get()), group(context_.get());
  MarkdownLayoutParagraph paragraph(context_.get(), MakeText("abcdefgh"));
  group.SetScrollX(true);
  group.SetMargins({7, 5, 0, 0});
  group.AppendChild(&paragraph);
  root.AppendChild(&group);
  Layout(&root, 60);
  auto* render_group = render_.Get(&group);
  render_.Root()->SetPosition({100, 200});
  render_group->SetPosition({12, 8});
  render_group->SetScrollXOffset(-20);

  TypewriterCursor cursor;
  EXPECT_EQ(Render(&root, 3, &cursor), "abc");
  EXPECT_EQ(cursor.draw_count, 1);
  EXPECT_EQ(cursor.bounds_update_count, 1);
  EXPECT_FLOAT_EQ(LastRect()["left"].GetFloat(), 22);
  EXPECT_FLOAT_EQ(LastRect()["top"].GetFloat(), 14);
  EXPECT_FLOAT_EQ(cursor.last_bounds.GetLeft(), 122);
  EXPECT_FLOAT_EQ(cursor.last_bounds.GetTop(), 214);
  const auto& batch = canvas_.GetJson()[0];
  const auto& clip = batch[batch.Size() - 2];
  ASSERT_STREQ(clip["op"].GetString(), "clip");
  EXPECT_FLOAT_EQ(clip["rect"]["left"].GetFloat(), 12);
  EXPECT_FLOAT_EQ(clip["rect"]["top"].GetFloat(), 8);
  EXPECT_FLOAT_EQ(clip["rect"]["right"].GetFloat(),
                  12 + render_group->GetViewportRect().GetWidth());

  cursor.draw_count = 0;
  EXPECT_EQ(Render(&root, 1, &cursor), "a");
  EXPECT_EQ(cursor.draw_count, 0);
  EXPECT_EQ(cursor.bounds_update_count, 2);
  EXPECT_TRUE(cursor.last_bounds.IsEmpty());

  EXPECT_EQ(Render(&root, 3, &cursor), "abc");
  EXPECT_EQ(cursor.draw_count, 1);
  EXPECT_EQ(cursor.bounds_update_count, 3);
  EXPECT_FALSE(cursor.last_bounds.IsEmpty());
}

TEST_F(MarkdownRenderTypewriterTest, PositionsCursorAtNextLineCharacter) {
  MarkdownLayoutParagraph paragraph(context_.get(), MakeText("abcd"));
  paragraph.SetPaddings({2, 3, 2, 0});
  Layout(&paragraph, 24);
  TypewriterCursor cursor;
  EXPECT_EQ(Render(&paragraph, 2, &cursor), "ab");
  ASSERT_EQ(cursor.draw_count, 1);
  std::vector<RectF> rects;
  render_.Get(&paragraph)
      ->GetSelectionRectByCharPos(
          &rects, 2, 3, MarkdownRenderNode::RectType::kCharBounding,
          MarkdownRenderNode::RectCoordinate::kAbsolute);
  ASSERT_EQ(rects.size(), 1u);
  EXPECT_FLOAT_EQ(LastRect()["left"].GetFloat(), rects[0].GetLeft());
  EXPECT_FLOAT_EQ(LastRect()["top"].GetFloat(), rects[0].GetTop() + 6);
}

TEST_F(MarkdownRenderTypewriterTest, KeepsWideCursorAtNextCharacter) {
  MarkdownLayoutParagraph paragraph(context_.get(), MakeText("ab"));
  Layout(&paragraph, 20);
  TypewriterCursor cursor(16);
  EXPECT_EQ(Render(&paragraph, 1, &cursor), "a");
  ASSERT_EQ(cursor.draw_count, 1);
  EXPECT_FLOAT_EQ(LastRect()["left"].GetFloat(), 10);
  EXPECT_FLOAT_EQ(LastRect()["top"].GetFloat(), 6);
}

TEST_F(MarkdownRenderTypewriterTest, KeepsCompletedCursorAfterLastCharacter) {
  MarkdownLayoutParagraph paragraph(context_.get(), MakeText("ab"));
  Layout(&paragraph, 20);
  TypewriterCursor cursor;
  for (int count : {2, 20}) {
    SCOPED_TRACE(count);
    cursor.draw_count = 0;
    EXPECT_EQ(Render(&paragraph, count, &cursor), "ab");
    ASSERT_EQ(cursor.draw_count, 1);
    EXPECT_FLOAT_EQ(LastRect()["left"].GetFloat(), 20);
    EXPECT_FLOAT_EQ(LastRect()["top"].GetFloat(), 6);
  }
}

TEST_F(MarkdownRenderTypewriterTest, RevealsTableRowsThroughNextCharacter) {
  MarkdownLayoutTable table(context_.get());
  table.SetPaddings({0, 0, 0, 3});
  MarkdownLayoutTableRow rows[] = {MarkdownLayoutTableRow(context_.get()),
                                   MarkdownLayoutTableRow(context_.get()),
                                   MarkdownLayoutTableRow(context_.get())};
  MarkdownLayoutTableCell cells[] = {MarkdownLayoutTableCell(context_.get()),
                                     MarkdownLayoutTableCell(context_.get()),
                                     MarkdownLayoutTableCell(context_.get())};
  MarkdownLayoutParagraph paragraphs[] = {
      MarkdownLayoutParagraph(context_.get(), MakeText("abcde")),
      MarkdownLayoutParagraph(context_.get(), MakeText("fghij")),
      MarkdownLayoutParagraph(context_.get(), MakeText("klmno"))};
  for (int i = 0; i < 3; i++) {
    cells[i].AppendChild(&paragraphs[i]);
    rows[i].AppendChild(&cells[i]);
    table.AppendChild(&rows[i]);
  }
  Layout(&table);
  render_.Take(&table, {.absolute_char_pos = 7});
  for (int count : {0, 1, 4, 5, 6, 9, 10, 11, 14, 15, 20,
                    std::numeric_limits<int32_t>::max()}) {
    SCOPED_TRACE(count);
    EXPECT_EQ(Render(&table, count),
              std::string("abcdefghijklmno").substr(0, count));
    const auto& clip = canvas_.GetJson()[0][0];
    ASSERT_STREQ(clip["op"].GetString(), "clip");
    int last_row = count < 5 ? 0 : (count < 10 ? 1 : 2);
    EXPECT_FLOAT_EQ(clip["rect"]["bottom"].GetFloat(),
                    rows[last_row].GetLayoutRect().GetBottom() + 3);
  }
  TypewriterCursor cursor;
  for (int count : {0, 5, 10, 15, 20}) {
    SCOPED_TRACE(count);
    cursor.draw_count = 0;
    EXPECT_EQ(Render(&table, count, &cursor),
              std::string("abcdefghijklmno").substr(0, count));
    ASSERT_EQ(cursor.draw_count, 1);
    const auto& clip = canvas_.GetJson()[0][0];
    ASSERT_STREQ(clip["op"].GetString(), "clip");
    int last_row = count < 5 ? 0 : (count < 10 ? 1 : 2);
    EXPECT_FLOAT_EQ(clip["rect"]["bottom"].GetFloat(),
                    rows[last_row].GetLayoutRect().GetBottom() + 3);
    EXPECT_FLOAT_EQ(LastRect()["left"].GetFloat(), count < 15 ? 0 : 50);
    EXPECT_FLOAT_EQ(LastRect()["top"].GetFloat(),
                    rows[last_row].GetLayoutRect().GetTop() + 6);
  }

  auto* first_row = render_.Get(&rows[0]);
  first_row->SetPosition({0, 4});
  EXPECT_EQ(Render(&table, 1), "a");
  EXPECT_FLOAT_EQ(canvas_.GetJson()[0][0]["rect"]["bottom"].GetFloat(),
                  first_row->GetRect().GetBottom() + 3);
}

}  // namespace
}  // namespace serval::markdown
