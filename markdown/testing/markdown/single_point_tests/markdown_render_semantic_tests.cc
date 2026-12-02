// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_node_owner.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/layout/markdown_layout_node_owner.h"
#include "markdown/layout/markdown_layout_paragraph.h"
#include "markdown/style/markdown_style_reader.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"

namespace serval::markdown {
namespace {

std::unique_ptr<tttext::Paragraph> SemanticText(const char* content) {
  auto paragraph = tttext::Paragraph::Create();
  tttext::Style style;
  style.SetTextSize(10);
  paragraph->AddTextRun(&style, content);
  return paragraph;
}

class SemanticImage : public MarkdownDrawable {
 public:
  void Draw(tttext::ICanvasHelper*, float, float) override {}

 protected:
  MeasureResult OnMeasure(MeasureSpec) override {
    return {.width_ = 10, .height_ = 8, .baseline_ = 6};
  }
};

std::unique_ptr<tttext::Paragraph> TextWithImage(
    const std::shared_ptr<SemanticImage>& image) {
  auto paragraph = SemanticText("abc");
  tttext::Style style;
  style.SetTextSize(10);
  paragraph->AddShapeRun(&style, image, false);
  paragraph->AddTextRun(&style, "defghi");
  return paragraph;
}

class MarkdownRenderSemanticTest : public ::testing::Test {
 protected:
  void Layout(MarkdownLayoutNode* layout, float width = 100,
              int32_t max_lines = 100) {
    layout->Layout({.width = width,
                    .width_mode = tttext::LayoutMode::kAtMost,
                    .height = 200,
                    .height_mode = tttext::LayoutMode::kAtMost,
                    .max_lines = max_lines});
    layout->Align({.absolute_position = {10, 20}, .absolute_char_pos = 7});
    layout->TakeRenderTree(&owner_);
  }
  RectF Bounds(int32_t start, int32_t end,
               MarkdownRenderNode::RectType type =
                   MarkdownRenderNode::RectType::kSelection) {
    std::vector<RectF> result;
    owner_.GetRoot()->GetSelectionRectByCharPos(
        &result, start, end, type,
        MarkdownRenderNode::RectCoordinate::kAbsolute);
    EXPECT_EQ(result.size(), 1u);
    return result.empty() ? RectF{} : result.front();
  }
  PointF Center(const RectF& rect) {
    return {rect.GetLeft() + rect.GetWidth() / 2,
            rect.GetTop() + rect.GetHeight() / 2};
  }
  PointF LocalCenter(const RectF& rect) {
    return Center(rect) - owner_.GetRoot()->GetAbsolutePosition();
  }
  RectF Around(PointF point) {
    return RectF::MakeLTWH(point.x_ - 0.5f, point.y_ - 0.5f, 1, 1);
  }

  std::shared_ptr<MarkdownContext> context_ =
      testing::CreateTestMarkdownSharedContext();
  MarkdownRenderNodeOwner owner_;
};

TEST(MarkdownSourceMapTest, ResolvesGapsAndSharedBoundariesInBothDirections) {
  using Boundary = MarkdownSourceMap::Boundary;
  MarkdownSourceMap map;
  EXPECT_EQ(map.MarkdownOffsetToCharOffset(7), 0);
  map.AddMapping({2, 4}, {7, 9});
  map.AddMapping({7, 14}, {11, 12});
  map.AddMapping({14, 16}, {14, 16});
  EXPECT_EQ(map.MarkdownOffsetToCharOffset(-1, Boundary::kExclusive), 7);
  EXPECT_EQ(map.MarkdownOffsetToCharOffset(3), 8);
  EXPECT_EQ(map.MarkdownOffsetToCharOffset(4), 11);
  EXPECT_EQ(map.MarkdownOffsetToCharOffset(4, Boundary::kExclusive), 9);
  const auto gap = map.MarkdownRangeToCharRange({4, 6});
  EXPECT_EQ(gap.start_, 11);
  EXPECT_EQ(gap.end_, 11);
  EXPECT_EQ(map.CharOffsetToMarkdownOffset(10), 7);
  EXPECT_EQ(map.CharOffsetToMarkdownOffset(10, Boundary::kExclusive), 4);
  EXPECT_EQ(map.MarkdownOffsetToCharOffset(13), 12);
  EXPECT_EQ(map.MarkdownOffsetToCharOffset(14, Boundary::kExclusive), 14);
  EXPECT_EQ(map.CharOffsetToMarkdownOffset(15), 15);
  EXPECT_EQ(map.MarkdownOffsetToCharOffset(100), 16);
  EXPECT_EQ(map.CharOffsetToMarkdownOffset(100), 16);
}

TEST_F(MarkdownRenderSemanticTest, ResolvesSourceAttachmentsAgainstNodeOrigin) {
  MarkdownLayoutParagraph layout(context_.get(), SemanticText("abcdefghij"));
  Layout(&layout, 20, 1);
  auto* root = owner_.GetRoot();
  ASSERT_EQ(root->GetCharCount(), 2);
  MarkdownSourceMap map;
  map.AddMapping({3, 4}, {6, 7});
  map.AddMapping({8, 14}, {7, 8});
  map.AddMapping({18, 21}, {9, 12});
  owner_.SetSourceMap(std::move(map));
  auto attributes = Value::MakeArray();
  ValueMap source;
  source["indexType"] = Value::MakeString("source");
  source["startIndex"] = Value::MakeInt(0);
  source["endIndex"] = Value::MakeInt(16);
  source["id"] = Value::MakeString("mark");
  attributes->AsArray().push_back(Value::MakeMap(std::move(source)));
  ValueMap parsed;
  parsed["startIndex"] = Value::MakeInt(-2);
  parsed["endIndex"] = Value::MakeInt(-1);
  attributes->AsArray().push_back(Value::MakeMap(std::move(parsed)));
  root->SetAttachments(MarkdownStyleReader::ReadTextAttachments(
      attributes.get(), owner_.GetSourceMap(), nullptr, context_.get(),
      root->GetAbsoluteCharPos()));

  const auto& attachments = root->GetAttachments();
  ASSERT_EQ(attachments.size(), 2u);
  EXPECT_EQ(attachments[0]->index_type_, CharIndexType::kParsedContent);
  EXPECT_EQ(attachments[0]->start_index_, 0);
  EXPECT_EQ(attachments[0]->end_index_, 1);
  EXPECT_EQ(attachments[1]->start_index_, -2);
  EXPECT_EQ(attachments[1]->end_index_, -1);
  EXPECT_EQ(root->GetAttachmentByPoint(LocalCenter(Bounds(7, 8))),
            attachments[0].get());
  EXPECT_EQ(root->GetAttachmentByPoint(LocalCenter(Bounds(8, 9))), nullptr);
  EXPECT_EQ(owner_.GetSourceMap().MarkdownOffsetToCharOffset(20), 11);
}

TEST_F(MarkdownRenderSemanticTest, RegistersMetadataWithoutLayoutReferences) {
  auto image = std::make_shared<SemanticImage>();
  std::weak_ptr<MarkdownDrawable> weak = image;
  owner_.AddLink({"link", "label", {7, 9}});
  owner_.AddImage({"image", 8, image});
  owner_.AddImage({"image", 10, image});
  image.reset();

  ASSERT_EQ(owner_.GetLinks().size(), 1u);
  EXPECT_EQ(owner_.GetLinks()[0].content_, "label");
  EXPECT_EQ(owner_.GetLinks()[0].char_range_.end_, 9);
  EXPECT_EQ(owner_.GetImages().size(), 2u);
  EXPECT_EQ(owner_.GetAllImageUrl(),
            (std::vector<std::string>{"image", "image"}));
  EXPECT_FALSE(weak.expired());
  EXPECT_EQ(owner_.GetLinkByTouchPosition({}), nullptr);
  EXPECT_EQ(owner_.GetImageByTouchPosition({}), nullptr);
  EXPECT_TRUE(owner_.GetLinksByViewRect(RectF::MakeWH(100, 100)).empty());
  EXPECT_TRUE(owner_.GetImageByViewRect(RectF::MakeWH(100, 100)).empty());

  owner_.ClearSemanticData();
  EXPECT_TRUE(weak.expired());
  EXPECT_TRUE(owner_.GetLinks().empty());
  EXPECT_TRUE(owner_.GetImages().empty());
}

TEST_F(MarkdownRenderSemanticTest, TouchUsesExclusiveRangesAndInsertionOrder) {
  auto image = std::make_shared<SemanticImage>();
  MarkdownLayoutParagraph layout(context_.get(), TextWithImage(image));
  Layout(&layout);
  owner_.AddLink({"first", "linked image", {9, 11}});
  owner_.AddLink({"overlap", "image", {10, 11}});
  owner_.AddImage({"image", 10, image});
  owner_.AddImage({"overlap", 10, image});

  const auto image_rect =
      Bounds(10, 11, MarkdownRenderNode::RectType::kCharBounding);
  const auto image_point = LocalCenter(image_rect);
  EXPECT_EQ(owner_.GetLinkByTouchPosition(image_point), &owner_.GetLinks()[0]);
  EXPECT_EQ(owner_.GetImageByTouchPosition(image_point),
            &owner_.GetImages()[0]);
  EXPECT_EQ(owner_.GetLinkByTouchPosition(LocalCenter(Bounds(9, 10))),
            &owner_.GetLinks()[0]);
  EXPECT_EQ(owner_.GetLinkByTouchPosition(LocalCenter(Bounds(8, 9))), nullptr);
  EXPECT_EQ(owner_.GetLinkByTouchPosition(LocalCenter(Bounds(11, 12))),
            nullptr);
  EXPECT_EQ(owner_.GetImageByTouchPosition(LocalCenter(Bounds(11, 12))),
            nullptr);
  EXPECT_EQ(owner_.GetLinkByTouchPosition({-100, -100}), nullptr);
  EXPECT_EQ(owner_.GetImageByTouchPosition({1000, 1000}), nullptr);
  // The legacy lookup matches the nearest character without testing its bounds.
  const PointF outside_point{image_point.x_, -100};
  EXPECT_EQ(owner_.GetLinkByTouchPosition(outside_point),
            &owner_.GetLinks()[0]);
  EXPECT_EQ(owner_.GetImageByTouchPosition(outside_point),
            &owner_.GetImages()[0]);

  owner_.GetRoot()->SetPosition({100, 200});
  EXPECT_EQ(owner_.GetImageByTouchPosition(image_point),
            &owner_.GetImages()[0]);
  EXPECT_TRUE(owner_.GetImageByViewRect(image_rect).empty());
  EXPECT_EQ(owner_.GetImageByViewRect(
                Bounds(10, 11, MarkdownRenderNode::RectType::kCharBounding)),
            (std::vector<const MarkdownRenderNodeOwner::Image*>{
                &owner_.GetImages()[0], &owner_.GetImages()[1]}));
}

TEST_F(MarkdownRenderSemanticTest, RectQueriesUseCornerCharacterRange) {
  auto image = std::make_shared<SemanticImage>();
  MarkdownLayoutParagraph layout(context_.get(), TextWithImage(image));
  Layout(&layout, 30);
  owner_.AddLink({"wrapped", "bc image d", {8, 12}});
  owner_.AddImage({"image", 10, image});

  const auto first_line = Around(Center(Bounds(8, 9)));
  const auto second_line = Around(Center(Bounds(11, 12)));
  EXPECT_EQ(owner_.GetLinksByViewRect(first_line).size(), 1u);
  EXPECT_EQ(owner_.GetLinksByViewRect(second_line).size(), 1u);
  EXPECT_TRUE(owner_.GetLinksByViewRect(Around(Center(Bounds(7, 8)))).empty());
  EXPECT_TRUE(
      owner_.GetLinksByViewRect(Around(Center(Bounds(12, 13)))).empty());
  // A rectangle outside the text still spans the nearest corner characters.
  const auto outside = RectF::MakeLTRB(1000, Center(Bounds(8, 9)).y_, 1001,
                                       Center(Bounds(11, 12)).y_);
  EXPECT_EQ(owner_.GetLinksByViewRect(outside).size(), 1u);
  EXPECT_EQ(owner_.GetImageByViewRect(outside).size(), 1u);
  // Coincident corners select a character, as in the old Document queries.
  const auto link_point = Center(Bounds(8, 9));
  EXPECT_EQ(owner_
                .GetLinksByViewRect(
                    RectF::MakeLTWH(link_point.x_, link_point.y_, 0, 0))
                .size(),
            1u);
  const auto image_point = Center(Bounds(10, 11));
  EXPECT_EQ(owner_
                .GetImageByViewRect(
                    RectF::MakeLTWH(image_point.x_, image_point.y_, 0, 0))
                .size(),
            1u);
}

TEST_F(MarkdownRenderSemanticTest, GlobalRangesFollowMovedParagraphs) {
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutParagraph first(context_.get(), SemanticText("ab"));
  MarkdownLayoutParagraph second(context_.get(), SemanticText("甲乙丙丁"));
  root.AppendChild(&first);
  root.AppendChild(&second);
  Layout(&root);
  owner_.AddLink({"crossing", "b甲乙", {8, 11}});
  auto* child = owner_.GetRoot()->GetLastChild();
  ASSERT_EQ(child->GetAbsoluteCharPos(), 9);
  const auto old_rect = Bounds(9, 10);
  child->SetPosition({50, 40});

  EXPECT_EQ(owner_.GetLinksByViewRect(old_rect).size(), 1u);
  EXPECT_EQ(owner_.GetLinksByViewRect(Around(Center(Bounds(9, 10)))).size(),
            1u);
  EXPECT_EQ(owner_.GetLinkByTouchPosition(LocalCenter(Bounds(10, 11))),
            &owner_.GetLinks()[0]);
  EXPECT_EQ(owner_.GetLinkByTouchPosition(LocalCenter(Bounds(11, 12))),
            nullptr);
  EXPECT_EQ(owner_.GetLinkByTouchPosition(LocalCenter(Bounds(8, 9))),
            &owner_.GetLinks()[0]);
}

TEST_F(MarkdownRenderSemanticTest, QueriesUseTreeHitTestingAfterScrollAndMove) {
  auto image = std::make_shared<SemanticImage>();
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutNode scroller(context_.get());
  MarkdownLayoutParagraph paragraph(context_.get(), TextWithImage(image));
  root.SetScrollX(true);
  scroller.SetScrollX(true);
  root.AppendChild(&scroller);
  scroller.AppendChild(&paragraph);
  Layout(&root, 40);
  auto* render = owner_.GetRoot();
  auto* scroll = render->GetFirstChild();
  render->SetSize({40, 20});
  scroll->SetBounds(RectF::MakeLTWH(5, 3, 30, 15));
  ASSERT_TRUE(render->SetScrollXOffset(-10));
  ASSERT_TRUE(scroll->SetScrollXOffset(-20));
  owner_.AddLink({"hidden", "ab", {7, 9}});
  owner_.AddLink({"visible", "image", {10, 11}});
  owner_.AddImage({"image", 10, image});
  const auto view = RectF::MakeLTWH(10, 20, 40, 20);

  EXPECT_EQ(owner_.GetLinksByViewRect(view),
            (std::vector<const MarkdownRenderNodeOwner::Link*>{
                &owner_.GetLinks()[1]}));
  EXPECT_EQ(owner_.GetImageByViewRect(view).size(), 1u);
  const auto point =
      LocalCenter(Bounds(10, 11, MarkdownRenderNode::RectType::kCharBounding));
  EXPECT_EQ(owner_.GetImageByTouchPosition(point), &owner_.GetImages()[0]);
  EXPECT_EQ(owner_.GetLinkByTouchPosition(point), &owner_.GetLinks()[1]);
  EXPECT_EQ(owner_.GetLinkByTouchPosition({-1, point.y_}), nullptr);
  EXPECT_EQ(owner_.GetImageByTouchPosition({-1, point.y_}), nullptr);

  // Moving outside an ancestor keeps the legacy nearest-character lookup.
  scroll->SetPosition({5, 50});
  EXPECT_EQ(owner_.GetLinksByViewRect(RectF::MakeWH(1000, 1000)),
            (std::vector<const MarkdownRenderNodeOwner::Link*>{
                &owner_.GetLinks()[1]}));
  EXPECT_EQ(owner_.GetImageByViewRect(RectF::MakeWH(1000, 1000)).size(), 1u);
  EXPECT_EQ(owner_.GetImageByTouchPosition(point), &owner_.GetImages()[0]);
  EXPECT_EQ(owner_.GetLinkByTouchPosition(point), &owner_.GetLinks()[1]);
  EXPECT_EQ(owner_.GetLinks().size(), 2u);
  EXPECT_EQ(owner_.GetAllImageUrl(), (std::vector<std::string>{"image"}));
}

TEST_F(MarkdownRenderSemanticTest, QueriesUseTruncatedTreeCharacterRange) {
  auto image = std::make_shared<SemanticImage>();
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutParagraph first(context_.get(), SemanticText("abcdef"));
  MarkdownLayoutParagraph hidden(context_.get(), TextWithImage(image));
  root.AppendChild(&first);
  root.AppendChild(&hidden);
  Layout(&root, 30, 1);
  ASSERT_EQ(owner_.GetRoot()->GetChildCount(), 1);
  ASSERT_EQ(owner_.GetRoot()->GetCharCount(), 3);
  owner_.AddLink({"partial", "bcdef", {8, 13}});
  owner_.AddLink({"truncated", "def", {10, 13}});
  owner_.AddLink({"omitted", "image", {16, 17}});
  owner_.AddImage({"omitted", 16, image});

  const auto view = RectF::MakeWH(1000, 1000);
  EXPECT_EQ(owner_.GetLinksByViewRect(view),
            (std::vector<const MarkdownRenderNodeOwner::Link*>{
                &owner_.GetLinks()[0]}));
  EXPECT_TRUE(owner_.GetImageByViewRect(view).empty());
  EXPECT_EQ(owner_.GetLinkByTouchPosition(LocalCenter(Bounds(9, 10))),
            &owner_.GetLinks()[0]);
  EXPECT_EQ(owner_.GetLinkByTouchPosition({35, 5}), &owner_.GetLinks()[0]);
  EXPECT_EQ(owner_.GetImages().size(), 1u);
}

TEST_F(MarkdownRenderSemanticTest, OwnerKeepsImageAndQueriesAfterLayoutClear) {
  auto image = std::make_shared<SemanticImage>();
  std::weak_ptr<MarkdownDrawable> weak = image;
  MarkdownLayoutNodeOwner layout_owner;
  auto* paragraph = layout_owner.CreateNode<MarkdownLayoutParagraph>(
      context_.get(), TextWithImage(image));
  Layout(paragraph);
  owner_.AddLink({"link", "image", {10, 11}});
  owner_.AddImage({"image", 10, image});
  const auto point =
      LocalCenter(Bounds(10, 11, MarkdownRenderNode::RectType::kCharBounding));
  layout_owner.Clear();
  image.reset();

  ASSERT_FALSE(weak.expired());
  EXPECT_EQ(owner_.GetImageByTouchPosition(point), &owner_.GetImages()[0]);
  EXPECT_EQ(owner_.GetLinkByTouchPosition(point), &owner_.GetLinks()[0]);
  EXPECT_EQ(owner_.GetImageByViewRect(RectF::MakeWH(1000, 1000)).size(), 1u);
  owner_.Clear();
  EXPECT_TRUE(weak.expired());
  EXPECT_EQ(owner_.GetRoot(), nullptr);
  EXPECT_EQ(owner_.GetNodeCount(), 0u);
  EXPECT_TRUE(owner_.GetLinks().empty());
  EXPECT_TRUE(owner_.GetImages().empty());
}

}  // namespace
}  // namespace serval::markdown
