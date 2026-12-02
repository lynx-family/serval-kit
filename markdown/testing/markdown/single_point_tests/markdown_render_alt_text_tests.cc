// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_paragraph.h"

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
#include "testing/markdown/mock_platform/markdown_tests_platform.h"

namespace serval::markdown {
namespace {

class AltTextDrawable : public MarkdownDrawable {
 public:
  void Draw(tttext::ICanvasHelper*, float, float) override {}

 protected:
  MeasureResult OnMeasure(MeasureSpec) override {
    return {.width_ = 10, .height_ = 10, .baseline_ = 8};
  }
};

void AppendText(tttext::Paragraph* paragraph, const char* content) {
  tttext::Style style;
  style.SetTextSize(10);
  paragraph->AddTextRun(&style, content);
}

void AppendShape(tttext::Paragraph* paragraph) {
  tttext::Style style;
  style.SetTextSize(10);
  paragraph->AddShapeRun(&style, std::make_shared<AltTextDrawable>(), false);
}

std::unique_ptr<tttext::Paragraph> AltTextParagraph(const char* prefix,
                                                    const char* suffix = "") {
  auto paragraph = tttext::Paragraph::Create();
  AppendText(paragraph.get(), prefix);
  AppendShape(paragraph.get());
  AppendText(paragraph.get(), suffix);
  return paragraph;
}

class MarkdownRenderAltTextTest : public ::testing::Test {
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
  std::string Content(MarkdownRenderNode* node, int32_t start, int32_t end) {
    std::string result;
    node->GetContentByCharPos(&result, start, end);
    return result;
  }
  std::string Content(MarkdownRenderNode* node) {
    return Content(node, node->GetAbsoluteCharPos(),
                   node->GetAbsoluteCharPos() + node->GetCharCount());
  }

  std::shared_ptr<MarkdownContext> context_ =
      testing::CreateTestMarkdownSharedContext();
  MarkdownRenderNodeOwner owner_;
};

TEST_F(MarkdownRenderAltTextTest,
       ReplacesSelectedCharactersAndKeepsParsedIndices) {
  auto paragraph = AltTextParagraph("甲", "乙");
  AppendShape(paragraph.get());
  AppendText(paragraph.get(), "丙");
  AppendShape(paragraph.get());
  MarkdownLayoutParagraph layout(context_.get(), std::move(paragraph));
  layout.SetShapeRunAltString(1, "公式：x²");
  layout.SetShapeRunAltString(3, "");
  layout.SetShapeRunAltString(5, "末尾");
  Layout(&layout);
  auto* render = owner_.GetRoot();

  ASSERT_EQ(render->GetCharCount(), 6);
  EXPECT_EQ(layout.GetLineTexts(),
            (std::vector<std::string>{"甲公式：x²乙丙末尾"}));
  EXPECT_EQ(Content(render), "甲公式：x²乙丙末尾\n");
  EXPECT_EQ(Content(render, 7, 8), "甲");
  EXPECT_EQ(Content(render, 8, 9), "公式：x²");
  EXPECT_EQ(Content(render, 8, 11), "公式：x²乙");
  EXPECT_EQ(Content(render, 10, 11), "");
  EXPECT_EQ(Content(render, 11, 12), "丙");
  EXPECT_EQ(Content(render, 12, 13), "末尾\n");
  std::string result = "prefix:";
  render->GetContentByCharPos(&result, 8, 9);
  EXPECT_EQ(result, "prefix:公式：x²");
}

TEST_F(MarkdownRenderAltTextTest, ParagraphsKeepSeparateLocalReplacementData) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutNode group(context_.get());
  auto prefix_text = tttext::Paragraph::Create();
  AppendText(prefix_text.get(), "开");
  MarkdownLayoutParagraph prefix(context_.get(), std::move(prefix_text));
  auto text = AltTextParagraph("A", "B");
  AppendShape(text.get());
  AppendText(text.get(), "C");
  MarkdownLayoutParagraph paragraph(context_.get(), std::move(text));
  MarkdownLayoutParagraph sibling(context_.get(), AltTextParagraph("Z", "Y"));
  root.AppendChild(&prefix);
  root.AppendChild(&group);
  group.AppendChild(&paragraph);
  root.AppendChild(&sibling);
  paragraph.SetShapeRunAltString(1, "paragraph");
  paragraph.SetShapeRunAltString(3, "end");
  sibling.SetShapeRunAltString(1, "sibling");
  Layout(&root);
  auto* render = owner_.GetRoot();
  auto* render_group = render->GetFirstChild()->GetNext();
  auto* render_paragraph =
      static_cast<MarkdownRenderParagraph*>(render_group->GetFirstChild());

  EXPECT_EQ(Content(render), "开\nAparagraphBendC\nZsiblingY\n");
  EXPECT_EQ(Content(render_paragraph, 9, 10), "paragraph");
  EXPECT_EQ(Content(render->GetLastChild(), 14, 15), "sibling");
  render_paragraph->ClearShapeRunAltStrings();
  EXPECT_EQ(Content(render_paragraph, 9, 10),
            paragraph.GetParagraph()->GetContentString(1, 1));
  EXPECT_EQ(Content(render->GetLastChild(), 14, 15), "sibling");
  EXPECT_EQ(paragraph.GetShapeRunAltStrings()[0].second, "paragraph");
}

TEST_F(MarkdownRenderAltTextTest, HandoffCopiesDataWithoutSharingLaterChanges) {
  MarkdownLayoutParagraph layout(context_.get(), AltTextParagraph(""));
  layout.SetShapeRunAltString(0, "old");
  Layout(&layout);
  auto* first = owner_.GetRoot();
  layout.RemoveLastShapeRunAltString(0);
  layout.SetShapeRunAltString(0, "new");
  MarkdownRenderNodeOwner second_owner;
  auto* second = static_cast<MarkdownRenderParagraph*>(
      layout.TakeRenderTree(&second_owner));

  EXPECT_EQ(Content(first), "old\n");
  EXPECT_EQ(Content(second), "new\n");
  second->RemoveLastShapeRunAltString(0);
  second->SetShapeRunAltString(0, "render");
  layout.ClearShapeRunAltStrings();
  EXPECT_EQ(Content(first), "old\n");
  EXPECT_EQ(Content(second), "render\n");
  EXPECT_TRUE(layout.GetShapeRunAltStrings().empty());
}

TEST_F(MarkdownRenderAltTextTest,
       TableCopyKeepsSpacesAndRowBreaksWithEmptyAlt) {
  MarkdownLayoutTable table(context_.get());
  MarkdownLayoutTableRow first_row(context_.get());
  MarkdownLayoutTableRow second_row(context_.get());
  MarkdownLayoutTableCell empty_cell(context_.get());
  MarkdownLayoutTableCell image_cell(context_.get());
  MarkdownLayoutTableCell formula_cell(context_.get());
  MarkdownLayoutTableCell text_cell(context_.get());
  MarkdownLayoutParagraph empty(context_.get(), AltTextParagraph(""));
  MarkdownLayoutParagraph image(context_.get(), AltTextParagraph(""));
  MarkdownLayoutParagraph formula(context_.get(), AltTextParagraph("", "B"));
  auto plain = tttext::Paragraph::Create();
  AppendText(plain.get(), "C");
  MarkdownLayoutParagraph text(context_.get(), std::move(plain));
  table.AppendChild(&first_row);
  table.AppendChild(&second_row);
  first_row.AppendChild(&empty_cell);
  first_row.AppendChild(&image_cell);
  second_row.AppendChild(&formula_cell);
  second_row.AppendChild(&text_cell);
  empty_cell.AppendChild(&empty);
  image_cell.AppendChild(&image);
  formula_cell.AppendChild(&formula);
  text_cell.AppendChild(&text);
  empty.SetShapeRunAltString(0, "");
  image.SetShapeRunAltString(0, "image");
  formula.SetShapeRunAltString(0, "formula");
  Layout(&table);

  EXPECT_EQ(Content(owner_.GetRoot()), " image\nformulaB C\n");
  EXPECT_EQ(table.GetLineTexts(),
            (std::vector<std::string>{" image", "formulaB C"}));
}

TEST_F(MarkdownRenderAltTextTest,
       CopyUsesLaidOutRangeAndIncludesScrolledContent) {
  auto text = AltTextParagraph("A", "B");
  AppendShape(text.get());
  AppendText(text.get(), "C");
  MarkdownLayoutParagraph layout(context_.get(), std::move(text));
  layout.SetShapeRunAltString(1, "visible");
  layout.SetShapeRunAltString(3, "hidden");
  Layout(&layout, 30, 1);

  ASSERT_EQ(owner_.GetRoot()->GetCharCount(), 3);
  EXPECT_EQ(Content(owner_.GetRoot(), 7, 12), "AvisibleB");
  owner_.Clear();
  layout.SetScrollX(true);
  Layout(&layout, 20);
  ASSERT_TRUE(owner_.GetRoot()->SetScrollXOffset(-20));
  EXPECT_EQ(Content(owner_.GetRoot()), "AvisibleBhiddenC\n");
}

TEST_F(MarkdownRenderAltTextTest,
       ParagraphDataSurvivesLayoutOwnerClearAndRenderMoves) {
  MarkdownLayoutNodeOwner layout_owner;
  auto* root = layout_owner.CreateNode(context_.get());
  auto* paragraph = layout_owner.CreateNode<MarkdownLayoutParagraph>(
      context_.get(), AltTextParagraph("A", "B"));
  root->AppendChild(paragraph);
  std::string alt_text = "retained";
  paragraph->SetShapeRunAltString(1, alt_text);
  Layout(root);
  layout_owner.Clear();
  alt_text = "changed";
  auto* render = owner_.GetRoot();
  render->SetPosition({100, 200});
  render->GetFirstChild()->SetPosition({30, 40});

  EXPECT_EQ(Content(render), "AretainedB\n");
  EXPECT_EQ(Content(render->GetFirstChild(), 8, 9), "retained");
}

}  // namespace
}  // namespace serval::markdown
