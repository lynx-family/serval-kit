// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "gtest/gtest.h"

#include "../mock_platform/markdown_tests_platform.h"
#include "../mock_platform/mock_markdown_platform_view.h"
#include "../mock_platform/mock_markdown_resource_loader.h"
#include "markdown/markdown_event_listener.h"
#include "markdown/markdown_exposure_listener.h"

namespace serval::markdown {
namespace {

class CountingMarkdownViewMeasureHost final : public MarkdownViewMeasureHost {
 public:
  void RequestMeasure() override { ++request_count_; }

  int32_t request_count_{0};
};

class CountingMarkdownEventListener : public MarkdownEventListener {
 public:
  void OnParseEnd() override { ++parse_count_; }
  void OnTextOverflow(MarkdownTextOverflow) override {}
  void OnDrawStart() override {}
  void OnDrawEnd() override {}
  void OnAnimationStep(int32_t, int32_t) override {}
  void OnLinkClicked(const char*, const char*) override {}
  void OnImageClicked(const char*) override {}
  void OnSelectionChanged(int32_t, int32_t, SelectionHandleType,
                          SelectionState) override {}

  int32_t parse_count_{0};
};

MeasureSpec MakeMeasureSpec() {
  return {
      .width_ = 200,
      .width_mode_ = TEXTRA_LAYOUT_MODE_DEFINITE,
      .height_ = MaxLayoutSize,
      .height_mode_ = TEXTRA_LAYOUT_MODE_INDEFINITE,
  };
}

}  // namespace

TEST(MarkdownContextTest, HarmonyShaperForceLowAPIDefaultsToEnabled) {
  auto context = testing::CreateTestMarkdownSharedContext();

  EXPECT_TRUE(context->IsHarmonyShaperForceLowAPI());

  context->SetHarmonyShaperForceLowAPI(false);
  EXPECT_FALSE(context->IsHarmonyShaperForceLowAPI());
}

TEST(MarkdownViewTest, GetMarkdownContextReturnsConstructorContext) {
  auto context = testing::CreateTestMarkdownSharedContext();
  testing::MockMarkdownMainView main_view(context);

  EXPECT_EQ(main_view.GetMarkdownView()->GetMarkdownContext(), context.get());
}

TEST(MarkdownViewTest, LinkEventsExpandFormulaAltText) {
  class Listener final : public CountingMarkdownEventListener,
                         public MarkdownExposureListener {
   public:
    void OnLinkClicked(const char*, const char* content) override {
      clicked = content;
    }
    void OnLinkAppear(const char*, const char* content) override {
      appeared = content;
    }
    void OnLinkDisappear(const char*, const char* content) override {
      disappeared = content;
    }
    void OnImageAppear(const char*) override {}
    void OnImageDisappear(const char*) override {}
    std::string disappeared;
    std::string clicked;
    std::string appeared;
  } listener;
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();
  view->SetEventListener(&listener);
  view->SetExposureListener(&listener);
  ValueArray tags;
  tags.emplace_back(Value::MakeString("link"));
  view->SetArrayProp(MarkdownProps::kExposureTags, tags);
  view->SetContent("a [show $x$](url) z");
  main_view.Measure(MakeMeasureSpec());
  main_view.OnVSync(0);
  ASSERT_EQ(view->GetLinkContent(), (std::vector<std::string>{"show $x$"}));
  auto rect = view->GetTextBoundingRect({2, 3});
  EXPECT_TRUE(main_view.OnTap({rect.GetLeft() + rect.GetWidth() / 2,
                               rect.GetTop() + rect.GetHeight() / 2},
                              GestureEventType::kDown));
  EXPECT_EQ(listener.clicked, "show $x$");
  EXPECT_EQ(listener.appeared, "show $x$");

  view->SetContent("a [show $y$](url) z");
  main_view.Measure(MakeMeasureSpec());
  main_view.OnVSync(1);
  EXPECT_TRUE(listener.disappeared.empty());
  EXPECT_EQ(listener.appeared, "show $x$");
  EXPECT_EQ(view->GetLinkContent(), (std::vector<std::string>{"show $y$"}));

  view->SetContent("a z");
  main_view.Measure(MakeMeasureSpec());
  main_view.OnVSync(2);
  EXPECT_EQ(listener.disappeared, "show $y$");
}

TEST(MarkdownViewTest, ContentChangeRequestsMeasureOnlyOnMainView) {
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto subview = main_view.CreateCustomSubView();
  auto* mock_subview =
      static_cast<testing::MockMarkdownPlatformView*>(subview.get());
  main_view.needs_measure_ = false;
  main_view.needs_align_ = false;
  main_view.needs_draw_ = false;

  main_view.GetMarkdownView()->SetContent("updated content");

  EXPECT_TRUE(main_view.needs_measure_);
  EXPECT_TRUE(main_view.needs_align_);
  EXPECT_TRUE(main_view.needs_draw_);
  EXPECT_FALSE(mock_subview->needs_measure_);
  EXPECT_FALSE(mock_subview->needs_align_);
  EXPECT_FALSE(mock_subview->needs_draw_);
}

TEST(MarkdownViewTest, MeasuresWithoutPlatformViewAndBindsViewOnce) {
  auto context = testing::CreateTestMarkdownSharedContext();
  CountingMarkdownViewMeasureHost measure_host;
  CountingMarkdownEventListener event_listener;
  auto view = std::make_shared<MarkdownView>(nullptr, &measure_host, context);
  view->SetEventListener(&event_listener);

  view->SetContent("markdown content");
  EXPECT_EQ(measure_host.request_count_, 1);

  const auto spec = MakeMeasureSpec();
  const auto premeasured_size = view->Measure(spec);
  EXPECT_GT(premeasured_size.width_, 0);
  EXPECT_GT(premeasured_size.height_, 0);
  EXPECT_EQ(event_listener.parse_count_, 1);

  view->SetView(nullptr);
  EXPECT_EQ(measure_host.request_count_, 1);

  testing::MockMarkdownMainView main_view(context);
  main_view.AttachDrawable(view);
  main_view.needs_draw_ = false;
  view->SetView(&main_view);

  EXPECT_EQ(measure_host.request_count_, 2);
  EXPECT_TRUE(main_view.needs_draw_);

  const auto bound_size = main_view.Measure(spec);
  EXPECT_EQ(event_listener.parse_count_, 1);
  EXPECT_FLOAT_EQ(bound_size.width_, premeasured_size.width_);
  EXPECT_FLOAT_EQ(bound_size.height_, premeasured_size.height_);

  testing::MockMarkdownMainView replacement_view(context);
  main_view.needs_draw_ = false;
  replacement_view.needs_draw_ = false;
  view->SetView(&replacement_view);
  view->NeedsDraw();

  EXPECT_TRUE(main_view.needs_draw_);
  EXPECT_FALSE(replacement_view.needs_draw_);
}

TEST(MarkdownViewTest, DetachRemovesSubviewsAndStopsDrawingToOldView) {
  auto context = testing::CreateTestMarkdownSharedContext();
  CountingMarkdownViewMeasureHost measure_host;
  auto view = std::make_shared<MarkdownView>(nullptr, &measure_host, context);
  view->SetContent("> first paragraph\n\nsecond paragraph");
  view->SetEnableRegionView(true);
  view->SetEnableSelection(true);
  view->Measure(MakeMeasureSpec());

  testing::MockMarkdownMainView main_view(context);
  main_view.AttachDrawable(view);
  view->SetView(&main_view);
  view->OnRendererFrame(0);
  view->SetTextSelection({0, 5});
  ASSERT_GT(main_view.GetSubviewCount(), 3u);

  view->DetachView();

  EXPECT_FALSE(view->IsBoundToView());
  EXPECT_EQ(main_view.GetSubviewCount(), 0u);
  main_view.needs_draw_ = false;
  view->NeedsDraw();
  view->OnRendererFrame(1);
  EXPECT_FALSE(main_view.needs_draw_);
  EXPECT_EQ(main_view.GetSubviewCount(), 0u);
}

TEST(MarkdownViewTest, DetachedDocumentSurvivesViewAndBindsNewView) {
  auto context = testing::CreateTestMarkdownSharedContext();
  CountingMarkdownViewMeasureHost measure_host;
  auto view = std::make_shared<MarkdownView>(nullptr, &measure_host, context);
  view->SetContent("markdown content");
  view->SetEnableSelection(true);
  const auto measured_size = view->Measure(MakeMeasureSpec());

  {
    testing::MockMarkdownMainView main_view(context);
    main_view.AttachDrawable(view);
    view->SetView(&main_view);
    view->OnRendererFrame(0);
    view->SetTextSelection({0, 5});
    view->DetachView();
  }

  view->NeedsDraw();
  view->SetAnimationStep(1);
  view->OnLayoutFrame(1);
  view->OnRendererFrame(1);
  const auto detached_size = view->Measure(MakeMeasureSpec());
  EXPECT_FLOAT_EQ(detached_size.width_, measured_size.width_);
  EXPECT_FLOAT_EQ(detached_size.height_, measured_size.height_);

  testing::MockMarkdownMainView replacement_view(context);
  replacement_view.AttachDrawable(view);
  view->SetView(&replacement_view);
  EXPECT_TRUE(view->IsBoundToView());
  EXPECT_GE(replacement_view.GetSubviewCount(), 3u);
  replacement_view.needs_draw_ = false;
  view->NeedsDraw();
  EXPECT_TRUE(replacement_view.needs_draw_);
  view->DetachView();
}

TEST(MarkdownViewTest, ContentIDComesFromRenderedDocument) {
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();
  view->SetContent("markdown content");
  view->SetContentID("content-id");

  EXPECT_TRUE(view->GetContentID().empty());

  main_view.Measure(MakeMeasureSpec());
  EXPECT_TRUE(view->GetContentID().empty());

  main_view.OnVSync(0);
  EXPECT_EQ(view->GetContentID(), "content-id");

  main_view.needs_measure_ = false;
  view->SetContentID("updated-content-id");

  EXPECT_TRUE(main_view.needs_measure_);
  EXPECT_EQ(view->GetContentID(), "content-id");

  main_view.Measure(MakeMeasureSpec());
  EXPECT_EQ(view->GetContentID(), "content-id");

  view->OnRendererFrame(1);
  EXPECT_EQ(view->GetContentID(), "updated-content-id");
}

TEST(MarkdownViewTest, RemovesUnusedInlineViewsOnlyOnRendererFrame) {
  testing::MockMarkdownResourceLoader loader;
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  loader.SetMainView(&main_view);
  auto* view = main_view.GetMarkdownView();
  view->SetResourceLoader(&loader);
  view->SetContent("![](inlineview://first)");
  main_view.Measure(MakeMeasureSpec());
  view->OnRendererFrame(0);
  ASSERT_EQ(main_view.GetSubviewCount(), 1u);

  view->SetContent("text only");
  main_view.Measure(MakeMeasureSpec());
  view->OnLayoutFrame(1);
  EXPECT_EQ(main_view.GetSubviewCount(), 1u);

  view->OnRendererFrame(1);
  EXPECT_EQ(main_view.GetSubviewCount(), 0u);
}

TEST(MarkdownViewTest, SkipsImagesWithoutPlatformViewsDuringRemoval) {
  testing::MockMarkdownResourceLoader loader;
  class MainView final : public testing::MockMarkdownMainView {
   public:
    using MockMarkdownMainView::MockMarkdownMainView;
    void RemoveSubView(MarkdownPlatformView*) override {
      ADD_FAILURE() << "Unexpected subview removal for a drawable image";
    }
  } main_view(testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();
  view->SetResourceLoader(&loader);
  view->SetContent("![](image)");
  main_view.Measure(MakeMeasureSpec());
  view->OnRendererFrame(0);
  ASSERT_EQ(view->GetAllImageUrl(), (std::vector<std::string>{"image"}));

  view->SetContent("text only");
  main_view.Measure(MakeMeasureSpec());
  view->OnRendererFrame(1);
}

TEST(MarkdownViewTest, KeepsReusedImageAndDefersRemovalWhilePaused) {
  class ImageLoader final : public testing::MockMarkdownResourceLoader {
   public:
    std::shared_ptr<MarkdownDrawable> LoadImage(const char*, float, float,
                                                float, float, float) override {
      return image_;
    }
    std::shared_ptr<testing::MockInlineView> image_;
  } loader;
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  loader.image_ = main_view.CreateInlineSubView("image", 200, 30);
  auto* view = main_view.GetMarkdownView();
  view->SetResourceLoader(&loader);
  view->SetContent("![](image)");
  main_view.Measure(MakeMeasureSpec());
  view->OnRendererFrame(0);

  view->SetContent("updated ![](image)");
  main_view.Measure(MakeMeasureSpec());
  view->OnRendererFrame(1);
  EXPECT_TRUE(main_view.ContainsSubview(loader.image_.get()));

  view->PauseRenderUpdate();
  view->SetContent("text only");
  main_view.Measure(MakeMeasureSpec());
  view->OnRendererFrame(2);
  EXPECT_TRUE(main_view.ContainsSubview(loader.image_.get()));
  view->ResumeRenderUpdate();
  EXPECT_FALSE(main_view.ContainsSubview(loader.image_.get()));
}

TEST(MarkdownViewTest, AnimationRedrawWaitsForRendererFrameWithoutRegionViews) {
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();
  view->SetContent("rendered animation step");
  view->SetEnableRegionView(false);
  view->SetAnimationType(MarkdownAnimationType::kTypewriter);
  view->SetAnimationVelocity(10);
  view->SetTypewriterDynamicHeight(false);
  main_view.Measure(MakeMeasureSpec());
  view->OnRendererFrame(0);
  main_view.needs_draw_ = false;

  view->OnLayoutFrame(1000);

  ASSERT_GT(view->GetAnimationStep(), view->GetRenderedAnimationStep());
  EXPECT_FALSE(main_view.needs_draw_);

  view->OnRendererFrame(1000);

  EXPECT_EQ(view->GetRenderedAnimationStep(), view->GetAnimationStep());
  EXPECT_TRUE(main_view.needs_draw_);
  main_view.needs_draw_ = false;

  view->OnRendererFrame(1100);

  EXPECT_FALSE(main_view.needs_draw_);

  view->SetAnimationStep(5);

  EXPECT_FALSE(main_view.needs_draw_);
  view->OnRendererFrame(1200);
  EXPECT_EQ(view->GetRenderedAnimationStep(), 5);
  EXPECT_TRUE(main_view.needs_draw_);

  main_view.needs_draw_ = false;
  view->PauseRenderUpdate();
  view->SetAnimationStep(8);
  view->OnRendererFrame(1300);

  EXPECT_FALSE(main_view.needs_draw_);
  EXPECT_EQ(view->GetRenderedAnimationStep(), 5);

  view->ResumeRenderUpdate();

  EXPECT_TRUE(main_view.needs_draw_);
  EXPECT_EQ(view->GetRenderedAnimationStep(), 8);
}

TEST(MarkdownViewTest, AnimationRedrawsOnlyChangedRegionAfterRendererFrame) {
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();
  view->SetContent("first\n\nsecond");
  view->SetEnableRegionView(true);
  view->SetAnimationType(MarkdownAnimationType::kTypewriter);
  view->SetTypewriterDynamicHeight(false);
  view->SetAnimationStep(1);
  main_view.Measure(MakeMeasureSpec());
  view->OnRendererFrame(0);
  const auto subviews = main_view.GetSubviews();
  ASSERT_EQ(subviews.size(), 2u);
  for (auto* subview : subviews) {
    subview->needs_draw_ = false;
  }
  main_view.needs_draw_ = false;

  view->SetAnimationStep(2);

  EXPECT_FALSE(main_view.needs_draw_);
  for (auto* subview : subviews) {
    EXPECT_FALSE(subview->needs_draw_);
  }

  view->OnRendererFrame(1);

  EXPECT_EQ(view->GetRenderedAnimationStep(), 2);
  size_t redrawn_regions = 0;
  for (auto* subview : subviews) {
    if (subview->needs_draw_) {
      ++redrawn_regions;
    }
  }
  EXPECT_EQ(redrawn_regions, 1u);
}

TEST(MarkdownViewTest, PausedRenderUpdateKeepsRenderedAnimationStep) {
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();
  view->SetContent("rendered animation step");
  view->SetAnimationType(MarkdownAnimationType::kTypewriter);
  view->SetTypewriterDynamicHeight(false);
  view->SetAnimationStep(1);
  main_view.Measure(MakeMeasureSpec());
  view->OnRendererFrame(0);

  EXPECT_EQ(view->GetAnimationStep(), 1);
  EXPECT_EQ(view->GetRenderedAnimationStep(), 1);

  view->PauseRenderUpdate();
  view->SetAnimationStep(5);
  view->SetAnimationStep(8);
  view->OnRendererFrame(1);

  EXPECT_EQ(view->GetAnimationStep(), 8);
  EXPECT_EQ(view->GetRenderedAnimationStep(), 1);

  main_view.needs_draw_ = false;
  view->ResumeRenderUpdate();

  EXPECT_EQ(view->GetRenderedAnimationStep(), 8);
  EXPECT_TRUE(main_view.needs_draw_);
}

TEST(MarkdownViewTest, PausedSelectionUsesRenderedAnimationState) {
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();
  view->SetContent("abcdefghij");
  view->SetEnableSelection(true);
  view->SetAnimationType(MarkdownAnimationType::kTypewriter);
  view->SetTypewriterDynamicHeight(false);
  view->SetAnimationStep(2);
  main_view.Measure(MakeMeasureSpec());
  view->OnRendererFrame(0);
  view->PauseRenderUpdate();

  view->SetAnimationStep(6);
  view->OnRendererFrame(1);
  view->SetTextSelection({0, 10});

  EXPECT_EQ(view->GetSelectedRange().end_, 2);
  EXPECT_EQ(view->GetSelectedText(), "ab");

  view->SetAnimationType(MarkdownAnimationType::kNone);
  main_view.Measure(MakeMeasureSpec());
  view->OnRendererFrame(2);
  view->SetTextSelection({0, 10});

  EXPECT_EQ(view->GetSelectedRange().end_, 2);
  EXPECT_EQ(view->GetSelectedText(), "ab");

  view->ResumeRenderUpdate();
  view->SetTextSelection({0, 10});

  EXPECT_EQ(view->GetSelectedRange().end_, 10);
  EXPECT_EQ(view->GetSelectedText(), "abcdefghij\n");
}

TEST(MarkdownViewTest, SelectionUsesRenderedDocumentUntilNextRendererFrame) {
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();
  view->SetContent("**ab**");
  view->SetEnableSelection(true);
  main_view.Measure(MakeMeasureSpec());

  view->SetTextSelection({0, 10});
  EXPECT_EQ(view->GetSelectedRange().end_, 0);

  view->OnRendererFrame(0);
  view->SetContent("**abcdefghij**");
  main_view.Measure(MakeMeasureSpec());
  view->SetTextSelection({0, 10});

  EXPECT_EQ(view->GetSelectedRange().end_, 2);
  EXPECT_EQ(view->GetSelectedText(), "ab\n");

  view->OnRendererFrame(1);
  view->SetTextSelection({0, 10});

  EXPECT_EQ(view->GetSelectedRange().end_, 10);
  EXPECT_EQ(view->GetSelectedText(), "abcdefghij\n");
}

TEST(MarkdownViewTest, CreatesSelectionSubviewsAfterBindingView) {
  auto context = testing::CreateTestMarkdownSharedContext();
  CountingMarkdownViewMeasureHost measure_host;
  auto view = std::make_shared<MarkdownView>(nullptr, &measure_host, context);
  view->SetEnableSelection(true);

  testing::MockMarkdownMainView main_view(context);
  main_view.AttachDrawable(view);
  EXPECT_EQ(main_view.GetSubviewCount(), 0u);

  view->SetView(&main_view);

  EXPECT_EQ(main_view.GetSubviewCount(), 3u);
}

TEST(MarkdownViewTest, SelectionChangeRequestsSubviewDrawWithoutMeasure) {
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();
  view->SetContent("selectable text");
  view->SetEnableSelection(true);
  main_view.Measure({.width_ = 200,
                     .width_mode_ = TEXTRA_LAYOUT_MODE_DEFINITE,
                     .height_ = 200,
                     .height_mode_ = TEXTRA_LAYOUT_MODE_AT_MOST});
  main_view.Align(0, 0);
  main_view.OnVSync(0);
  size_t selection_view_count = 0;
  for (auto* subview : main_view.GetSubviews()) {
    if (subview->view_name_.find("selection") == 0) {
      ++selection_view_count;
    }
  }
  ASSERT_EQ(selection_view_count, 3u);
  main_view.needs_measure_ = false;
  main_view.needs_align_ = false;
  main_view.needs_draw_ = false;
  std::vector<SizeF> measured_sizes;
  for (auto* subview : main_view.GetSubviews()) {
    measured_sizes.push_back(subview->measured_size_);
    subview->needs_measure_ = false;
    subview->needs_align_ = false;
    subview->needs_draw_ = false;
  }

  view->SetTextSelection({0, 1});

  EXPECT_FALSE(main_view.needs_measure_);
  EXPECT_FALSE(main_view.needs_align_);
  EXPECT_TRUE(main_view.needs_draw_);
  const auto subviews = main_view.GetSubviews();
  for (size_t i = 0; i < subviews.size(); ++i) {
    auto* subview = subviews[i];
    if (subview->view_name_.find("selection") != 0) {
      continue;
    }
    EXPECT_FALSE(subview->needs_measure_);
    EXPECT_FALSE(subview->needs_align_);
    EXPECT_TRUE(subview->needs_draw_);
    EXPECT_GT(subview->GetBounds().GetWidth(), 0);
    EXPECT_GT(subview->GetBounds().GetHeight(), 0);
    EXPECT_FLOAT_EQ(subview->measured_size_.width_, measured_sizes[i].width_);
    EXPECT_FLOAT_EQ(subview->measured_size_.height_, measured_sizes[i].height_);
  }
}

TEST(MarkdownViewTest, GestureListenersOverrideDefaultDispatch) {
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();

  const PointF position{10, 20};
  const PointF motion{3, 4};
  int long_press_count = 0;
  int tap_count = 0;
  int pan_count = 0;

  view->SetLongPressListener(
      [&](PointF received_position, GestureEventType event) {
        ++long_press_count;
        EXPECT_EQ(received_position, position);
        EXPECT_EQ(event, GestureEventType::kDown);
        return true;
      });
  view->SetTapListener([&](PointF received_position, GestureEventType event) {
    ++tap_count;
    EXPECT_EQ(received_position, position);
    EXPECT_EQ(event, GestureEventType::kUp);
    return true;
  });
  view->SetPanListener([&](PointF received_position, PointF received_motion,
                           GestureEventType event) {
    ++pan_count;
    EXPECT_EQ(received_position, position);
    EXPECT_EQ(received_motion, motion);
    EXPECT_EQ(event, GestureEventType::kMove);
    EXPECT_EQ(view->GetPanPosition(), PointF());
    return true;
  });

  EXPECT_TRUE(view->OnLongPress(position, GestureEventType::kDown));
  EXPECT_TRUE(view->OnTap(position, GestureEventType::kUp));
  EXPECT_TRUE(view->OnPan(position, motion, GestureEventType::kMove));
  EXPECT_EQ(long_press_count, 1);
  EXPECT_EQ(tap_count, 1);
  EXPECT_EQ(pan_count, 1);
}

TEST(MarkdownViewTest, GetPanPositionUpdatesOnlyWhenDoPanRuns) {
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();

  EXPECT_EQ(view->GetPanPosition(), PointF());

  const PointF listener_position{10, 20};
  view->SetPanListener([](PointF, PointF, GestureEventType) { return true; });
  EXPECT_TRUE(view->OnPan(listener_position, {1, 2}, GestureEventType::kMove));
  EXPECT_EQ(view->GetPanPosition(), PointF());

  const PointF default_position{30, 40};
  view->DoPan(default_position, {3, 4}, GestureEventType::kMove);
  EXPECT_EQ(view->GetPanPosition(), default_position);
}

TEST(MarkdownViewTest, DoGesturesBypassListeners) {
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();

  int listener_count = 0;
  view->SetLongPressListener([&](PointF, GestureEventType) {
    ++listener_count;
    return true;
  });
  view->SetTapListener([&](PointF, GestureEventType) {
    ++listener_count;
    return true;
  });
  view->SetPanListener([&](PointF, PointF, GestureEventType) {
    ++listener_count;
    return true;
  });

  EXPECT_FALSE(view->DoLongPress({}, GestureEventType::kDown));
  EXPECT_FALSE(view->DoTap({}, GestureEventType::kDown));
  EXPECT_FALSE(view->DoPan({}, {}, GestureEventType::kDown));
  EXPECT_EQ(listener_count, 0);
}

TEST(MarkdownViewTest, EmptyGestureListenersUseDefaultDispatch) {
  testing::MockMarkdownMainView main_view(
      testing::CreateTestMarkdownSharedContext());
  auto* view = main_view.GetMarkdownView();

  view->SetLongPressListener({});
  view->SetTapListener({});
  view->SetPanListener({});

  EXPECT_EQ(view->OnLongPress({}, GestureEventType::kDown),
            view->DoLongPress({}, GestureEventType::kDown));
  EXPECT_EQ(view->OnTap({}, GestureEventType::kDown),
            view->DoTap({}, GestureEventType::kDown));
  EXPECT_EQ(view->OnPan({}, {}, GestureEventType::kDown),
            view->DoPan({}, {}, GestureEventType::kDown));
}

}  // namespace serval::markdown
