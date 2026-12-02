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
#include "testing/markdown/mock_platform/markdown_tests_platform.h"

namespace serval::markdown {
namespace {
class ManagedView : public MarkdownDrawable {
 public:
  void Draw(tttext::ICanvasHelper*, float, float) override {}
  void Align(float x, float y) override {
    aligned = {x, y};
    ++align_count;
  }
  void SetBounds(RectF rect) override {
    bounds = rect;
    ++bounds_count;
  }
  PointF aligned;
  RectF bounds;
  int align_count{0};
  int bounds_count{0};
  int measure_count{0};

 protected:
  MeasureResult OnMeasure(MeasureSpec) override {
    ++measure_count;
    return {.width_ = 20, .height_ = 30, .baseline_ = 11};
  }
};

void ViewText(tttext::Paragraph* paragraph, const char* content) {
  tttext::Style style;
  style.SetTextSize(10);
  paragraph->AddTextRun(&style, content);
}

std::unique_ptr<tttext::Paragraph> ViewParagraph(
    const char* prefix, const std::shared_ptr<ManagedView>& view = nullptr,
    const char* suffix = "") {
  auto paragraph = tttext::Paragraph::Create();
  ViewText(paragraph.get(), prefix);
  if (view != nullptr) {
    tttext::Style style;
    style.SetTextSize(10);
    paragraph->AddShapeRun(&style, view, false);
  }
  ViewText(paragraph.get(), suffix);
  return paragraph;
}

class ViewLayoutParagraph : public MarkdownLayoutParagraph {
 public:
  using MarkdownLayoutParagraph::MarkdownLayoutParagraph;
  const tttext::TextLine* LastLine() const {
    return layout_region_->GetLine(layout_region_->GetLineCount() - 1);
  }
  PointF RegionOffset() const { return region_offset_; }
};

class MarkdownRenderViewTest : public ::testing::Test {
 protected:
  void Layout(MarkdownLayoutNode* node, float width = 200,
              int32_t max_lines = 100) {
    node->Layout({.width = width,
                  .width_mode = tttext::LayoutMode::kAtMost,
                  .height = 500,
                  .height_mode = tttext::LayoutMode::kAtMost,
                  .max_lines = max_lines});
    node->Align({.absolute_position = {10, 20}, .absolute_char_pos = 7});
    node->TakeRenderTree(&owner_);
  }
  RectF ViewBounds(PointF origin) {
    return RectF::MakeLTWH(origin.x_, origin.y_, 20, 30);
  }
  std::shared_ptr<MarkdownContext> context_ =
      testing::CreateTestMarkdownSharedContext();
  MarkdownRenderNodeOwner owner_;
};

TEST_F(MarkdownRenderViewTest,
       RegistersEnumeratesAndAlignsInlineBlockAndImages) {
  auto image = std::make_shared<ManagedView>();
  auto inline_view = std::make_shared<ManagedView>();
  auto block_view = std::make_shared<ManagedView>();
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutNode group(context_.get());
  MarkdownLayoutParagraph prefix(context_.get(),
                                 ViewParagraph("a", image, "b"));
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    ViewParagraph("x", inline_view, "y"));
  MarkdownLayoutParagraph block(context_.get(), ViewParagraph("", block_view));
  root.AppendChild(&prefix);
  root.AppendChild(&group);
  group.AppendChild(&paragraph);
  root.AppendChild(&block);
  Layout(&root);
  owner_.AddImage({"image", 8, image});
  owner_.AddInlineView({"inline", 11, false, inline_view});
  owner_.AddInlineView({"block", 13, true, block_view});
  owner_.AddInlineView({"missing", 20, false, nullptr});
  auto* render = owner_.GetRoot();
  render->SetPosition({100, 200});
  render->GetFirstChild()->GetNext()->SetPosition({30, 40});
  const auto inline_origin =
      render->GetFirstChild()
          ->GetNext()
          ->GetFirstChild()
          ->GetAbsolutePosition() +
      PointF{inline_view->GetXOffset(), inline_view->GetYOffset()};
  const auto block_origin =
      PointF{0, render->GetLastChild()->GetAbsolutePosition().y_ +
                    block_view->GetYOffset()};

  EXPECT_EQ(owner_.GetInlineViews().size(), 3u);
  EXPECT_EQ(owner_.GetAllInlineViewId(),
            (std::vector<std::string>{"inline", "block", "missing"}));
  EXPECT_EQ(owner_.GetInlineViewOrigin("inline"), inline_origin);
  EXPECT_EQ(owner_.GetInlineViewOrigin("block"), block_origin);
  EXPECT_EQ(owner_.GetInlineViewOrigin("unknown"), PointF{});
  EXPECT_EQ(
      owner_.GetAllInlineViewOrigin(),
      (std::vector<std::pair<std::string, PointF>>{{"inline", inline_origin},
                                                   {"block", block_origin},
                                                   {"missing", {}}}));
  owner_.AlignChildViews();
  EXPECT_EQ(inline_view->aligned, inline_origin);
  EXPECT_EQ(block_view->aligned, block_origin);
  EXPECT_EQ(image->aligned, (render->GetFirstChild()->GetAbsolutePosition() +
                             PointF{image->GetXOffset(), image->GetYOffset()}));
  EXPECT_EQ(inline_view->align_count, 1);
  EXPECT_EQ(block_view->align_count, 1);
  EXPECT_EQ(image->align_count, 1);
}

TEST_F(MarkdownRenderViewTest, UpdatesBoundsInScrolledSubtreeAndAfterMoves) {
  auto outside = std::make_shared<ManagedView>();
  auto inside = std::make_shared<ManagedView>();
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutNode scroller(context_.get());
  MarkdownLayoutParagraph prefix(context_.get(), ViewParagraph("a", outside));
  MarkdownLayoutParagraph paragraph(context_.get(),
                                    ViewParagraph("abc", inside, "def"));
  root.AppendChild(&prefix);
  root.AppendChild(&scroller);
  scroller.AppendChild(&paragraph);
  scroller.SetScrollX(true);
  Layout(&root, 40);
  owner_.AddInlineView({"outside", 8, false, outside});
  owner_.AddInlineView({"inside", 12, false, inside});
  auto* render = owner_.GetRoot();
  auto* scroll = render->GetLastChild();
  scroll->SetPosition({8, 16});
  owner_.UpdateInlineViewBounds();
  const auto old_bounds = inside->bounds;
  const auto outside_bounds = outside->bounds;
  ASSERT_TRUE(scroll->SetScrollXOffset(-20));
  owner_.UpdateInlineViewBounds(scroll);

  EXPECT_EQ(inside->bounds, RectF::MakeLTWH(old_bounds.GetLeft() - 20,
                                            old_bounds.GetTop(), 20, 30));
  EXPECT_EQ(outside->bounds, outside_bounds);
  EXPECT_EQ(outside->bounds_count, 1);
  EXPECT_EQ(inside->bounds_count, 2);
  render->SetPosition({100, 200});
  owner_.UpdateInlineViewBounds();
  EXPECT_EQ(inside->bounds, ViewBounds(owner_.GetInlineViewOrigin("inside")));
  EXPECT_EQ(outside->bounds, ViewBounds(owner_.GetInlineViewOrigin("outside")));
  EXPECT_EQ(inside->bounds.GetLeft(), old_bounds.GetLeft() - 20 + 90);
  EXPECT_EQ(inside->bounds.GetTop(), old_bounds.GetTop() + 180);
}

TEST_F(MarkdownRenderViewTest, AnimationRevealsViewsByRootRelativeCharCount) {
  auto first = std::make_shared<ManagedView>();
  auto second = std::make_shared<ManagedView>();
  auto omitted = std::make_shared<ManagedView>();
  auto text = ViewParagraph("x", first, "y");
  tttext::Style style;
  style.SetTextSize(10);
  text->AddShapeRun(&style, second, false);
  ViewText(text.get(), "z");
  MarkdownLayoutParagraph paragraph(context_.get(), std::move(text));
  Layout(&paragraph);
  owner_.AddInlineView({"first", 8, false, first});
  owner_.AddInlineView({"second", 10, false, second});
  owner_.AddInlineView({"omitted", 13, false, omitted});
  owner_.SetTypewriterCursorId("cursor");

  EXPECT_EQ(owner_.GetVisibleInlineViews(0, false),
            (std::vector<std::string>{"cursor"}));
  EXPECT_EQ(owner_.GetVisibleInlineViews(1, true),
            (std::vector<std::string>{"cursor"}));
  EXPECT_EQ(owner_.GetVisibleInlineViews(2, true),
            (std::vector<std::string>{"first", "cursor"}));
  EXPECT_EQ(owner_.GetVisibleInlineViews(4, true),
            (std::vector<std::string>{"first", "second", "cursor"}));
  EXPECT_EQ(owner_.GetVisibleInlineViews(5, false),
            (std::vector<std::string>{"first", "second", "cursor"}));
  EXPECT_EQ(owner_.GetVisibleInlineViews(100, true),
            (std::vector<std::string>{"first", "second"}));
  owner_.UpdateInlineViewBounds(nullptr, 1);
  EXPECT_TRUE(first->bounds.IsEmpty());
  EXPECT_TRUE(second->bounds.IsEmpty());
  EXPECT_TRUE(omitted->bounds.IsEmpty());
  owner_.UpdateInlineViewBounds(nullptr, 2);
  EXPECT_EQ(first->bounds, ViewBounds(owner_.GetInlineViewOrigin("first")));
  EXPECT_TRUE(second->bounds.IsEmpty());
  owner_.UpdateInlineViewBounds();
  EXPECT_EQ(second->bounds, ViewBounds(owner_.GetInlineViewOrigin("second")));
  EXPECT_TRUE(omitted->bounds.IsEmpty());
}

TEST_F(MarkdownRenderViewTest, AlignsCustomTruncationViewAtLastLineEnd) {
  auto truncation = std::make_shared<ManagedView>();
  MarkdownLayoutNode root(context_.get());
  MarkdownLayoutParagraph first(context_.get(), ViewParagraph("first"));
  ViewLayoutParagraph last(context_.get(), ViewParagraph("second"));
  MarkdownLayoutParagraph hidden(context_.get(), ViewParagraph("third"));
  last.GetParagraph()->GetParagraphStyle().SetEllipsis(truncation);
  last.SetTextOverflow(MarkdownTextOverflow::kEllipsis);
  root.AppendChild(&first);
  root.AppendChild(&last);
  root.AppendChild(&hidden);
  Layout(&root, 200, 2);
  ASSERT_FALSE(hidden.HasLayout());
  owner_.SetTruncationView("truncation", truncation);
  const auto* line = last.LastLine();
  const auto expected =
      last.GetAbsolutePosition() + last.RegionOffset() +
      PointF{line->GetLineRight() - truncation->GetAdvance(),
             line->GetLineBaseLine() + truncation->GetAscent()};
  ASSERT_GT(expected.x_, 0);
  ASSERT_GT(expected.y_, 0);

  EXPECT_TRUE(owner_.GetInlineViews().empty());
  EXPECT_EQ(owner_.GetTruncationDelegate(), truncation);
  EXPECT_EQ(owner_.GetTruncationOrigin(), expected);
  EXPECT_EQ(owner_.GetInlineViewOrigin("truncation"), expected);
  EXPECT_EQ(owner_.GetAllInlineViewId(),
            (std::vector<std::string>{"truncation"}));
  EXPECT_EQ(
      owner_.GetAllInlineViewOrigin(),
      (std::vector<std::pair<std::string, PointF>>{{"truncation", expected}}));
  owner_.AlignChildViews();
  EXPECT_EQ(truncation->aligned, expected);
  const auto count = root.GetCharCount();
  EXPECT_TRUE(owner_.GetVisibleInlineViews(count - 1, true).empty());
  EXPECT_EQ(owner_.GetVisibleInlineViews(count, true),
            (std::vector<std::string>{"truncation"}));
  owner_.UpdateInlineViewBounds(nullptr, count - 1);
  EXPECT_TRUE(truncation->bounds.IsEmpty());
  owner_.UpdateInlineViewBounds();
  EXPECT_EQ(truncation->bounds, ViewBounds(expected));
}

TEST_F(MarkdownRenderViewTest, UnusedTruncationViewHasNoOriginOrVisibleBounds) {
  auto truncation = std::make_shared<ManagedView>();
  MarkdownLayoutParagraph paragraph(context_.get(), ViewParagraph("abc"));
  paragraph.GetParagraph()->GetParagraphStyle().SetEllipsis(truncation);
  paragraph.SetTextOverflow(MarkdownTextOverflow::kEllipsis);
  Layout(&paragraph);
  owner_.SetTruncationView("truncation", truncation);

  EXPECT_EQ(owner_.GetTruncationOrigin(), PointF{});
  EXPECT_EQ(owner_.GetAllInlineViewId(),
            (std::vector<std::string>{"truncation"}));
  EXPECT_TRUE(owner_.GetAllInlineViewOrigin().empty());
  EXPECT_TRUE(owner_.GetVisibleInlineViews(100, true).empty());
  owner_.AlignChildViews();
  EXPECT_EQ(truncation->aligned, PointF{});
  owner_.UpdateInlineViewBounds();
  EXPECT_TRUE(truncation->bounds.IsEmpty());
}

TEST_F(MarkdownRenderViewTest, ReusedOwnerReplacesPreviousTruncationPosition) {
  auto truncation = std::make_shared<ManagedView>();
  MarkdownLayoutParagraph truncated(context_.get(), ViewParagraph("abcdef"));
  truncated.GetParagraph()->GetParagraphStyle().SetEllipsis(truncation);
  truncated.SetTextOverflow(MarkdownTextOverflow::kEllipsis);
  Layout(&truncated, 30, 1);
  owner_.SetTruncationView("truncation", truncation);
  const auto* previous = owner_.GetRoot();
  EXPECT_FALSE(owner_.GetTruncationOrigin() == PointF{});

  MarkdownLayoutParagraph full(context_.get(), ViewParagraph("full"));
  full.GetParagraph()->GetParagraphStyle().SetEllipsis(truncation);
  full.SetTextOverflow(MarkdownTextOverflow::kEllipsis);
  Layout(&full);

  EXPECT_NE(owner_.GetRoot(), previous);
  EXPECT_EQ(owner_.GetNodeCount(), 2u);
  EXPECT_EQ(owner_.GetTruncationOrigin(), PointF{});
  EXPECT_TRUE(owner_.GetVisibleInlineViews(100, true).empty());
  owner_.UpdateInlineViewBounds();
  EXPECT_TRUE(truncation->bounds.IsEmpty());
}

TEST_F(MarkdownRenderViewTest, RetainsViewsAfterLayoutClearAndReleasesOnClear) {
  auto view = std::make_shared<ManagedView>();
  std::weak_ptr<ManagedView> weak = view;
  MarkdownLayoutNodeOwner layout_owner;
  auto* paragraph = layout_owner.CreateNode<MarkdownLayoutParagraph>(
      context_.get(), ViewParagraph("a", view, "b"));
  Layout(paragraph);
  owner_.AddInlineView({"view", 8, false, view});
  view.reset();
  layout_owner.Clear();

  ASSERT_FALSE(weak.expired());
  owner_.AlignChildViews();
  EXPECT_EQ(weak.lock()->aligned, owner_.GetInlineViewOrigin("view"));
  owner_.ClearSemanticData();
  EXPECT_TRUE(owner_.GetInlineViews().empty());
  EXPECT_FALSE(weak.expired());
  owner_.Clear();
  EXPECT_TRUE(weak.expired());
  EXPECT_EQ(owner_.GetTruncationDelegate(), nullptr);
}

TEST_F(MarkdownRenderViewTest, TruncationSnapshotFollowsMovesAndNestedScroll) {
  auto truncation = std::make_shared<ManagedView>();
  MarkdownLayoutNodeOwner layout_owner;
  auto* root = layout_owner.CreateNode(context_.get());
  auto* paragraph = layout_owner.CreateNode<MarkdownLayoutParagraph>(
      context_.get(), ViewParagraph("abcdef"));
  auto* hidden = layout_owner.CreateNode<MarkdownLayoutParagraph>(
      context_.get(), ViewParagraph("hidden"));
  root->AppendChild(paragraph);
  root->AppendChild(hidden);
  paragraph->SetScrollX(true);
  paragraph->SetTextOverflow(MarkdownTextOverflow::kEllipsis);
  paragraph->GetParagraph()->GetParagraphStyle().SetEllipsis(truncation);
  Layout(root, 40, 1);
  owner_.SetTruncationView("truncation", truncation);
  const auto old_origin = owner_.GetTruncationOrigin();
  const auto measures = truncation->measure_count;
  MarkdownRenderNodeOwner second_owner;
  root->TakeRenderTree(&second_owner);
  second_owner.SetTruncationView("truncation", truncation);
  layout_owner.Clear();
  auto* render = owner_.GetRoot();
  auto* child = render->GetFirstChild();
  render->SetPosition({100, 200});
  child->SetPosition({8, 16});
  ASSERT_TRUE(child->SetScrollXOffset(-20));
  const auto expected = old_origin + PointF{90 + 8 - 20, 180 + 16};

  EXPECT_EQ(owner_.GetTruncationOrigin(), expected);
  EXPECT_EQ(second_owner.GetTruncationOrigin(), old_origin);
  owner_.AlignChildViews();
  EXPECT_EQ(truncation->aligned, expected);
  owner_.UpdateInlineViewBounds(child);
  EXPECT_EQ(truncation->bounds, ViewBounds(expected));
  EXPECT_EQ(truncation->measure_count, measures);
}

}  // namespace
}  // namespace serval::markdown
