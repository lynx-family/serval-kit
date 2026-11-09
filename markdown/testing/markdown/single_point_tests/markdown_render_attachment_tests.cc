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
#include "markdown/layout/markdown_layout_paragraph.h"
#include "markdown/layout/markdown_layout_quote.h"
#include "markdown/layout/markdown_layout_table.h"
#include "markdown/render/markdown_render_quote.h"
#include "testing/markdown/markdown_render_test_utils.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_canvas.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"

namespace serval::markdown {
namespace {

std::unique_ptr<tttext::Paragraph> AttachmentText(const char* content) {
  auto paragraph = tttext::Paragraph::Create();
  tttext::Style style;
  style.SetTextSize(10);
  paragraph->AddTextRun(&style, content);
  return paragraph;
}

std::unique_ptr<MarkdownTextAttachment> Mark(
    int32_t start, int32_t end, uint32_t color,
    AttachmentLayer layer = AttachmentLayer::kBackground) {
  auto attachment = std::make_unique<MarkdownTextAttachment>();
  attachment->start_index_ = start;
  attachment->end_index_ = end;
  attachment->rect_.color_ = color;
  attachment->attachment_layer_ = layer;
  attachment->id_ = std::to_string(color);
  attachment->clickable_ = true;
  return attachment;
}

class MarkdownRenderAttachmentTest : public ::testing::Test {
 protected:
  void Layout(MarkdownLayoutNode* root, float width = 100,
              int32_t max_lines = 100) {
    render_.Reset();
    root->Layout({.width = width,
                  .width_mode = tttext::LayoutMode::kAtMost,
                  .height = 500,
                  .height_mode = tttext::LayoutMode::kAtMost,
                  .max_lines = max_lines});
    render_.Take(root, {.absolute_position = {10, 20}, .absolute_char_pos = 7});
  }

  void Draw(int32_t budget = std::numeric_limits<int32_t>::max()) {
    canvas_.StartPaint();
    render_.Root()->Render({.canvas = &canvas_,
                            .max_char_count = budget,
                            .canvas_extend = &canvas_});
    canvas_.EndPaint();
  }

  std::vector<const rapidjson::Value*> Operations(const char* name) const {
    std::vector<const rapidjson::Value*> result;
    for (const auto& batch : canvas_.GetJson().GetArray()) {
      for (const auto& op : batch.GetArray()) {
        if (std::string(op["op"].GetString()) == name) {
          result.push_back(&op);
        }
      }
    }
    return result;
  }

  const rapidjson::Value* ColoredRect(uint32_t color) const {
    for (const auto* op : Operations("rect")) {
      if ((*op)["painter"]["fill_color"].GetUint() == color) {
        return &(*op)["rect"];
      }
    }
    return nullptr;
  }

  std::shared_ptr<MarkdownContext> context_ =
      testing::CreateTestMarkdownSharedContext();
  testing::RenderTreeForTest render_;
  testing::MockMarkdownResourceLoader loader_;
  testing::MockMarkdownCanvas canvas_{&loader_};
};

TEST_F(MarkdownRenderAttachmentTest, LayersFollowOwnersAndMovedChildren) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutParagraph first(context_.get(), AttachmentText("ab"));
  MarkdownLayoutParagraph second(context_.get(), AttachmentText("cd"));
  root.AppendChild(&first);
  root.AppendChild(&second);
  Layout(&root);
  auto* child = render_.Get(&second);
  child->SetPosition({15, 40});
  render_.Root()->SetPosition({100, 200});
  render_.Root()->AddAttachment(Mark(2, 4, 0xff000001));
  child->AddAttachment(Mark(0, 1, 0xff000002));
  child->AddAttachment(Mark(0, 1, 0xff000003, AttachmentLayer::kForeGround));
  render_.Root()->AddAttachment(
      Mark(2, 3, 0xff000004, AttachmentLayer::kForeGround));
  Draw();

  std::vector<std::string> order;
  for (const auto& op : canvas_.GetJson()[0].GetArray()) {
    const std::string type = op["op"].GetString();
    if (type == "glyphs") {
      order.emplace_back(op["text"].GetString());
    } else if (type == "rect") {
      const auto color = op["painter"]["fill_color"].GetUint();
      if (color != 0) {
        order.push_back(std::to_string(color & 0xff));
      }
    }
  }
  EXPECT_EQ(order, (std::vector<std::string>{"1", "ab", "2", "cd", "3", "4"}));
  for (uint32_t color = 0xff000001; color <= 0xff000004; ++color) {
    const auto* rect = ColoredRect(color);
    ASSERT_NE(rect, nullptr);
    EXPECT_FLOAT_EQ((*rect)["left"].GetFloat(), 15);
    EXPECT_FLOAT_EQ((*rect)["top"].GetFloat(), 40);
  }
  auto* hit = render_.Root()->GetAttachmentByPoint({16, 41});
  ASSERT_NE(hit, nullptr);
  EXPECT_EQ(hit->rect_.color_, 0xff000001u);
  render_.Root()->ClearAttachments();
  hit = render_.Root()->GetAttachmentByPoint({16, 41});
  ASSERT_NE(hit, nullptr);
  EXPECT_EQ(hit->rect_.color_, 0xff000002u);
}

TEST_F(MarkdownRenderAttachmentTest, GlobalAndLocalMarksFollowScroll) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutNode scroller(context_.get());
  MarkdownLayoutParagraph paragraph(context_.get(), AttachmentText("abcdefgh"));
  scroller.SetScrollX(true);
  scroller.AppendChild(&paragraph);
  root.AppendChild(&scroller);
  Layout(&root, 30);
  auto* scroll = render_.Get(&scroller);
  scroll->SetPosition({5, 6});
  ASSERT_TRUE(scroll->SetScrollXOffset(-20));
  render_.Root()->AddAttachment(Mark(2, 4, 0xff000001));
  render_.Get(&paragraph)->AddAttachment(Mark(2, 4, 0xff000002));
  Draw();

  for (uint32_t color : {0xff000001u, 0xff000002u}) {
    const auto* rect = ColoredRect(color);
    ASSERT_NE(rect, nullptr);
    EXPECT_FLOAT_EQ((*rect)["left"].GetFloat(), 5);
    EXPECT_FLOAT_EQ((*rect)["right"].GetFloat(), 25);
    EXPECT_FLOAT_EQ((*rect)["top"].GetFloat(), 6);
  }
  int viewport_clips = 0;
  for (const auto* clip : Operations("clip")) {
    const auto& rect = (*clip)["rect"];
    if (rect["left"].GetFloat() == 5 && rect["right"].GetFloat() == 35) {
      viewport_clips++;
    }
  }
  // The scroller applies its clip once during its own render traversal.
  EXPECT_EQ(viewport_clips, 1);
  EXPECT_EQ(render_.Root()->GetAttachmentByPoint({36, 7}), nullptr);
  EXPECT_NE(render_.Root()->GetAttachmentByPoint({6, 7}), nullptr);

  ASSERT_TRUE(scroll->SetScrollXOffset(-10));
  Draw();
  ASSERT_NE(ColoredRect(0xff000001), nullptr);
  ASSERT_NE(ColoredRect(0xff000002), nullptr);
  EXPECT_FLOAT_EQ((*ColoredRect(0xff000001))["left"].GetFloat(), 15);
  EXPECT_FLOAT_EQ((*ColoredRect(0xff000002))["left"].GetFloat(), 15);
}

TEST_F(MarkdownRenderAttachmentTest,
       NegativeIndicesUseEachOwnersVisibleBudget) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutParagraph first(context_.get(), AttachmentText("abcd"));
  MarkdownLayoutParagraph second(context_.get(), AttachmentText("efgh"));
  root.AppendChild(&first);
  root.AppendChild(&second);
  Layout(&root);
  render_.Root()->AddAttachment(Mark(-3, -1, 0xff000001));
  render_.Get(&second)->AddAttachment(Mark(-3, -1, 0xff000002));
  Draw(7);
  for (uint32_t color : {0xff000001u, 0xff000002u}) {
    const auto* rect = ColoredRect(color);
    ASSERT_NE(rect, nullptr);
    EXPECT_FLOAT_EQ((*rect)["left"].GetFloat(), 10);
    EXPECT_FLOAT_EQ((*rect)["right"].GetFloat(), 30);
  }
  Draw(4);
  EXPECT_EQ(ColoredRect(0xff000002), nullptr);
  Draw(0);
  EXPECT_EQ(ColoredRect(0xff000001), nullptr);
  EXPECT_EQ(ColoredRect(0xff000002), nullptr);
}

TEST_F(MarkdownRenderAttachmentTest,
       WrappedGradientKeepsFullRangeDuringReveal) {
  MarkdownLayoutParagraph paragraph(context_.get(), AttachmentText("abcdef"));
  Layout(&paragraph, 20);
  auto mark = Mark(0, 6, 0);
  mark->rect_.gradient_ =
      ParseGradientValue("linear-gradient(to right, red, blue)", {});
  ASSERT_NE(mark->rect_.gradient_, nullptr);
  render_.Root()->AddAttachment(std::move(mark));
  // Neither layout nor a MarkdownContext is needed to draw the gradient.
  context_.reset();
  Draw(3);
  const auto fragments = Operations("gradient rect");
  ASSERT_EQ(fragments.size(), 2u);
  EXPECT_FLOAT_EQ((*fragments[0])["rect"]["left"].GetFloat(), 0);
  EXPECT_FLOAT_EQ((*fragments[1])["rect"]["left"].GetFloat(), -20);
  for (const auto* fragment : fragments) {
    const auto& rect = (*fragment)["rect"];
    EXPECT_FLOAT_EQ(rect["right"].GetFloat() - rect["left"].GetFloat(), 60);
  }
  const auto clips = Operations("clip");
  ASSERT_EQ(clips.size(), 2u);
  EXPECT_FLOAT_EQ((*clips[0])["rect"]["right"].GetFloat(), 20);
  EXPECT_FLOAT_EQ((*clips[1])["rect"]["right"].GetFloat(), 10);
}

TEST_F(MarkdownRenderAttachmentTest, RootGradientContinuesAcrossChildren) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutParagraph first(context_.get(), AttachmentText("ab"));
  MarkdownLayoutParagraph second(context_.get(), AttachmentText("cd"));
  first.SetClipToBounds(true);
  root.AppendChild(&first);
  root.AppendChild(&second);
  Layout(&root);
  auto mark = Mark(0, 4, 0);
  mark->rect_.gradient_ =
      ParseGradientValue("linear-gradient(to right, red, blue)", {});
  render_.Root()->AddAttachment(std::move(mark));
  Draw(3);
  const auto fragments = Operations("gradient rect");
  ASSERT_EQ(fragments.size(), 2u);
  EXPECT_FLOAT_EQ((*fragments[0])["rect"]["left"].GetFloat(), 0);
  EXPECT_FLOAT_EQ((*fragments[0])["rect"]["right"].GetFloat(), 40);
  EXPECT_FLOAT_EQ((*fragments[1])["rect"]["left"].GetFloat(), -20);
  EXPECT_FLOAT_EQ((*fragments[1])["rect"]["right"].GetFloat(), 20);

  render_.Get(&first)->SetSize({0, 10});
  Draw(3);
  const auto clipped_fragments = Operations("gradient rect");
  // A root attachment retains both fragments when a child clips its content.
  ASSERT_EQ(clipped_fragments.size(), 2u);
  EXPECT_FLOAT_EQ((*clipped_fragments[1])["rect"]["left"].GetFloat(), -20);
  EXPECT_FLOAT_EQ((*clipped_fragments[1])["rect"]["right"].GetFloat(), 20);
}

TEST_F(MarkdownRenderAttachmentTest, TableAttachmentsRespectRowRevealClip) {
  MarkdownLayoutTable table(context_.get());
  MarkdownLayoutTableRow first_row(context_.get());
  MarkdownLayoutTableRow second_row(context_.get());
  MarkdownLayoutTableCell first_cell(context_.get());
  MarkdownLayoutTableCell second_cell(context_.get());
  MarkdownLayoutParagraph first(context_.get(), AttachmentText("a"));
  MarkdownLayoutParagraph second(context_.get(), AttachmentText("b"));
  first_cell.AppendChild(&first);
  second_cell.AppendChild(&second);
  first_row.AppendChild(&first_cell);
  second_row.AppendChild(&second_cell);
  table.AppendChild(&first_row);
  table.AppendChild(&second_row);
  Layout(&table);
  auto decoration = Mark(0, 0, 0xff000001, AttachmentLayer::kForeGround);
  decoration->target_ = AttachmentTarget::kNode;
  render_.Root()->AddAttachment(std::move(decoration));
  render_.Get(&second)->AddAttachment(Mark(0, 1, 0xff000002));
  Draw(0);
  ASSERT_NE(ColoredRect(0xff000001), nullptr);
  EXPECT_EQ(ColoredRect(0xff000002), nullptr);
  const auto clips = Operations("clip");
  ASSERT_FALSE(clips.empty());
  EXPECT_FLOAT_EQ((*clips.front())["rect"]["bottom"].GetFloat(),
                  render_.Get(&first_row)->GetRect().GetBottom());
  Draw(2);
  EXPECT_NE(ColoredRect(0xff000002), nullptr);
}

TEST_F(MarkdownRenderAttachmentTest, AttachmentsUseTheirOwnersCanvasClip) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutTable table(context_.get());
  MarkdownLayoutTableRow first_row(context_.get());
  MarkdownLayoutTableRow second_row(context_.get());
  MarkdownLayoutTableCell first_cell(context_.get());
  MarkdownLayoutTableCell second_cell(context_.get());
  MarkdownLayoutParagraph first(context_.get(), AttachmentText("ab"));
  MarkdownLayoutParagraph second(context_.get(), AttachmentText("cd"));
  first_cell.AppendChild(&first);
  second_cell.AppendChild(&second);
  first_row.AppendChild(&first_cell);
  second_row.AppendChild(&second_cell);
  table.AppendChild(&first_row);
  table.AppendChild(&second_row);
  root.AppendChild(&table);
  Layout(&root);
  auto* render_table = render_.Get(&table);
  render_table->SetPosition({15, 30});
  auto borders = render_table->GetBorders();
  borders.left_.radius_top_ = 4;
  render_table->SetBorders(borders);
  render_.Root()->AddAttachment(Mark(0, 4, 0xff000001));
  render_table->AddAttachment(Mark(0, 4, 0xff000002));
  Draw(1);
  const auto clips = Operations("clip path");
  ASSERT_EQ(clips.size(), 1u);
  const auto& clip = (*clips.front())["path"][0];
  EXPECT_STREQ(clip["type"].GetString(), "round rect");
  // MockCanvas records radii through MakePoint(), including the translation.
  EXPECT_FLOAT_EQ(
      clip["radius"]["x"].GetFloat() - clip["rect"]["left"].GetFloat(), 4);
  EXPECT_FLOAT_EQ(clip["rect"]["left"].GetFloat(), 15);
  EXPECT_FLOAT_EQ(clip["rect"]["top"].GetFloat(), 30);
  EXPECT_FLOAT_EQ(clip["rect"]["bottom"].GetFloat(),
                  30 + render_.Get(&first_row)->GetRect().GetBottom());

  std::vector<std::string> order;
  for (const auto& op : canvas_.GetJson()[0].GetArray()) {
    const std::string type = op["op"].GetString();
    if (type == "clip path") {
      order.emplace_back("table clip");
    } else if (type == "rect") {
      const auto color = op["painter"]["fill_color"].GetUint();
      if (color == 0xff000001) {
        order.emplace_back("root attachment");
      } else if (color == 0xff000002) {
        order.emplace_back("table attachment");
      }
    }
  }
  EXPECT_EQ(order, (std::vector<std::string>{"root attachment", "table clip",
                                             "table attachment"}));
}

TEST_F(MarkdownRenderAttachmentTest, TruncationLimitsAttachmentRange) {
  MarkdownLayoutParagraph paragraph(context_.get(), AttachmentText("abcdef"));
  Layout(&paragraph, 20, 1);
  ASSERT_EQ(render_.Root()->GetCharCount(), 2);
  render_.Root()->AddAttachment(Mark(1, 6, 0xff000001));
  render_.Root()->AddAttachment(Mark(2, 6, 0xff000002));
  Draw();
  const auto* rect = ColoredRect(0xff000001);
  ASSERT_NE(rect, nullptr);
  EXPECT_FLOAT_EQ((*rect)["left"].GetFloat(), 10);
  EXPECT_FLOAT_EQ((*rect)["right"].GetFloat(), 20);
  EXPECT_EQ(ColoredRect(0xff000002), nullptr);
}

TEST_F(MarkdownRenderAttachmentTest, NodeDecorationDrawsAtZeroCharacterBudget) {
  MarkdownLayoutParagraph paragraph(context_.get(), AttachmentText("abcd"));
  paragraph.SetPaddings({2, 3, 4, 5});
  Layout(&paragraph);
  auto decoration = Mark(100, 200, 0xff000001);
  decoration->target_ = AttachmentTarget::kNode;
  render_.Root()->AddAttachment(std::move(decoration));
  Draw(0);
  const auto* rect = ColoredRect(0xff000001);
  ASSERT_NE(rect, nullptr);
  EXPECT_FLOAT_EQ((*rect)["left"].GetFloat(), 0);
  EXPECT_FLOAT_EQ((*rect)["top"].GetFloat(), 0);
  EXPECT_FLOAT_EQ((*rect)["right"].GetFloat(), 46);
  EXPECT_FLOAT_EQ((*rect)["bottom"].GetFloat(), 19);
  EXPECT_TRUE(Operations("glyphs").empty());
}

TEST_F(MarkdownRenderAttachmentTest, QuoteAttachmentOverridesSimpleBorder) {
  MarkdownLayoutQuote quote(context_.get());
  MarkdownLayoutParagraph paragraph(context_.get(), AttachmentText("abc"));
  quote.AppendChild(&paragraph);
  Layout(&quote);
  auto* render_quote = static_cast<MarkdownRenderQuote*>(render_.Root());
  MarkdownQuoteBorderLineStyle simple{};
  simple.line_.width_ = 4;
  simple.line_.color_ = 0xff000001;
  simple.line_.line_type_ = MarkdownLineType::kSolid;
  render_quote->SetQuoteBorderLineStyle(simple);

  auto border = Mark(0, 0, 0);
  border->rect_.left_ = MarkdownStyleValue::ParseValue("2px");
  border->rect_.right_ = MarkdownStyleValue::ParseValue("6px");
  border->rect_.top_ = MarkdownStyleValue::ParseValue("1px");
  border->rect_.bottom_ = MarkdownStyleValue::ParseValue("calc(100% - 1px)");
  border->rect_.radius_ = MarkdownStyleValue::ParseValue("2px");
  border->rect_.gradient_ =
      ParseGradientValue("linear-gradient(red, blue)", {});
  border->border_left_.line_type_ = MarkdownLineType::kDashed;
  border->border_left_.width_ = MarkdownStyleValue::ParseValue("2px");
  border->border_left_.element_size_ = MarkdownStyleValue::ParseValue("2px");
  border->border_left_.empty_size_ = MarkdownStyleValue::ParseValue("2px");
  border->border_left_.color_ = 0xff000002;
  render_quote->SetQuoteBorderAttachment(std::move(border));
  render_quote->SetPosition({100, 200});
  Draw(0);
  EXPECT_EQ(ColoredRect(0xff000001), nullptr);
  const auto gradients = Operations("gradient path");
  ASSERT_EQ(gradients.size(), 1u);
  const auto& bounds = (*gradients[0])["bounds"];
  EXPECT_FLOAT_EQ(bounds["left"].GetFloat(), 2);
  EXPECT_FLOAT_EQ(bounds["right"].GetFloat(), 6);
  EXPECT_FLOAT_EQ(bounds["top"].GetFloat(), 1);
  EXPECT_FLOAT_EQ(bounds["bottom"].GetFloat(), 10);
  const auto paths = Operations("draw path");
  ASSERT_EQ(paths.size(), 1u);
  EXPECT_EQ((*paths[0])["path"].Size(), 4u);
  EXPECT_EQ((*paths[0])["painter"]["stroke_color"].GetUint(), 0xff000002u);
  EXPECT_TRUE(Operations("glyphs").empty());

  render_quote->SetQuoteBorderAttachment(nullptr);
  Draw();
  EXPECT_TRUE(Operations("gradient path").empty());
  EXPECT_TRUE(Operations("draw path").empty());
  EXPECT_NE(ColoredRect(0xff000001), nullptr);
}

TEST_F(MarkdownRenderAttachmentTest, TextClickLookupUsesLegacyCharacterRanges) {
  MarkdownLayoutParagraph paragraph(context_.get(), AttachmentText("abcdef"));
  paragraph.SetScrollX(true);
  Layout(&paragraph, 20);
  render_.Root()->SetScrollXOffset(-20);
  auto ignored = Mark(2, 4, 0xff000001);
  ignored->id_.clear();
  render_.Root()->AddAttachment(std::move(ignored));
  auto first = Mark(2, 4, 0xff000002);
  first->clickable_ = false;
  render_.Root()->AddAttachment(std::move(first));
  render_.Root()->AddAttachment(
      Mark(2, 4, 0xff000003, AttachmentLayer::kForeGround));
  const auto* hit = render_.Root()->GetAttachmentByPoint({1, 1});
  ASSERT_NE(hit, nullptr);
  // Like Document, lookup matches the first range with an id, regardless of
  // layer or clickable. Point clamping belongs to the character query.
  EXPECT_EQ(hit->rect_.color_, 0xff000002u);
  EXPECT_EQ(render_.Root()->GetAttachmentByPoint({-1, 1}), hit);
  EXPECT_EQ(render_.Root()->GetAttachmentByPoint({21, 1}), hit);

  std::vector<std::unique_ptr<MarkdownTextAttachment>> marks;
  marks.push_back(Mark(0, 2, 0xff000004));
  marks.push_back(Mark(-3, -1, 0xff000005));
  render_.Root()->SetAttachments(std::move(marks));
  // Click lookup compares stored ranges, without animation/negative resolution.
  EXPECT_EQ(render_.Root()->GetAttachmentByPoint({1, 1}), nullptr);
}

}  // namespace
}  // namespace serval::markdown
