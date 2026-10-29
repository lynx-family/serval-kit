// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_paragraph.h"

#include <memory>
#include <string>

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

class TruncationMarker : public MarkdownDrawable {
 public:
  void Draw(tttext::ICanvasHelper*, float, float) override { ++draw_count; }
  int draw_count{0};

 protected:
  MeasureResult OnMeasure(MeasureSpec) override {
    return {.width_ = 10, .height_ = 6, .baseline_ = 4};
  }
};

class MarkdownLayoutTruncationTest : public ::testing::Test {
 protected:
  std::unique_ptr<MarkdownLayoutParagraph> MakeParagraph(
      const char* content, MarkdownTextOverflow overflow,
      const std::shared_ptr<TruncationMarker>& marker = nullptr) {
    auto paragraph = tttext::Paragraph::Create();
    tttext::Style style;
    style.SetTextSize(10);
    paragraph->AddTextRun(&style, content);
    paragraph->GetParagraphStyle().SetEllipsis(marker);
    auto node = std::make_unique<MarkdownLayoutParagraph>(context_.get(),
                                                          std::move(paragraph));
    node->SetTextOverflow(overflow);
    return node;
  }

  MarkdownLayoutNode::LayoutResult Layout(
      MarkdownLayoutNode* node, int32_t max_lines = 100, float width = 200,
      float height = 200,
      tttext::LayoutMode height_mode = tttext::LayoutMode::kAtMost) {
    render_.Reset();
    const auto result = node->Layout({.width = width,
                                      .width_mode = tttext::LayoutMode::kAtMost,
                                      .height = height,
                                      .height_mode = height_mode,
                                      .max_lines = max_lines});
    render_.Take(node, {});
    return result;
  }

  std::string Render(MarkdownLayoutNode* node) {
    canvas_.StartPaint();
    render_.Get(node)->Render({.canvas = &canvas_,
                               .max_char_count = node->GetCharCount(),
                               .cursor = nullptr});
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

  testing::RenderTreeForTest render_;
  std::shared_ptr<MarkdownContext> context_ =
      testing::CreateTestMarkdownSharedContext();
  testing::MockMarkdownResourceLoader loader_;
  testing::MockMarkdownCanvas canvas_{&loader_};
};

TEST_F(MarkdownLayoutTruncationTest, ClipDoesNotAppendEllipsisAtBlockBoundary) {
  MarkdownLayoutNode root(context_.get());
  auto marker = std::make_shared<TruncationMarker>();
  auto visible = MakeParagraph("a", MarkdownTextOverflow::kClip, marker);
  auto hidden = MakeParagraph("hidden", MarkdownTextOverflow::kClip);
  root.AppendChild(visible.get());
  root.AppendChild(hidden.get());

  const auto result = Layout(&root, 1);

  EXPECT_TRUE(result.overflow);
  EXPECT_TRUE(result.truncated);
  EXPECT_FLOAT_EQ(result.width, 10);
  EXPECT_FALSE(hidden->HasLayout());
  EXPECT_EQ(Render(&root), "a");
  EXPECT_EQ(marker->draw_count, 0);
}

TEST_F(MarkdownLayoutTruncationTest,
       KeepsVisibleContentInsideClippedContainer) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutNode group(context_.get());
  auto marker = std::make_shared<TruncationMarker>();
  auto visible = MakeParagraph("a", MarkdownTextOverflow::kClip, marker);
  auto hidden = MakeParagraph("hidden", MarkdownTextOverflow::kClip);
  group.AppendChild(visible.get());
  group.AppendChild(hidden.get());
  root.AppendChild(&group);

  const auto result = Layout(&root, 1);

  EXPECT_TRUE(result.overflow);
  EXPECT_TRUE(result.truncated);
  EXPECT_TRUE(group.HasLayout());
  EXPECT_EQ(result.char_count, 1);
  EXPECT_EQ(Render(&root), "a");
  EXPECT_EQ(marker->draw_count, 0);
}

TEST_F(MarkdownLayoutTruncationTest, DoesNotSkipLastVisibleClipParagraph) {
  MarkdownLayoutNode root(context_.get());
  auto first_marker = std::make_shared<TruncationMarker>();
  auto last_marker = std::make_shared<TruncationMarker>();
  auto first =
      MakeParagraph("ab", MarkdownTextOverflow::kEllipsis, first_marker);
  auto last = MakeParagraph("cd", MarkdownTextOverflow::kClip, last_marker);
  auto hidden = MakeParagraph("hidden", MarkdownTextOverflow::kClip);
  root.AppendChild(first.get());
  root.AppendChild(last.get());
  root.AppendChild(hidden.get());

  const auto result = Layout(&root, 2);

  EXPECT_TRUE(result.truncated);
  EXPECT_EQ(Render(&root), "abcd");
  EXPECT_EQ(first_marker->draw_count, 0);
  EXPECT_EQ(last_marker->draw_count, 0);
}

TEST_F(MarkdownLayoutTruncationTest, LocalLineLimitAllowsFollowingParagraphs) {
  for (const auto overflow :
       {MarkdownTextOverflow::kClip, MarkdownTextOverflow::kEllipsis}) {
    SCOPED_TRACE(static_cast<int>(overflow));
    MarkdownLayoutNode root(context_.get());
    auto marker = std::make_shared<TruncationMarker>();
    auto first = MakeParagraph("abcd", overflow, marker);
    first->GetParagraph()->GetParagraphStyle().SetMaxLines(1);
    auto next = MakeParagraph("z", MarkdownTextOverflow::kClip);
    root.AppendChild(first.get());
    root.AppendChild(next.get());

    const auto result = Layout(&root, 100, 20);

    EXPECT_FALSE(result.overflow);
    EXPECT_TRUE(next->HasLayout());
    EXPECT_EQ(result.line_count, 2);
    EXPECT_EQ(first->GetParagraph()->GetParagraphStyle().GetMaxLines(), 1u);
    EXPECT_EQ(first->GetParagraph()->GetParagraphStyle().GetEllipsisDelegate(),
              marker);
    const bool ellipsis = overflow == MarkdownTextOverflow::kEllipsis;
    EXPECT_EQ(Render(&root), ellipsis ? "az" : "abz");
    EXPECT_EQ(marker->draw_count, ellipsis ? 1 : 0);
  }
}

TEST_F(MarkdownLayoutTruncationTest, GlobalLineLimitStopsFollowingParagraphs) {
  for (const auto overflow :
       {MarkdownTextOverflow::kClip, MarkdownTextOverflow::kEllipsis}) {
    SCOPED_TRACE(static_cast<int>(overflow));
    MarkdownLayoutNode root(context_.get());
    auto marker = std::make_shared<TruncationMarker>();
    auto first = MakeParagraph("abcd", overflow, marker);
    first->GetParagraph()->GetParagraphStyle().SetMaxLines(2);
    auto next = MakeParagraph("z", MarkdownTextOverflow::kClip);
    root.AppendChild(first.get());
    root.AppendChild(next.get());

    const auto result = Layout(&root, 1, 20);

    EXPECT_TRUE(result.overflow);
    EXPECT_TRUE(result.truncated);
    EXPECT_FALSE(next->HasLayout());
    EXPECT_EQ(result.line_count, 1);
    EXPECT_EQ(first->GetParagraph()->GetParagraphStyle().GetMaxLines(), 2u);
    const bool ellipsis = overflow == MarkdownTextOverflow::kEllipsis;
    EXPECT_EQ(Render(&root), ellipsis ? "a" : "ab");
    EXPECT_EQ(marker->draw_count, ellipsis ? 1 : 0);
  }
}

TEST_F(MarkdownLayoutTruncationTest, DoesNotKeepParagraphWhenNoLineFits) {
  MarkdownLayoutNode root(context_.get());
  auto paragraph = MakeParagraph("a", MarkdownTextOverflow::kEllipsis);
  root.AppendChild(paragraph.get());

  const auto result = Layout(&root, 100, 200, 5);

  EXPECT_TRUE(result.overflow);
  EXPECT_FALSE(result.truncated);
  EXPECT_FALSE(paragraph->HasLayout());
  EXPECT_EQ(result.char_count, 0);
  EXPECT_EQ(result.line_count, 0);
}

TEST_F(MarkdownLayoutTruncationTest,
       EllipsisLineMustFitEvenWithLocalLineLimit) {
  for (const auto height_mode :
       {tttext::LayoutMode::kAtMost, tttext::LayoutMode::kDefinite}) {
    SCOPED_TRACE(static_cast<int>(height_mode));
    auto paragraph = MakeParagraph("a", MarkdownTextOverflow::kEllipsis);
    paragraph->GetParagraph()->GetParagraphStyle().SetMaxLines(1);

    const auto result = Layout(paragraph.get(), 100, 200, 5, height_mode);

    EXPECT_TRUE(result.overflow);
    EXPECT_FALSE(result.truncated);
    EXPECT_EQ(result.char_count, 0);
    EXPECT_EQ(result.line_count, 0);
  }
}

TEST_F(MarkdownLayoutTruncationTest, TableBoundaryRespectsTableOverflowPolicy) {
  for (const auto overflow :
       {MarkdownTextOverflow::kClip, MarkdownTextOverflow::kEllipsis}) {
    SCOPED_TRACE(static_cast<int>(overflow));
    MarkdownLayoutNode root(context_.get());
    MarkdownLayoutTable table(context_.get());
    MarkdownLayoutTableRow rows[] = {MarkdownLayoutTableRow(context_.get()),
                                     MarkdownLayoutTableRow(context_.get())};
    MarkdownLayoutTableCell cells[] = {MarkdownLayoutTableCell(context_.get()),
                                       MarkdownLayoutTableCell(context_.get())};
    auto marker = std::make_shared<TruncationMarker>();
    auto first = MakeParagraph("abcd", MarkdownTextOverflow::kEllipsis, marker);
    auto second =
        MakeParagraph("efgh", MarkdownTextOverflow::kEllipsis, marker);
    cells[0].AppendChild(first.get());
    cells[1].AppendChild(second.get());
    for (int index = 0; index < 2; ++index) {
      rows[index].AppendChild(&cells[index]);
      table.AppendChild(&rows[index]);
    }
    table.SetTextOverflow(overflow);
    root.AppendChild(&table);

    const auto result = Layout(&root, 1);

    EXPECT_TRUE(result.overflow);
    EXPECT_TRUE(result.truncated);
    EXPECT_TRUE(table.HasLayout());
    EXPECT_EQ(table.GetVisibleRowCount(), 1);
    const bool ellipsis = overflow == MarkdownTextOverflow::kEllipsis;
    EXPECT_EQ(Render(&root), ellipsis ? "abc" : "abcd");
    EXPECT_EQ(marker->draw_count, ellipsis ? 1 : 0);
  }
}

TEST_F(MarkdownLayoutTruncationTest, AppendsTextEllipsisAfterLayout) {
  MarkdownLayoutNode root(context_.get());
  auto visible = MakeParagraph("a", MarkdownTextOverflow::kEllipsis);
  visible->GetParagraph()->GetParagraphStyle().SetEllipsis(u"...");
  auto hidden = MakeParagraph("hidden", MarkdownTextOverflow::kClip);
  root.AppendChild(visible.get());
  root.AppendChild(hidden.get());

  const auto result = Layout(&root, 1);

  EXPECT_TRUE(result.truncated);
  EXPECT_FLOAT_EQ(result.width, 40);
  EXPECT_EQ(Render(&root), "a...");
}

}  // namespace
}  // namespace serval::markdown
