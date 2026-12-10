// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "gtest/gtest.h"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../mock_platform/markdown_tests_platform.h"
#include "../mock_platform/mock_markdown_resource_loader.h"
#include "markdown/markdown_exposure_listener.h"
#include "markdown/style/markdown_style_reader.h"

namespace serval::markdown {
namespace {

class RecordingLoader : public testing::MockMarkdownResourceLoader {
 public:
  ImagePlaceholderSpec MeasureImage(const char* id, float, float, float,
                                    float) override {
    ++queries[id];
    if (on_measure_image)
      on_measure_image(id);
    return {image_size, !eager.count(id)};
  }
  InlineViewPlaceholderSpec MeasureInlineView(const char* id, float,
                                              float) override {
    ++queries[id];
    return {.size_ = view_size, .lazyable_ = !eager.count(id)};
  }
  DrawablePlaceholderSpec MeasureFormula(const char* id, float, float,
                                         bool) override {
    ++queries[id];
    return {formula_size, !eager.count(id)};
  }
  std::shared_ptr<MarkdownDrawable> LoadImage(const char* id, float width,
                                              float height, float max_width,
                                              float max_height,
                                              float radius) override {
    ++loads[id];
    if (std::string_view(id) == "pending" && !ready)
      return nullptr;
    return MockMarkdownResourceLoader::LoadImage(id, width, height, max_width,
                                                 max_height, radius);
  }
  std::shared_ptr<MarkdownDrawable> LoadInlineView(const char* id,
                                                   float max_width,
                                                   float max_height) override {
    ++loads[id];
    return MockMarkdownResourceLoader::LoadInlineView(id, max_width,
                                                      max_height);
  }
  std::shared_ptr<MarkdownDrawable> LoadFormula(const char* id, float, uint32_t,
                                                float max_width,
                                                bool) override {
    ++loads[id];
    if (!ready)
      return nullptr;
    return std::make_shared<testing::MockImage>(id, 24, 30, max_width, -1, 0);
  }
  SizeF image_size{-1, -1};
  std::function<void(std::string_view)> on_measure_image;
  MeasureResult view_size{-1, -1, 0};
  MeasureResult formula_size{-1, -1, 0};
  bool ready{false};
  std::set<std::string> eager;
  std::map<std::string, int> queries;
  std::map<std::string, int> loads;
};

class CountingMainView : public testing::MockMarkdownMainView {
 public:
  using MockMarkdownMainView::MockMarkdownMainView;
  void RequestMeasure() override {
    ++measure_requests;
    MockMarkdownMainView::RequestMeasure();
  }
  int measure_requests{0};
};

class DrawableLazyLoadTest : public ::testing::Test {
 protected:
  std::shared_ptr<MarkdownContext> context =
      testing::CreateTestMarkdownSharedContext();
  RecordingLoader loader;
  CountingMainView main_view{context};
  MarkdownView& view = *main_view.GetMarkdownView();
  MarkdownViewMeasurer measurer{context, &loader};
  MeasureSpec spec{.width_ = 240, .width_mode_ = tttext::LayoutMode::kAtMost};
  void SetUp() override {
    loader.SetMainView(&main_view);
    measurer.EnableDrawableLazyLoad(true);
    view.SetResourceLoader(&loader);
    view.SetNumberProp(MarkdownProps::kEnableDrawableLazyLoad, 1);
  }
};

TEST_F(DrawableLazyLoadTest, OffscreenUsesOnlyPlaceholderMeasurements) {
  measurer.SetContent(
      "![](first)\n\n![](image)\n\n![](blockview://card)\n\n$x$");
  measurer.Measure(spec);
  EXPECT_TRUE(loader.loads.empty());
  for (auto id : {"first", "image", "card", "x"})
    EXPECT_EQ(loader.queries[id], 1) << id;
  auto doc = measurer.GetDocument();
  EXPECT_TRUE(doc->GetAllImageUrl().empty());
  auto page = doc->GetPage();
  ASSERT_EQ(page->GetRegionCount(), 4u);
  EXPECT_GT(page->GetRegionRect(1).GetHeight(), 0);
  EXPECT_FLOAT_EQ(page->GetRegionRect(2).GetWidth(), spec.width_);
  EXPECT_GT(page->GetRegionRect(3).GetWidth(), 0);
  measurer.SetContent(doc->GetMarkdownContent() + "\n\nAppend");
  measurer.Measure(spec);
  EXPECT_TRUE(loader.loads.empty());
}

TEST_F(DrawableLazyLoadTest, HostCanDisableLazyLoadDuringMeasurement) {
  loader.on_measure_image = [&](std::string_view) {
    measurer.EnableDrawableLazyLoad(false);
  };
  measurer.SetContent("![](image)");
  measurer.Measure(spec);
  EXPECT_TRUE(measurer.IsNeedsMeasure());
  EXPECT_EQ(loader.loads["image"], 0);
  measurer.Measure(spec);
  EXPECT_FALSE(measurer.IsNeedsMeasure());
  EXPECT_EQ(loader.loads["image"], 1);
}

TEST_F(DrawableLazyLoadTest, HostCanExpandViewportDuringMeasurement) {
  loader.on_measure_image = [&](std::string_view id) {
    if (id == "second")
      measurer.SetPresetVisibleRect(RectF::MakeWH(100, 300));
  };
  measurer.SetContent("![](first)\n\n![](second)");
  measurer.Measure(spec);
  EXPECT_TRUE(loader.loads.empty());
  EXPECT_TRUE(measurer.IsNeedsMeasure());
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["first"], 1);
  EXPECT_EQ(loader.loads["second"], 1);
  EXPECT_FALSE(measurer.IsNeedsMeasure());
}

TEST_F(DrawableLazyLoadTest, CrossingTableEdgeLoadsEveryCellForEachLayout) {
  const std::string content =
      "first paragraph\n\n"
      "| one | two |\n"
      "| --- | --- |\n"
      "| ![](a) | ![](inlineview://card) |\n"
      "| ![](a) | [[$x$]] |\n\n"
      "![](below)";
  measurer.SetContent(content);
  measurer.Measure(spec);
  auto table = measurer.GetDocument()->GetPage()->GetRegionRect(1);
  float middle = table.GetTop() + table.GetHeight() / 2;
  measurer.SetPresetVisibleRect(RectF(0, middle, 100, 1));
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["a"], 2);
  EXPECT_EQ(loader.loads["card"], 1);
  EXPECT_EQ(loader.loads["x"], 1);
  EXPECT_EQ(loader.loads["below"], 0);
  auto first = measurer.GetDocument();
  ASSERT_EQ(first->GetInlineViews().size(), 1u);
  ASSERT_EQ(first->GetAllImageUrl(), (std::vector<std::string>{"a", "a"}));
  EXPECT_NE(first->GetImages()[0].image_, first->GetImages()[1].image_);
  measurer.ClearPresetVisibleRect();
  measurer.SetContent(content + " end");
  measurer.Measure(spec);
  EXPECT_EQ(measurer.GetDocument()->GetInlineViews().size(), 1u);
  EXPECT_EQ(loader.loads["a"], 4);
  EXPECT_EQ(loader.loads["card"], 2);
  spec.width_ += 100;
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["a"], 6);
  EXPECT_EQ(loader.loads["card"], 3);
}

TEST_F(DrawableLazyLoadTest, CrossingImageAltLoadsItsNestedFormula) {
  loader.eager = {"pending"};
  loader.formula_size = {40, 100, 80};
  measurer.SetContent("![$fallback$](pending)");
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["pending"], 1);
  EXPECT_EQ(loader.queries["fallback"], 1);
  EXPECT_EQ(loader.loads["fallback"], 0);

  const auto rect = measurer.GetDocument()->GetPage()->GetRegionRect(0);
  measurer.SetPresetVisibleRect(RectF(0, rect.GetBottom() - 1, 100, 1));
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["pending"], 2);
  EXPECT_EQ(loader.loads["fallback"], 1);
  EXPECT_LT(measurer.GetDocument()->GetPage()->GetRegionRect(0).GetHeight(),
            rect.GetHeight());
}

TEST_F(DrawableLazyLoadTest, MissingMeasureMethodsLoadOffscreen) {
  testing::MockMarkdownResourceLoader defaults;
  defaults.SetMainView(&main_view);
  measurer.SetResourceLoader(&defaults);
  measurer.SetContent("![](local) ![](inlineview://card)");
  measurer.Measure(spec);
  auto doc = measurer.GetDocument();
  EXPECT_EQ(doc->GetAllImageUrl(), (std::vector<std::string>{"local"}));
  EXPECT_EQ(doc->GetAllInlineViewId(), (std::vector<std::string>{"card"}));
}

TEST_F(DrawableLazyLoadTest, EnteringPlainTextDoesNotRequestMeasurement) {
  measurer.SetContent("first paragraph\n\n![](image)");
  measurer.Measure(spec);
  const auto image_bounds = measurer.GetDocument()->GetPage()->GetRegionRect(1);

  measurer.SetPresetVisibleRect(RectF::MakeWH(100, 1));
  EXPECT_FALSE(measurer.IsNeedsMeasure());
  measurer.SetPresetVisibleRect(image_bounds);
  EXPECT_TRUE(measurer.IsNeedsMeasure());
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["image"], 1);
}

TEST_F(DrawableLazyLoadTest, MixedResourcesAtViewportEdgeLoadOnceInLayout) {
  loader.eager = {"local", "localView", "y"};
  loader.image_size = {40, 30};
  loader.view_size = {30, 20, 15};
  loader.ready = true;
  measurer.SetContent(
      "![](remote) ![](local) ![](inlineview://remoteView) "
      "![](inlineview://localView) $x$ $y$");
  measurer.Measure(spec);
  for (auto id : {"local", "localView", "y"})
    EXPECT_EQ(loader.loads[id], 1) << id;
  for (auto id : {"remote", "remoteView", "x"})
    EXPECT_EQ(loader.loads[id], 0) << id;

  const auto bounds = measurer.GetDocument()->GetPage()->GetRegionRect(0);
  measurer.SetPresetVisibleRect(RectF(0, bounds.GetBottom() - 1, 100, 1));
  loader.loads.clear();
  measurer.Measure(spec);
  for (auto id : {"local", "localView", "y", "remote", "remoteView", "x"})
    EXPECT_EQ(loader.loads[id], 1) << id;
  auto doc = measurer.GetDocument();
  EXPECT_EQ(doc->GetAllImageUrl(),
            (std::vector<std::string>{"remote", "local"}));
  EXPECT_EQ(doc->GetAllInlineViewId(),
            (std::vector<std::string>{"remoteView", "localView"}));
}

TEST_F(DrawableLazyLoadTest,
       PendingImageRetriesFallbackOnEachLayoutUntilReady) {
  auto style = MarkdownStyleReader::ReadStyle({}, &loader, context.get());
  style.image_.image_.alt_image_ = "backup";
  measurer.SetStyle(style);
  loader.image_size = {50, 60};
  measurer.SetContent("![alt](pending)![](pending) ![](inlineview://card)");
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["pending"], 0);
  EXPECT_EQ(loader.loads["backup"], 0);
  EXPECT_TRUE(measurer.GetDocument()->GetImageByTouchPosition({5, 30}).empty());
  measurer.SetPresetVisibleRect(RectF::MakeWH(200, 200));
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["pending"], 2);
  EXPECT_EQ(loader.loads["backup"], 2);
  auto doc = measurer.GetDocument();
  ASSERT_EQ(doc->GetAllImageUrl(),
            (std::vector<std::string>{"pending", "pending"}));
  EXPECT_NE(doc->GetImages().front().image_, nullptr);
  EXPECT_EQ(doc->GetImageByTouchPosition({5, 30}), "pending");
  measurer.NeedsMeasure();
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["pending"], 4);
  EXPECT_EQ(loader.loads["backup"], 4);
  loader.ready = true;
  measurer.NeedsMeasure();
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["pending"], 6);
  EXPECT_EQ(loader.loads["backup"], 4);
  EXPECT_EQ(measurer.GetDocument()->GetAllImageUrl(),
            (std::vector<std::string>{"pending", "pending"}));
  EXPECT_EQ(loader.loads["card"], 3);
}

TEST_F(DrawableLazyLoadTest, TruncationViewLoadsDuringLayoutWithoutViewport) {
  auto style = MarkdownStyleReader::ReadStyle({}, &loader, context.get());
  style.truncation_.truncation_.truncation_type_ =
      MarkdownTruncationType::kView;
  style.truncation_.truncation_.content_ = "more";
  measurer.SetStyle(style);
  measurer.SetTextMaxLines(2);
  measurer.SetContent("one\n\ntwo\n\n![](clipped)");
  measurer.Measure(spec);
  EXPECT_EQ(loader.queries["more"], 0);
  EXPECT_EQ(loader.loads["clipped"], 0);
  EXPECT_EQ(loader.queries["clipped"], 0);
  EXPECT_EQ(loader.loads["more"], 1);
  EXPECT_NE(measurer.GetDocument()->GetTruncationDelegate(), nullptr);
}

TEST(DrawableViewportBufferTest, ConsumesTheLatestReportOnce) {
  DrawableViewportBuffer buffer;
  RectF rect;
  EXPECT_FALSE(buffer.Consume(rect));
  buffer.Publish(RectF::MakeWH(100, 20));
  const auto latest = RectF::MakeWH(100, 80);
  buffer.Publish(latest);
  ASSERT_TRUE(buffer.Consume(rect));
  EXPECT_EQ(rect, latest);
  EXPECT_FALSE(buffer.Consume(rect));
}

TEST_F(DrawableLazyLoadTest, PausedLayoutCoalescesNonemptyViewportReports) {
  view.SetContent("![](inlineview://card)\n\n![](next)");
  view.Measure(spec);
  main_view.measure_requests = 0;
  main_view.SetViewRectInScreen({});
  view.OnRendererFrame(1);
  view.OnLayoutFrame(1, true);
  EXPECT_EQ(main_view.measure_requests, 0);
  main_view.SetViewRectInScreen(RectF::MakeWH(100, 1));
  view.OnRendererFrame(2);
  EXPECT_EQ(main_view.measure_requests, 0);
  view.OnLayoutFrame(2, true);
  EXPECT_EQ(main_view.measure_requests, 1);
  main_view.SetViewRectInScreen(RectF::MakeWH(300, 300));
  view.OnRendererFrame(3);
  for (int frame = 3; frame < 20; ++frame)
    view.OnLayoutFrame(frame, true);
  EXPECT_EQ(main_view.measure_requests, 1);
  view.Measure(spec);
  EXPECT_EQ(loader.loads["card"], 1);
  EXPECT_EQ(loader.loads["next"], 1);
}

TEST_F(DrawableLazyLoadTest, RendererReportsCumulativeEdgeMovement) {
  const std::string content = "first\n\n![](next)\n\n![](last)";
  measurer.SetContent(content);
  measurer.Measure(spec);
  const float next_top =
      measurer.GetDocument()->GetPage()->GetRegionRect(1).GetTop();
  const float bottom = next_top - kViewVisibilityTolerant - 1;
  ASSERT_GT(bottom, 0);

  view.SetContent(content);
  view.Measure(spec);
  auto render_then_measure = [&](int frame, float height) {
    main_view.SetViewRectInScreen(RectF::MakeWH(100, height));
    view.OnRendererFrame(frame);
    view.Measure(spec);
  };
  for (int step = 0; step < kViewVisibilityTolerant; ++step) {
    render_then_measure(step, bottom + step);
    EXPECT_EQ(loader.loads["next"], 0);
  }
  render_then_measure(10, bottom + kViewVisibilityTolerant);
  EXPECT_EQ(loader.loads["next"], 1);
  EXPECT_EQ(loader.loads["last"], 0);

  // The consumed report also supplies the base rect for a new preload margin.
  view.SetNumberProp(MarkdownProps::kDrawablePreloadMargin, 1000);
  view.Measure(spec);
  EXPECT_EQ(loader.loads["last"], 1);
}

TEST_F(DrawableLazyLoadTest, StreamingRetainsActivationForTheWholeParagraph) {
  measurer.SetContent("![](original)");
  measurer.SetPresetVisibleRect(RectF::MakeWH(200, 1));
  measurer.Measure(spec);
  measurer.ClearPresetVisibleRect();
  measurer.SetContent("![](before)![](original)![](after)\n\n![](offscreen)");
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["before"], 1);
  EXPECT_EQ(loader.loads["after"], 1);
  EXPECT_EQ(loader.loads["original"], 2);
  EXPECT_EQ(loader.loads["offscreen"], 0);
}

TEST_F(DrawableLazyLoadTest,
       ViewportLoadsVisibleParagraphsAtAnimationStepZero) {
  for (auto type : {MarkdownAnimationType::kTypewriter,
                    MarkdownAnimationType::kLineExpand}) {
    testing::MockMarkdownMainView platform(context);
    RecordingLoader resources;
    resources.SetMainView(&platform);
    auto* view = platform.GetMarkdownView();
    view->SetResourceLoader(&resources);
    ValueMap cursor, style;
    cursor.emplace("customCursor", Value::MakeString("cursor"));
    style.emplace("typewriterCursor", Value::MakeMap(std::move(cursor)));
    view->SetStyle(style);
    view->SetAnimationType(type);
    view->SetNumberProp(MarkdownProps::kEnableDrawableLazyLoad, 1);
    view->SetContent("![](first)\n\n![](second)");
    view->Measure(spec);
    EXPECT_EQ(resources.loads["cursor"], 1);
    EXPECT_EQ(resources.loads["first"], 0);
    EXPECT_EQ(resources.loads["second"], 0);
    view->SetPresetVisibleRect(RectF::MakeWH(300, 300));
    view->Measure(spec);
    EXPECT_EQ(view->GetAnimationStep(), 0);
    EXPECT_EQ(resources.loads["first"], 1);
    EXPECT_EQ(resources.loads["second"], 1);
    EXPECT_EQ(resources.loads["cursor"], 2);
  }
}

TEST_F(DrawableLazyLoadTest, VisibleViewAndFormulaUseImmediateFallback) {
  loader.SetMainView(nullptr);  // No platform view to satisfy the load.
  loader.view_size = {40, 70, 62};
  loader.formula_size = {55, 70, 62};
  measurer.SetContent("![](inlineview://card)\n\n$x$");
  measurer.Measure(spec);
  EXPECT_TRUE(loader.loads.empty());
  auto page = measurer.GetDocument()->GetPage();
  ASSERT_GE(page->GetRegionRect(0).GetHeight(), 70);
  ASSERT_GE(page->GetRegionRect(1).GetHeight(), 70);
  measurer.SetPresetVisibleRect(RectF::MakeWH(300, 300));
  measurer.Measure(spec);
  auto doc = measurer.GetDocument();
  EXPECT_TRUE(doc->GetInlineViews().empty());
  EXPECT_LT(doc->GetPage()->GetRegionRect(0).GetHeight(), 70);
  EXPECT_LT(doc->GetPage()->GetRegionRect(1).GetHeight(), 70);
  EXPECT_NE(doc->GetContentByCharPos(0, 2).find("$x$"), std::string::npos);
  measurer.NeedsMeasure();
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["card"], 2);
  EXPECT_EQ(loader.loads["x"], 2);
}

TEST_F(DrawableLazyLoadTest, ReportsOriginalUrlWhenFallbackImageIsDisplayed) {
  class Listener : public MarkdownExposureListener {
   public:
    void OnLinkAppear(const char*, const char*) override {}
    void OnLinkDisappear(const char*, const char*) override {}
    void OnImageAppear(const char* id) override { appeared.emplace_back(id); }
    void OnImageDisappear(const char* id) override {
      disappeared.emplace_back(id);
    }
    std::vector<std::string> appeared, disappeared;
  } listener;
  view.SetExposureListener(&listener);
  ValueArray tags;
  tags.emplace_back(Value::MakeString("image"));
  view.SetArrayProp(MarkdownProps::kExposureTags, tags);
  view.SetPresetVisibleRect(RectF::MakeWH(300, 300));
  view.SetContent("![](pending)");
  view.Measure(spec);
  view.OnRendererFrame(0);
  EXPECT_TRUE(listener.appeared.empty());
  ValueMap image_style, style;
  image_style.emplace("altImage", Value::MakeString("backup"));
  style.emplace("image", Value::MakeMap(std::move(image_style)));
  view.SetStyle(style);
  view.Measure(spec);
  view.OnRendererFrame(1);
  EXPECT_EQ(listener.appeared, (std::vector<std::string>{"pending"}));
  loader.ready = true;
  view.OnImageLoaded("pending");
  view.Measure(spec);
  view.OnRendererFrame(2);
  EXPECT_EQ(loader.loads["pending"], 3);
  EXPECT_EQ(loader.loads["backup"], 1);
  EXPECT_EQ(listener.appeared.size(), 1u);
  EXPECT_TRUE(listener.disappeared.empty());
  main_view.SetViewRectInScreen({});
  for (int frame = 3; frame < 9; ++frame)
    view.OnRendererFrame(frame);
  EXPECT_EQ(listener.disappeared, (std::vector<std::string>{"pending"}));
  view.SetExposureListener(nullptr);
}

TEST_F(DrawableLazyLoadTest,
       MergesDisjointReportsBeforeLayoutAndResetsForNewContentID) {
  view.SetContentID("first");
  view.SetContent("![](top)\n\n![](middle)\n\n![](bottom)");
  view.Measure(spec);
  EXPECT_TRUE(loader.loads.empty());
  main_view.SetViewRectInScreen(RectF::MakeLTWH(0, 600, 100, 10));
  view.OnRendererFrame(1);
  main_view.SetViewRectInScreen(RectF::MakeWH(100, 1));
  view.OnRendererFrame(2);
  main_view.SetViewRectInScreen({});
  view.OnRendererFrame(3);
  view.OnLayoutFrame(3, true);
  view.Measure(spec);
  EXPECT_EQ(loader.loads["top"], 1);
  EXPECT_EQ(loader.loads["middle"], 1);
  EXPECT_EQ(loader.loads["bottom"], 1);
  main_view.measure_requests = 0;
  main_view.SetViewRectInScreen(RectF::MakeLTWH(0, 50, 100, 30));
  for (int i = 4; i < 15; ++i) {
    view.OnRendererFrame(i);
    view.OnLayoutFrame(i, true);
  }
  EXPECT_EQ(main_view.measure_requests, 0);
  view.SetContentID("second");
  // The old frame still belongs to the first snapshot even if its ID is reused.
  view.SetContentID("first");
  main_view.SetViewRectInScreen(RectF::MakeWH(100, 700));
  view.OnRendererFrame(15);
  view.SetContent("![](new)");
  view.Measure(spec);
  EXPECT_EQ(loader.loads["new"], 0);
  view.OnRendererFrame(16);
  view.Measure(spec);
  EXPECT_EQ(loader.loads["new"], 1);
}

TEST_F(DrawableLazyLoadTest,
       ViewportStaysWithContentMeasuredBeforeHostIDChange) {
  loader.on_measure_image = [&](std::string_view id) {
    if (id == "first")
      view.SetContentID("second");
  };
  view.SetContentID("first");
  view.SetContent("![](first)");
  view.Measure(spec);
  main_view.SetViewRectInScreen(RectF::MakeWH(100, 100));
  view.OnRendererFrame(1);
  EXPECT_EQ(view.GetContentID(), "first");

  view.SetContent("![](second)");
  view.Measure(spec);
  EXPECT_EQ(loader.loads["second"], 0);
  view.OnRendererFrame(2);
  EXPECT_EQ(view.GetContentID(), "second");
  view.Measure(spec);
  EXPECT_EQ(loader.loads["second"], 1);
}

TEST_F(DrawableLazyLoadTest, ResourceMovedOutsideUnionUsesPlaceholderAgain) {
  measurer.SetPresetVisibleRect(RectF::MakeWH(100, 1));
  measurer.SetContent("![](same)");
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["same"], 1);
  measurer.SetContent("top\n\nspacer\n\n![](same)");
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["same"], 1);
  EXPECT_TRUE(measurer.GetDocument()->GetImages().empty());
}

TEST_F(DrawableLazyLoadTest, MarginAndHeightBoundActivation) {
  measurer.SetContent("first\n\n![](second)\n\n![](last)");
  measurer.Measure(spec);
  auto second = measurer.GetDocument()->GetPage()->GetRegionRect(1);
  measurer.SetMaxHeight(second.GetBottom() + 1);
  measurer.SetPresetVisibleRect(RectF::MakeWH(100, 1));
  measurer.SetDrawablePreloadMargin(second.GetTop());
  measurer.Measure(spec);
  EXPECT_EQ(loader.loads["second"], 1);
  EXPECT_EQ(loader.loads["last"], 0);
}
}  // namespace
}  // namespace serval::markdown
