// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/draw/markdown_capi_canvas.h"

#include <memory>

#include "gtest/gtest.h"
#include "markdown/utils/markdown_text.h"
#include "testing/markdown/mock_platform/mock_markdown_font.h"

namespace serval::markdown {
namespace {

struct DrawCalls {
  int saves = 0;
  int restores = 0;
  int rects = 0;
  bool has_fill = false;
  bool has_stroke = false;
  uint32_t fill = 0;
  uint32_t stroke = 0;
  float width = 0;
  float size = 0;
  textra_status_t result = TEXTRA_STATUS_OK;
};

class CallbackCanvas final : public MarkdownCanvas {
 public:
  textra_canvas_options_t NativeOptions() override {
    static const auto callbacks = [] {
      textra_backend_canvas_api_t api{};
      api.struct_size = sizeof(api);
      api.version = TEXTRA_ABI_VERSION;
      api.save = [](void* data) {
        ++static_cast<DrawCalls*>(data)->saves;
        return TEXTRA_STATUS_OK;
      };
      api.restore = [](void* data) {
        ++static_cast<DrawCalls*>(data)->restores;
        return TEXTRA_STATUS_OK;
      };
      api.translate = [](void*, float, float) {
        return TEXTRA_STATUS_OK;
      };
      api.draw_rect = [](void* data, float, float, float, float,
                         const textra_paint_t* paint) {
        auto& call = *static_cast<DrawCalls*>(data);
        ++call.rects;
        call.has_fill = textra_paint_has_fill_color(paint);
        call.has_stroke = textra_paint_has_stroke_color(paint);
        textra_paint_get_fill_color(paint, &call.fill);
        textra_paint_get_stroke_color(paint, &call.stroke);
        textra_paint_get_stroke_width(paint, &call.width);
        textra_paint_get_text_size(paint, &call.size);
        return call.result;
      };
      return api;
    }();
    textra_canvas_options_t options{};
    options.struct_size = sizeof(options);
    options.backend = testing::MockMarkdownBackend();
    options.native_canvas = &calls;
    options.callbacks = &callbacks;
    return options;
  }

  DrawCalls calls;
};

TEST(MarkdownCapiCanvasTest, ReusedPaintClearsUnsetChannels) {
  CallbackCanvas canvas;
  const auto& calls = canvas.calls;
  auto paint = canvas.CreatePainter();
  auto draw = [&] {
    canvas.DrawRect(0, 0, 10, 10, paint.get());
  };
  draw();
  EXPECT_FALSE(calls.has_fill);
  EXPECT_FALSE(calls.has_stroke);
  EXPECT_FLOAT_EQ(calls.width, 0);
  EXPECT_FLOAT_EQ(calls.size, 14);
  paint->SetFillColor(0xff123456);
  paint->SetStrokeColor(0xffabcdef);
  paint->SetStrokeWidth(3);
  for (int i = 0; i < 2; ++i) {
    draw();
    EXPECT_TRUE(calls.has_fill);
    EXPECT_TRUE(calls.has_stroke);
    EXPECT_EQ(calls.fill, 0xff123456u);
    EXPECT_EQ(calls.stroke, 0xffabcdefu);
    EXPECT_FLOAT_EQ(calls.width, 3);
  }
  paint->SetStrokeWidth(5);
  paint->SetFillColor(0);
  draw();
  EXPECT_FALSE(calls.has_fill);
  EXPECT_TRUE(calls.has_stroke);
  EXPECT_EQ(calls.stroke, 0xffabcdefu);
  EXPECT_FLOAT_EQ(calls.width, 5);
  paint->SetStrokeColor(0);
  draw();
  EXPECT_FALSE(calls.has_stroke);
  EXPECT_EQ(calls.rects, 5);
  EXPECT_EQ(canvas.Status(), TEXTRA_STATUS_OK);
}

class InlineRect final : public MarkdownInlineObject {
 public:
  float GetAscent() const override { return -10; }
  float GetDescent() const override { return 0; }
  float GetAdvance() const override { return width; }
  void Layout() override { width = requested_width; }
  void Draw(MarkdownCanvas* canvas, float x, float y) override {
    EXPECT_EQ(canvas, expected_canvas);
    canvas->Save();
    auto paint = canvas->CreatePainter();
    paint->SetFillColor(0xff123456);
    canvas->DrawRect(x, y, x + width, y + 10, paint.get());
    canvas->Restore();
  }

  MarkdownCanvas* expected_canvas = nullptr;
  float requested_width = 20;
  float width = 0;
};

TEST(MarkdownCapiCanvasTest, InlineDrawsKeepHostContextAndRecoverAfterError) {
  CallbackCanvas canvas;
  auto object = std::make_shared<InlineRect>();
  object->expected_canvas = &canvas;
  MarkdownTextParagraph paragraph;
  paragraph.AppendObject(nullptr, object);
  auto region = LayoutMarkdownText(testing::CreateMockMarkdownEngine(),
                                   &paragraph, 100, 100);
  ASSERT_NE(region, nullptr);
  EXPECT_EQ(canvas.NativeOptions().native_canvas, &canvas.calls);
  EXPECT_EQ(canvas.Options().delegate_userdata, &canvas);
  canvas.DrawRegion(region->get());
  canvas.DrawRegion(region->get());
  EXPECT_EQ(canvas.Status(), TEXTRA_STATUS_OK);
  EXPECT_EQ(canvas.calls.rects, 2);
  EXPECT_EQ(canvas.calls.fill, 0xff123456u);
  EXPECT_EQ(canvas.calls.saves, canvas.calls.restores);
  canvas.calls.result = TEXTRA_STATUS_UNSUPPORTED;
  canvas.DrawRegion(region->get());
  EXPECT_EQ(canvas.Status(), TEXTRA_STATUS_UNSUPPORTED);
  EXPECT_EQ(canvas.calls.saves, canvas.calls.restores);
  canvas.calls.result = TEXTRA_STATUS_OK;
  canvas.ResetStatus();
  canvas.DrawRegion(region->get());
  EXPECT_EQ(canvas.Status(), TEXTRA_STATUS_OK);
  EXPECT_EQ(canvas.calls.rects, 4);
  EXPECT_EQ(canvas.calls.saves, canvas.calls.restores);
}

TEST(MarkdownCapiCanvasTest, RemeasuresInlineResourceBeforeRelayout) {
  auto engine = testing::CreateMockMarkdownEngine();
  auto object = std::make_shared<InlineRect>();
  MarkdownTextParagraph paragraph;
  paragraph.AppendObject(nullptr, object);
  auto first = LayoutMarkdownText(engine, &paragraph, 100, 100);
  ASSERT_NE(first, nullptr);
  EXPECT_FLOAT_EQ(first->Metrics().width, 20);
  first.reset();
  object->requested_width = 45;
  auto second = LayoutMarkdownText(engine, &paragraph, 100, 100);
  ASSERT_NE(second, nullptr);
  EXPECT_FLOAT_EQ(second->Metrics().width, 45);
}

TEST(MarkdownCapiCanvasTest, RejectedPaintEditAllowsRelayout) {
  auto engine = testing::CreateMockMarkdownEngine();
  MarkdownTextParagraph paragraph;
  paragraph.AppendText(nullptr, "text");
  auto first = LayoutMarkdownText(engine, &paragraph, 100, 100);
  ASSERT_NE(first, nullptr);
  auto style = NewMarkdownTextStyle();
  ASSERT_EQ(textra_style_set_text_size(style.get(), 40), TEXTRA_STATUS_OK);
  EXPECT_EQ(paragraph.ApplyPaint(style.get(), 0, 1), TEXTRA_STATUS_UNSUPPORTED);
  EXPECT_EQ(paragraph.status(), TEXTRA_STATUS_OK);
  first.reset();
  auto second = LayoutMarkdownText(engine, &paragraph, 100, 100);
  ASSERT_NE(second, nullptr);
  EXPECT_GT(second->Metrics().width, 0);
}
}  // namespace
}  // namespace serval::markdown
