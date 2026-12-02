// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_node.h"

#include <memory>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/layout/markdown_layout_list_item.h"
#include "markdown/layout/markdown_layout_node_owner.h"
#include "markdown/layout/markdown_layout_paragraph.h"
#include "markdown/render/markdown_render_node_owner.h"
#include "markdown/render/markdown_render_paragraph.h"
#include "testing/markdown/mock_platform/markdown_tests_platform.h"
#include "testing/markdown/mock_platform/mock_markdown_canvas.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"

namespace serval::markdown {
namespace {

template <typename T, typename = void>
struct HasRender : std::false_type {};
template <typename T>
struct HasRender<T, std::void_t<decltype(&T::Render)>> : std::true_type {};
template <typename T, typename = void>
struct HasLayout : std::false_type {};
template <typename T>
struct HasLayout<T, std::void_t<decltype(&T::Layout)>> : std::true_type {};
template <typename T, typename = void>
struct HasAlign : std::false_type {};
template <typename T>
struct HasAlign<T, std::void_t<decltype(&T::Align)>> : std::true_type {};
static_assert(!HasRender<MarkdownLayoutNode>::value);
static_assert(!HasLayout<MarkdownRenderNode>::value);
static_assert(HasAlign<MarkdownLayoutNode>::value);
static_assert(!HasAlign<MarkdownRenderNode>::value);
static_assert(!std::is_base_of_v<MarkdownLayoutNode, MarkdownRenderNode>);
static_assert(!std::is_base_of_v<MarkdownRenderNode, MarkdownLayoutNode>);

std::unique_ptr<tttext::Paragraph> MakeRenderText(const char* content) {
  auto paragraph = tttext::Paragraph::Create();
  tttext::Style style;
  style.SetTextSize(10);
  paragraph->AddTextRun(&style, content);
  return paragraph;
}

class InspectLayoutParagraph : public MarkdownLayoutParagraph {
 public:
  using MarkdownLayoutParagraph::MarkdownLayoutParagraph;
  const tttext::LayoutRegion* GetRegion() const { return layout_region_.get(); }
  std::weak_ptr<tttext::LayoutRegion> GetRegionWeak() const {
    return layout_region_;
  }
  const tttext::TTTextContext* GetTextContext() const { return &text_context_; }
};

class OwnedMarker : public MarkdownDrawable {
 public:
  void Draw(tttext::ICanvasHelper*, float, float) override { ++draw_count; }
  int draw_count{0};

 protected:
  MeasureResult OnMeasure(MeasureSpec) override {
    return {.width_ = 6, .height_ = 8, .baseline_ = 6};
  }
};

class MarkdownRenderTreeTest : public ::testing::Test {
 protected:
  void Layout(MarkdownLayoutNode* node, float width = 40, int max_lines = 100) {
    node->Layout({.width = width,
                  .width_mode = tttext::LayoutMode::kAtMost,
                  .height = 200,
                  .height_mode = tttext::LayoutMode::kAtMost,
                  .max_lines = max_lines});
  }
  std::string Content(MarkdownRenderNode* node) {
    std::string result;
    node->GetContentByCharPos(&result, 0, node->GetCharCount());
    return result;
  }
  void Render(MarkdownRenderNode* node) {
    canvas_.StartPaint();
    node->Render({.canvas = &canvas_, .cursor = nullptr});
    canvas_.EndPaint();
  }
  std::shared_ptr<MarkdownContext> context_ =
      testing::CreateTestMarkdownSharedContext();
  testing::MockMarkdownResourceLoader loader_;
  testing::MockMarkdownCanvas canvas_{&loader_};
};

TEST_F(MarkdownRenderTreeTest, SharesRegionWithoutConsumingLayoutContext) {
  InspectLayoutParagraph layout(context_.get(), MakeRenderText("abcd"));
  const auto* text_context = layout.GetTextContext();
  Layout(&layout);
  const auto* region = layout.GetRegion();
  ASSERT_NE(region, nullptr);
  const auto* paragraph = layout.GetParagraph();

  MarkdownRenderNodeOwner render_owner;
  auto* retained = render_owner.CreateNode();
  retained->SetSign(900);
  auto* render = layout.TakeRenderTree(&render_owner);

  ASSERT_EQ(render_owner.GetNodeCount(), 2u);
  EXPECT_EQ(render_owner.GetRoot(), render);
  EXPECT_EQ(retained->GetSign(), 900);
  EXPECT_EQ(layout.GetRegion(), region);
  EXPECT_EQ(layout.GetTextContext(), text_context);
  EXPECT_EQ(layout.GetParagraph(), paragraph);
  EXPECT_EQ(static_cast<MarkdownRenderParagraph*>(render)->GetParagraph(),
            paragraph);
  EXPECT_EQ(Content(render), "abcd\n");
}

TEST_F(MarkdownRenderTreeTest, RenderOwnerSurvivesLayoutOwnerClear) {
  std::unique_ptr<MarkdownRenderNodeOwner> render_owner;
  MarkdownRenderNode* render = nullptr;
  {
    MarkdownLayoutNodeOwner layout_owner;
    auto* root = layout_owner.CreateNode(context_.get());
    auto* first = layout_owner.CreateNode<MarkdownLayoutParagraph>(
        context_.get(), MakeRenderText("ab"));
    auto* second = layout_owner.CreateNode<MarkdownLayoutParagraph>(
        context_.get(), MakeRenderText("cd"));
    root->SetSign(100);
    first->SetSign(300);
    second->SetSign(200);
    layout_owner.SetRoot(root);
    root->AppendChild(first);
    root->AppendChild(second);
    Layout(root);
    render_owner = std::make_unique<MarkdownRenderNodeOwner>();
    render = root->TakeRenderTree(render_owner.get());
    EXPECT_EQ(layout_owner.GetNodeCount(), 3u);
    EXPECT_EQ(render_owner->GetNodeCount(), 3u);
    ASSERT_EQ(render->GetChildCount(), 2);
    EXPECT_EQ(render->GetSign(), 100);
    EXPECT_EQ(render->GetFirstChild()->GetSign(), 300);
    EXPECT_EQ(render->GetLastChild()->GetSign(), 200);
    EXPECT_EQ(render->GetFirstChild()->GetParent(), render);
    EXPECT_NE(static_cast<const void*>(render->GetFirstChild()),
              static_cast<const void*>(first));
    root->RemoveChild(first);
    second->SetSign(999);
    EXPECT_EQ(render->GetLastChild()->GetSign(), 200);
    render->GetFirstChild()->SetSign(700);
    EXPECT_EQ(first->GetSign(), 300);
    second->UpdateLayoutRect(RectF::MakeLTWH(100, 200, 300, 400));
    EXPECT_EQ(render->GetChildCount(), 2);
    EXPECT_FLOAT_EQ(render->GetLastChild()->GetRect().GetLeft(), 0);
    layout_owner.Clear();
    EXPECT_EQ(layout_owner.GetRoot(), nullptr);
    EXPECT_EQ(layout_owner.GetNodeCount(), 0u);
    EXPECT_EQ(render_owner->GetNodeCount(), 3u);
  }

  EXPECT_EQ(Content(render), "ab\ncd\n");
  Render(render);
  EXPECT_FALSE(canvas_.GetJson().Empty());
}

TEST_F(MarkdownRenderTreeTest,
       RenderPositionAndScrollStayIndependentFromLayout) {
  MarkdownLayoutParagraph layout(context_.get(), MakeRenderText("abcdefghij"));
  layout.SetScrollX(true);
  BorderSide border{};
  border.width_ = 1;
  layout.SetBorders({border, border, border, border});
  Layout(&layout);
  const auto layout_rect = layout.GetLayoutRect();
  layout.Align({.absolute_char_pos = 7});
  auto render_owner = std::make_unique<MarkdownRenderNodeOwner>();
  auto* render = layout.TakeRenderTree(render_owner.get());
  render->SetPosition({10, 20});
  EXPECT_FLOAT_EQ(layout.GetAbsolutePosition().x_, 0);
  EXPECT_FLOAT_EQ(layout.GetAbsolutePosition().y_, 0);
  EXPECT_EQ(render->GetAbsoluteCharPos(), 7);
  ASSERT_TRUE(render->SetScrollXOffset(-20));
  EXPECT_FLOAT_EQ(render->GetScrollXOffset(), -20);
  EXPECT_FLOAT_EQ(layout.GetViewportRect().GetWidth(), 40);
  EXPECT_FLOAT_EQ(layout.GetLayoutRect().GetLeft(), layout_rect.GetLeft());
  EXPECT_FLOAT_EQ(layout.GetLayoutRect().GetTop(), layout_rect.GetTop());

  border.width_ = 9;
  layout.SetBorders({border, border, border, border});
  EXPECT_FLOAT_EQ(render->GetBorders().left_.width_, 1);
  render->SetBackground({static_cast<int32_t>(0xff123456), nullptr});
  EXPECT_EQ(render->GetBackground().background_color_, 0xff123456);
  EXPECT_FLOAT_EQ(layout.GetBorders().left_.width_, 9);
}

TEST_F(MarkdownRenderTreeTest, ReplacingLayoutParagraphKeepsOldRenderContent) {
  InspectLayoutParagraph layout(context_.get(), MakeRenderText("old"));
  const auto* text_context = layout.GetTextContext();
  Layout(&layout);
  const auto* old_region = layout.GetRegion();
  auto old_render_owner = std::make_unique<MarkdownRenderNodeOwner>();
  auto* old_render = layout.TakeRenderTree(old_render_owner.get());

  layout.SetParagraph(MakeRenderText("replacement"));
  Layout(&layout);
  auto new_render_owner = std::make_unique<MarkdownRenderNodeOwner>();
  auto* new_render = layout.TakeRenderTree(new_render_owner.get());

  EXPECT_EQ(layout.GetTextContext(), text_context);
  EXPECT_NE(layout.GetRegion(), old_region);
  EXPECT_EQ(Content(old_render), "old\n");
  EXPECT_EQ(Content(new_render), "replacement\n");
  EXPECT_EQ(old_render->GetCharCount(), 3);
  EXPECT_EQ(new_render->GetCharCount(), 11);
  Render(old_render);
  Render(new_render);
}

TEST_F(MarkdownRenderTreeTest, ListMarkerSurvivesRepeatedRenderTreeCreation) {
  auto marker = std::make_shared<OwnedMarker>();
  std::unique_ptr<MarkdownRenderNodeOwner> render_owner;
  MarkdownRenderNodeOwner second_owner;
  MarkdownRenderNode* render = nullptr;
  MarkdownRenderNode* second = nullptr;
  {
    MarkdownLayoutListItem layout(context_.get());
    MarkdownLayoutParagraph paragraph(context_.get(), MakeRenderText("ab"));
    layout.SetMarker(marker);
    layout.AppendChild(&paragraph);
    Layout(&layout);
    render_owner = std::make_unique<MarkdownRenderNodeOwner>();
    render = layout.TakeRenderTree(render_owner.get());
    second = layout.TakeRenderTree(&second_owner);
    EXPECT_EQ(layout.GetMarker(), marker);
    EXPECT_EQ(marker.use_count(), 4);
  }
  Render(render);
  Render(second);
  EXPECT_EQ(marker->draw_count, 2);
  render_owner.reset();
  EXPECT_EQ(marker.use_count(), 2);
  Render(second);
  EXPECT_EQ(marker->draw_count, 3);
  second_owner.Clear();
  EXPECT_EQ(marker.use_count(), 1);
}

TEST_F(MarkdownRenderTreeTest, RepeatedTreesShareRegionAndOwnIndependentState) {
  MarkdownRenderNodeOwner first_owner;
  MarkdownRenderNodeOwner second_owner;
  MarkdownRenderNode* first = nullptr;
  MarkdownRenderNode* second = nullptr;
  std::weak_ptr<tttext::LayoutRegion> region;
  {
    MarkdownLayoutNodeOwner layout_owner;
    auto* root = layout_owner.CreateNode(context_.get());
    auto* paragraph = layout_owner.CreateNode<InspectLayoutParagraph>(
        context_.get(), MakeRenderText("abcdefghij"));
    paragraph->SetScrollX(true);
    paragraph->SetSign(42);
    root->AppendChild(paragraph);
    layout_owner.SetRoot(root);
    Layout(root);
    region = paragraph->GetRegionWeak();

    first = root->TakeRenderTree(&first_owner);
    second = root->TakeRenderTree(&second_owner);

    ASSERT_NE(first, second);
    ASSERT_NE(first->GetFirstChild(), second->GetFirstChild());
    ASSERT_EQ(first_owner.GetNodeCount(), 2u);
    ASSERT_EQ(second_owner.GetNodeCount(), 2u);
    EXPECT_EQ(first->GetFirstChild()->GetSign(), 42);
    EXPECT_EQ(second->GetFirstChild()->GetSign(), 42);
    ASSERT_TRUE(first->GetFirstChild()->SetScrollXOffset(-20));
    EXPECT_FLOAT_EQ(second->GetFirstChild()->GetScrollXOffset(), 0);
    EXPECT_EQ(Content(first), "abcdefghij\n");
    EXPECT_EQ(Content(second), "abcdefghij\n");
    layout_owner.Clear();
  }
  EXPECT_FALSE(region.expired());
  Render(first);
  Render(second);
  first_owner.Clear();
  EXPECT_FALSE(region.expired());
  EXPECT_EQ(Content(second), "abcdefghij\n");
  Render(second);
  second_owner.Clear();
  EXPECT_TRUE(region.expired());
}

TEST_F(MarkdownRenderTreeTest, ExcludesChildrenRejectedByTruncation) {
  MarkdownLayoutNode layout(context_.get());
  MarkdownLayoutParagraph first(context_.get(), MakeRenderText("first"));
  MarkdownLayoutParagraph hidden(context_.get(), MakeRenderText("hidden"));
  layout.SetSign(81);
  first.SetSign(42);
  hidden.SetSign(17);
  layout.AppendChild(&first);
  layout.AppendChild(&hidden);
  Layout(&layout, 200, 1);
  ASSERT_FALSE(hidden.HasLayout());

  auto render_owner = std::make_unique<MarkdownRenderNodeOwner>();
  auto* render = layout.TakeRenderTree(render_owner.get());

  EXPECT_EQ(render->GetChildCount(), 1);
  EXPECT_EQ(render_owner->GetNodeCount(), 2u);
  EXPECT_EQ(render->GetSign(), 81);
  EXPECT_EQ(render->GetFirstChild()->GetSign(), 42);
  EXPECT_EQ(Content(render), "first\n");
}

TEST_F(MarkdownRenderTreeTest, LayoutThreadCanBuildWhileOldRenderTreeDraws) {
  MarkdownLayoutParagraph layout(context_.get(), MakeRenderText("published"));
  Layout(&layout);
  auto published_owner = std::make_unique<MarkdownRenderNodeOwner>();
  auto* published = layout.TakeRenderTree(published_owner.get());

  auto next_owner = std::make_unique<MarkdownRenderNodeOwner>();
  std::thread layout_thread([&] {
    MarkdownLayoutParagraph replacement(context_.get(), MakeRenderText("next"));
    Layout(&replacement);
    replacement.TakeRenderTree(next_owner.get());
  });
  for (int i = 0; i < 10; ++i) {
    Render(published);
  }
  layout_thread.join();
  auto* next = next_owner->GetRoot();
  ASSERT_NE(next, nullptr);

  EXPECT_EQ(Content(published), "published\n");
  EXPECT_EQ(Content(next), "next\n");
  Render(next);
}

TEST_F(MarkdownRenderTreeTest,
       CopiesLayoutAlignmentIntoIndependentRenderState) {
  MarkdownLayoutNode layout(context_.get());
  MarkdownLayoutParagraph first(context_.get(), MakeRenderText("ab"));
  MarkdownLayoutParagraph second(context_.get(), MakeRenderText("cd"));
  first.SetMargins({7, 5, 0, 0});
  layout.AppendChild(&first);
  layout.AppendChild(&second);
  Layout(&layout, 200);
  layout.Align({.absolute_position = {10, 20}, .absolute_char_pos = 7});
  MarkdownRenderNodeOwner owner;
  auto* render = layout.TakeRenderTree(&owner);

  EXPECT_FLOAT_EQ(render->GetPosition().x_, 10);
  EXPECT_FLOAT_EQ(render->GetPosition().y_, 20);
  EXPECT_FLOAT_EQ(render->GetFirstChild()->GetAbsolutePosition().x_, 17);
  EXPECT_FLOAT_EQ(render->GetFirstChild()->GetAbsolutePosition().y_, 25);
  EXPECT_EQ(render->GetFirstChild()->GetAbsoluteCharPos(), 7);
  EXPECT_EQ(render->GetLastChild()->GetAbsoluteCharPos(), 9);
  layout.Align({.absolute_position = {100, 200}, .absolute_char_pos = 70});
  EXPECT_FLOAT_EQ(render->GetAbsolutePosition().x_, 10);
  EXPECT_EQ(render->GetAbsoluteCharPos(), 7);
  EXPECT_EQ(render->GetLastChild()->GetAbsoluteCharPos(), 9);
}

TEST_F(MarkdownRenderTreeTest, SetPositionUpdatesDrawingHitAndSelection) {
  MarkdownLayoutNode layout(context_.get());
  MarkdownLayoutNode group(context_.get());
  MarkdownLayoutParagraph paragraph(context_.get(), MakeRenderText("ab"));
  group.SetMargins({3, 4, 0, 0});
  paragraph.SetMargins({5, 6, 0, 0});
  group.AppendChild(&paragraph);
  layout.AppendChild(&group);
  Layout(&layout, 200);
  layout.Align({.absolute_position = {10, 20}, .absolute_char_pos = 7});
  MarkdownRenderNodeOwner owner;
  auto* render = layout.TakeRenderTree(&owner);
  auto* render_group = render->GetFirstChild();
  auto* render_paragraph = render_group->GetFirstChild();

  render_group->SetPosition({13, 14});

  EXPECT_FLOAT_EQ(render_paragraph->GetAbsolutePosition().x_, 28);
  EXPECT_FLOAT_EQ(render_paragraph->GetAbsolutePosition().y_, 40);
  EXPECT_EQ(render_paragraph->GetAbsoluteCharPos(), 7);
  EXPECT_FLOAT_EQ(paragraph.GetAbsolutePosition().x_, 18);
  EXPECT_FLOAT_EQ(paragraph.GetAbsolutePosition().y_, 30);
  const auto hit = render->GetCharRangeByPoint(
      {19, 25}, MarkdownRenderNode::CharRangeType::kChar);
  EXPECT_EQ(hit.start_, 7);
  std::vector<RectF> rects;
  render->GetSelectionRectByCharPos(
      &rects, 7, 8, MarkdownRenderNode::RectType::kCharBounding,
      MarkdownRenderNode::RectCoordinate::kAbsolute);
  ASSERT_EQ(rects.size(), 1u);
  EXPECT_FLOAT_EQ(rects[0].GetLeft(), 28);
  Render(render);
  bool found_text = false;
  for (const auto& op : canvas_.GetJson()[0].GetArray()) {
    if (std::string(op["op"].GetString()) == "glyphs") {
      EXPECT_FLOAT_EQ(op["origin"]["x"].GetFloat(), 18);
      found_text = true;
    }
  }
  EXPECT_TRUE(found_text);
}

TEST_F(MarkdownRenderTreeTest, SetSizeChangesViewportAndClampsScroll) {
  MarkdownLayoutNode layout(context_.get());
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeRenderText("abcdefghij"));
  layout.SetScrollX(true);
  layout.AppendChild(&paragraph);
  Layout(&layout);
  layout.Align({.absolute_position = {10, 20}, .absolute_char_pos = 7});
  MarkdownRenderNodeOwner owner;
  auto* render = layout.TakeRenderTree(&owner);
  ASSERT_TRUE(render->SetScrollXOffset(-60));
  const auto height = render->GetSize().height_;

  render->SetSize({80, height});

  EXPECT_FLOAT_EQ(render->GetSize().width_, 80);
  EXPECT_FLOAT_EQ(render->GetViewportRect().GetWidth(), 80);
  EXPECT_FLOAT_EQ(render->GetContentRect().GetWidth(), 100);
  EXPECT_FLOAT_EQ(render->GetScrollXOffset(), -20);
  EXPECT_FLOAT_EQ(render->GetFirstChild()->GetAbsolutePosition().x_, -10);
  EXPECT_EQ(render->GetFirstChild()->GetAbsoluteCharPos(), 7);
  EXPECT_FLOAT_EQ(layout.GetViewportRect().GetWidth(), 40);
  render->SetSize({20, height});
  EXPECT_FLOAT_EQ(render->GetMinScrollXOffset(), -80);
  EXPECT_FLOAT_EQ(render->GetScrollXOffset(), -20);
  EXPECT_EQ(render->GetLineCount(), 1);
}

TEST_F(MarkdownRenderTreeTest, RestoresScrollBySignAfterReorderAndResize) {
  MarkdownLayoutNode layout(context_.get());
  MarkdownLayoutParagraph first(context_.get(), MakeRenderText("abcdefghij"));
  MarkdownLayoutParagraph second(context_.get(), MakeRenderText("klmnopqrst"));
  first.SetSign(1);
  second.SetSign(2);
  first.SetScrollX(true);
  second.SetScrollX(true);
  layout.AppendChild(&first);
  layout.AppendChild(&second);
  Layout(&layout);
  MarkdownRenderNodeOwner owner;
  auto* root = layout.TakeRenderTree(&owner);
  ASSERT_TRUE(root->GetFirstChild()->SetScrollXOffset(-55));
  ASSERT_TRUE(root->GetLastChild()->SetScrollXOffset(-15));
  const auto state = owner.GetScrollState();
  owner.Clear();

  layout.RemoveChild(&second);
  layout.PrependChild(&second);
  Layout(&layout, 80);
  root = layout.TakeRenderTree(&owner);
  owner.ApplyScrollState(state);

  EXPECT_EQ(root->GetFirstChild()->GetSign(), 2);
  EXPECT_FLOAT_EQ(root->GetFirstChild()->GetScrollXOffset(), -15);
  EXPECT_FLOAT_EQ(root->GetLastChild()->GetScrollXOffset(), -20);
}

TEST_F(MarkdownRenderTreeTest, RestoresNestedOffsetsOnlyOnCurrentRoot) {
  MarkdownLayoutNode layout(context_.get());
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeRenderText("abcdefghij"));
  layout.SetSign(1);
  paragraph.SetSign(2);
  layout.SetScrollX(true);
  paragraph.SetScrollX(true);
  layout.AppendChild(&paragraph);
  Layout(&layout);
  MarkdownRenderNodeOwner owner;
  auto* old = layout.TakeRenderTree(&owner);
  auto* old_child = old->GetFirstChild();
  old_child->SetSize({60, old_child->GetSize().height_});
  ASSERT_TRUE(old->SetScrollXOffset(-30));
  ASSERT_TRUE(old_child->SetScrollXOffset(-18));
  const auto state = owner.GetScrollState();
  ASSERT_TRUE(old->SetScrollXOffset(-35));

  auto* root = layout.TakeRenderTree(&owner);
  root->SetPosition({100, 20});
  auto* child = root->GetFirstChild();
  child->SetSize({90, child->GetSize().height_});
  owner.ApplyScrollState(state);

  EXPECT_FLOAT_EQ(old->GetScrollXOffset(), -35);
  EXPECT_FLOAT_EQ(old_child->GetScrollXOffset(), -18);
  EXPECT_FLOAT_EQ(root->GetScrollXOffset(), -30);
  EXPECT_FLOAT_EQ(child->GetScrollXOffset(), -10);
  const auto viewport = root->GetScrollViewportByCharPos(0);
  EXPECT_EQ(viewport.content_origin, (PointF{60, 20}));
  EXPECT_EQ(viewport.scroll_offset, (PointF{-40, 0}));
  EXPECT_EQ(owner.GetScrollState().size(), 2u);
}

TEST_F(MarkdownRenderTreeTest, SkipsMissingAndAmbiguousScrollSigns) {
  MarkdownLayoutNode layout(context_.get());
  MarkdownLayoutParagraph first(context_.get(), MakeRenderText("abcdefghij"));
  MarkdownLayoutParagraph second(context_.get(), MakeRenderText("klmnopqrst"));
  layout.SetSign(9);
  second.SetSign(9);
  first.SetScrollX(true);
  second.SetScrollX(true);
  layout.AppendChild(&first);
  layout.AppendChild(&second);
  Layout(&layout);
  MarkdownRenderNodeOwner owner;
  auto* root = layout.TakeRenderTree(&owner);
  auto* first_render = root->GetFirstChild();
  auto* second_render = root->GetLastChild();
  ASSERT_TRUE(first_render->SetScrollXOffset(-5));
  const auto state = owner.GetScrollState();
  ASSERT_EQ(state.size(), 1u);
  EXPECT_FLOAT_EQ(state.at(9), 0);

  first_render->SetSign(9);
  ASSERT_TRUE(second_render->SetScrollXOffset(-20));
  EXPECT_TRUE(owner.GetScrollState().empty());
  owner.ApplyScrollState(state);
  EXPECT_FLOAT_EQ(first_render->GetScrollXOffset(), -5);
  EXPECT_FLOAT_EQ(second_render->GetScrollXOffset(), -20);

  first_render->SetSign(17);
  owner.ApplyScrollState(state);
  EXPECT_FLOAT_EQ(first_render->GetScrollXOffset(), -5);
  EXPECT_FLOAT_EQ(second_render->GetScrollXOffset(), 0);
}

TEST_F(MarkdownRenderTreeTest,
       SetBoundsCombinesMovementResizeAndScrollClamping) {
  MarkdownLayoutNode layout(context_.get());
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    MakeRenderText("abcdefghij"));
  layout.SetScrollX(true);
  layout.AppendChild(&paragraph);
  Layout(&layout);
  layout.Align({.absolute_position = {10, 20}, .absolute_char_pos = 7});
  MarkdownRenderNodeOwner owner;
  auto* render = layout.TakeRenderTree(&owner);
  ASSERT_TRUE(render->SetScrollXOffset(-60));

  render->SetBounds(RectF::MakeLTWH(30, 40, 80, render->GetSize().height_));

  EXPECT_FLOAT_EQ(render->GetPosition().x_, 30);
  EXPECT_FLOAT_EQ(render->GetPosition().y_, 40);
  EXPECT_FLOAT_EQ(render->GetSize().width_, 80);
  EXPECT_FLOAT_EQ(render->GetScrollXOffset(), -20);
  EXPECT_FLOAT_EQ(render->GetFirstChild()->GetAbsolutePosition().x_, 10);
  EXPECT_FLOAT_EQ(render->GetFirstChild()->GetAbsolutePosition().y_, 40);
  EXPECT_EQ(render->GetFirstChild()->GetAbsoluteCharPos(), 7);
  EXPECT_FLOAT_EQ(render->GetVisibleRect().GetLeft(), 30);
  EXPECT_FLOAT_EQ(render->GetVisibleRect().GetRight(), 110);
  EXPECT_FLOAT_EQ(layout.GetAbsolutePosition().x_, 10);
  EXPECT_FLOAT_EQ(layout.GetAbsolutePosition().y_, 20);
  const auto hit = render->GetCharRangeByPoint(
      {1, 5}, MarkdownRenderNode::CharRangeType::kChar);
  EXPECT_EQ(hit.start_, 9);
  EXPECT_EQ(render->GetCharCount(), 10);
}

}  // namespace
}  // namespace serval::markdown
