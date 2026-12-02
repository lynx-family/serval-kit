// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_node.h"

#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/layout/markdown_layout_node_owner.h"
#include "markdown/layout/markdown_layout_paragraph.h"
#include "markdown/layout/markdown_layout_table.h"
#include "markdown/render/markdown_render_node_owner.h"
#include "markdown/render/markdown_render_paragraph.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_canvas.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"

namespace serval::markdown {
namespace {
constexpr uint32_t kOriginal = 0xff123456;
constexpr uint32_t kRed = 0xffff0000;
constexpr uint32_t kBlue = 0xff0000ff;
constexpr uint32_t kGreen = 0xff00ff00;

std::unique_ptr<tttext::Paragraph> StyledText(const char* content) {
  auto paragraph = tttext::Paragraph::Create();
  tttext::Style style;
  style.SetTextSize(10);
  style.SetForegroundColor(tttext::TTColor(kOriginal));
  paragraph->AddTextRun(&style, content);
  return paragraph;
}

tttext::Style TextColor(uint32_t color) {
  tttext::Style style;
  style.SetForegroundColor(tttext::TTColor(color));
  return style;
}

class StyleDrawable : public MarkdownDrawable {
 public:
  void Draw(tttext::ICanvasHelper*, float, float) override { ++draw_count; }
  int draw_count{0};
  int measure_count{0};

 protected:
  MeasureResult OnMeasure(MeasureSpec) override {
    ++measure_count;
    return {.width_ = 10, .height_ = 10, .baseline_ = 8};
  }
};

class MarkdownRenderStyleTest : public ::testing::Test {
 protected:
  void Layout(MarkdownLayoutNode* node, float width = 100,
              int32_t max_lines = 100) {
    node->Layout({.width = width,
                  .width_mode = tttext::LayoutMode::kAtMost,
                  .height = 200,
                  .height_mode = tttext::LayoutMode::kAtMost,
                  .max_lines = max_lines});
    node->Align({.absolute_position = {10, 20}, .absolute_char_pos = 7});
    node->TakeRenderTree(&owner_);
  }
  void Draw(MarkdownRenderNode* node,
            int32_t budget = std::numeric_limits<int32_t>::max()) {
    canvas_.ResetResult();
    canvas_.StartPaint();
    node->Render({.canvas = &canvas_, .max_char_count = budget});
    canvas_.EndPaint();
  }
  std::vector<std::pair<std::string, uint32_t>> Glyphs() const {
    std::vector<std::pair<std::string, uint32_t>> result;
    for (const auto& batch : canvas_.GetJson().GetArray()) {
      for (const auto& op : batch.GetArray()) {
        if (std::string(op["op"].GetString()) == "glyphs") {
          result.emplace_back(op["text"].GetString(),
                              op["painter"]["fill_color"].GetUint());
        }
      }
    }
    return result;
  }
  std::vector<RectF> Selection(MarkdownRenderNode* node) {
    std::vector<RectF> result;
    node->GetSelectionRectByCharPos(
        &result, 7, 100, MarkdownRenderNode::RectType::kSelection,
        MarkdownRenderNode::RectCoordinate::kAbsolute);
    return result;
  }
  std::vector<RectF> ColoredRects(uint32_t color) const {
    std::vector<RectF> result;
    for (const auto& batch : canvas_.GetJson().GetArray()) {
      for (const auto& op : batch.GetArray()) {
        if (std::string(op["op"].GetString()) == "rect" &&
            op["painter"]["fill_color"].GetUint() == color) {
          const auto& rect = op["rect"];
          result.push_back(RectF::MakeLTRB(
              rect["left"].GetFloat(), rect["top"].GetFloat(),
              rect["right"].GetFloat(), rect["bottom"].GetFloat()));
        }
      }
    }
    return result;
  }

  std::shared_ptr<MarkdownContext> context_ =
      testing::CreateTestMarkdownSharedContext();
  MarkdownRenderNodeOwner owner_;
  testing::MockMarkdownResourceLoader loader_;
  testing::MockMarkdownCanvas canvas_{&loader_};
};

TEST_F(MarkdownRenderStyleTest, UpdatesExistingTreeWithoutChangingLayout) {
  MarkdownLayoutParagraph layout(context_.get(), StyledText("abcdef"));
  Layout(&layout);
  auto* render = owner_.GetRoot();
  const auto* paragraph =
      static_cast<MarkdownRenderParagraph*>(render)->GetParagraph();
  const auto bounds = render->GetRect();
  const auto layout_bounds = layout.GetLayoutRect();
  const auto selection = Selection(render);
  const auto count = owner_.GetNodeCount();
  auto style = TextColor(kRed);
  render->ApplyStyleInRange(style, {8, 10});
  style.SetForegroundColor(tttext::TTColor(kGreen));

  Draw(render);
  EXPECT_EQ(Glyphs(), (std::vector<std::pair<std::string, uint32_t>>{
                          {"a", kOriginal}, {"bc", kRed}, {"def", kOriginal}}));
  EXPECT_EQ(owner_.GetRoot(), render);
  EXPECT_EQ(owner_.GetNodeCount(), count);
  EXPECT_EQ(static_cast<MarkdownRenderParagraph*>(render)->GetParagraph(),
            paragraph);
  EXPECT_EQ(render->GetRect(), bounds);
  EXPECT_EQ(layout.GetLayoutRect(), layout_bounds);
  EXPECT_EQ(Selection(render), selection);
  EXPECT_EQ(render->GetLineCount(), 1);
  EXPECT_EQ(render->GetCharCount(), 6);
  Draw(render);
  EXPECT_EQ(Glyphs(), (std::vector<std::pair<std::string, uint32_t>>{
                          {"a", kOriginal}, {"bc", kRed}, {"def", kOriginal}}));
}

TEST_F(MarkdownRenderStyleTest, OverlappingUpdatesMergePaintAttributesInOrder) {
  MarkdownLayoutParagraph layout(context_.get(), StyledText("abcdef"));
  Layout(&layout);
  auto* render = owner_.GetRoot();
  render->ApplyStyleInRange(TextColor(kRed), {8, 12});
  tttext::Style decoration;
  decoration.SetBackgroundColor(tttext::TTColor(kGreen));
  decoration.SetDecorationType(tttext::DecorationType::kUnderLine);
  decoration.SetDecorationColor(tttext::TTColor(kGreen));
  render->ApplyStyleInRange(decoration, {9, 11});
  render->ApplyStyleInRange(TextColor(kBlue), {10, 13});

  Draw(render);
  EXPECT_EQ(Glyphs(), (std::vector<std::pair<std::string, uint32_t>>{
                          {"a", kOriginal}, {"bc", kRed}, {"def", kBlue}}));
  EXPECT_EQ(ColoredRects(kGreen), (std::vector<RectF>{RectF::MakeLTWH(
                                      20, 0, 20, render->GetSize().height_)}));
  bool underline = false;
  for (const auto& op : canvas_.GetJson()[0].GetArray()) {
    if (std::string(op["op"].GetString()) == "line" &&
        op["painter"]["stroke_color"].GetUint() == kGreen) {
      underline = true;
    }
  }
  EXPECT_TRUE(underline);
}

TEST_F(MarkdownRenderStyleTest,
       DispatchesAbsoluteRangesIntoNestedTableParagraphs) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutNode group(context_.get());
  MarkdownLayoutParagraph prefix(context_.get(), StyledText("ab"));
  MarkdownLayoutParagraph paragraph(context_.get(), StyledText("cd"));
  MarkdownLayoutTable table(context_.get());
  MarkdownLayoutTableRow row(context_.get());
  MarkdownLayoutTableCell first_cell(context_.get());
  MarkdownLayoutTableCell second_cell(context_.get());
  MarkdownLayoutParagraph first(context_.get(), StyledText("ef"));
  MarkdownLayoutParagraph second(context_.get(), StyledText("gh"));
  root.AppendChild(&prefix);
  root.AppendChild(&group);
  group.AppendChild(&paragraph);
  root.AppendChild(&table);
  table.AppendChild(&row);
  row.AppendChild(&first_cell);
  row.AppendChild(&second_cell);
  first_cell.AppendChild(&first);
  second_cell.AppendChild(&second);
  Layout(&root);
  auto* render = owner_.GetRoot();
  const auto selection = Selection(render);
  render->ApplyStyleInRange(TextColor(kRed), {8, 14});

  Draw(render);
  EXPECT_EQ(Glyphs(),
            (std::vector<std::pair<std::string, uint32_t>>{{"a", kOriginal},
                                                           {"b", kRed},
                                                           {"cd", kRed},
                                                           {"ef", kRed},
                                                           {"g", kRed},
                                                           {"h", kOriginal}}));
  EXPECT_EQ(Selection(render), selection);
  std::string content;
  render->GetContentByCharPos(&content, 7, 15);
  EXPECT_EQ(content, "ab\ncd\nef gh\n");
  Draw(render, 4);
  EXPECT_EQ(Glyphs(), (std::vector<std::pair<std::string, uint32_t>>{
                          {"a", kOriginal}, {"b", kRed}, {"cd", kRed}}));
}

TEST_F(MarkdownRenderStyleTest, RenderTreesObserveSharedParagraphStyleUpdates) {
  MarkdownLayoutNodeOwner layout_owner;
  auto* layout = layout_owner.CreateNode<MarkdownLayoutParagraph>(
      context_.get(), StyledText("abcd"));
  Layout(layout);
  MarkdownRenderNodeOwner second_owner;
  auto* first = owner_.GetRoot();
  auto* second = layout->TakeRenderTree(&second_owner);
  EXPECT_EQ(static_cast<MarkdownRenderParagraph*>(first)->GetParagraph(),
            static_cast<MarkdownRenderParagraph*>(second)->GetParagraph());
  layout_owner.Clear();
  first->ApplyStyleInRange(TextColor(kRed), {7, 11});

  Draw(first);
  EXPECT_EQ(Glyphs(),
            (std::vector<std::pair<std::string, uint32_t>>{{"abcd", kRed}}));
  Draw(second);
  EXPECT_EQ(Glyphs(),
            (std::vector<std::pair<std::string, uint32_t>>{{"abcd", kRed}}));
  second->ApplyStyleInRange(TextColor(kBlue), {8, 10});
  Draw(second);
  EXPECT_EQ(Glyphs(), (std::vector<std::pair<std::string, uint32_t>>{
                          {"a", kRed}, {"bc", kBlue}, {"d", kRed}}));
  Draw(first);
  EXPECT_EQ(Glyphs(), (std::vector<std::pair<std::string, uint32_t>>{
                          {"a", kRed}, {"bc", kBlue}, {"d", kRed}}));
}

TEST_F(MarkdownRenderStyleTest, StylingKeepsDrawablesAndPartialRevealLayout) {
  auto drawable = std::make_shared<StyleDrawable>();
  auto text = StyledText("ab");
  tttext::Style style;
  style.SetTextSize(10);
  text->AddShapeRun(&style, drawable, false);
  text->AddTextRun(&style, "cdef");
  MarkdownLayoutParagraph layout(context_.get(), std::move(text));
  layout.SetScrollX(true);
  Layout(&layout, 30);
  auto* render = owner_.GetRoot();
  ASSERT_TRUE(render->SetScrollXOffset(-20));
  const auto selection = Selection(render);
  const auto measures = drawable->measure_count;
  render->ApplyStyleInRange(TextColor(kRed), {8, 14});

  Draw(render, 4);
  EXPECT_EQ(Glyphs(), (std::vector<std::pair<std::string, uint32_t>>{
                          {"a", kOriginal}, {"b", kRed}, {"c", kRed}}));
  EXPECT_EQ(drawable->draw_count, 1);
  EXPECT_EQ(drawable->measure_count, measures);
  EXPECT_EQ(render->GetScrollXOffset(), -20);
  EXPECT_EQ(Selection(render), selection);
  EXPECT_EQ(render->GetCharCount(), 7);
  EXPECT_EQ(render->GetLineCount(), 1);
}

}  // namespace
}  // namespace serval::markdown
