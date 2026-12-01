// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_TESTING_MARKDOWN_MOCK_PLATFORM_MOCK_MARKDOWN_CANVAS_H_
#define MARKDOWN_TESTING_MARKDOWN_MOCK_PLATFORM_MOCK_MARKDOWN_CANVAS_H_
#include <memory>
#include <string>
#include <vector>

#include "markdown/draw/markdown_canvas.h"
#include "markdown/element/markdown_document.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_textlayout_headers.h"
#include "rapidjson/document.h"
#include "rapidjson/rapidjson.h"
namespace serval::markdown::testing {
class MockMarkdownResourceLoader;
class MockMarkdownCanvas final : public MarkdownCanvas,
                                 public MarkdownCanvasExtend {
 public:
  explicit MockMarkdownCanvas(MockMarkdownResourceLoader* resource_loader)
      : resource_loader_(resource_loader) {
    result_.SetArray();
  }
  ~MockMarkdownCanvas() override = default;
  textra_canvas_options_t NativeOptions() override;
  void Save() override;
  void Restore() override;
  void Translate(float dx, float dy) override;
  void ClipRect(float left, float top, float right, float bottom,
                bool antialias);
  void DrawLine(float x1, float y1, float x2, float y2,
                const textra_backend_paint_t* painter);
  void DrawRect(float left, float top, float right, float bottom,
                const textra_backend_paint_t* painter);
  void DrawCircle(float x, float y, float radius,
                  const textra_backend_paint_t* painter);
  void DrawGlyphs(void* font, uint32_t glyph_count, const uint16_t* glyphs,
                  const char* text, uint32_t text_bytes, float origin_x,
                  float origin_y, float* x, float* y,
                  const textra_backend_paint_t* painter);
  void DrawImage(const char* src, float left, float top, float right,
                 float bottom, const textra_backend_paint_t* painter);
  void DrawView(const char* src, float left, float top, float right,
                float bottom);
  void DrawRoundRect(float left, float top, float right, float bottom,
                     float radius, const textra_backend_paint_t* painter);
  void StartPaint();
  void EndPaint();
  void ClipPath(MarkdownPath* path) override;
  void DrawMarkdownPath(MarkdownPath* path, MarkdownPaint* painter) override;
  void DrawDelegateOnPath(MarkdownInlineObject* run_delegate,
                          MarkdownPath* path, MarkdownPaint* painter) override;
  void DrawLinearGradientOnRect(MarkdownLinearGradient* gradient, RectF rect,
                                MarkdownPaint* painter) override;
  void DrawLinearGradientOnPath(MarkdownLinearGradient* gradient,
                                MarkdownPath* path, RectF bounds,
                                MarkdownPaint* painter) override;

  std::string GetResult() const;
  const rapidjson::Document& GetJson() const { return result_; }
  void ResetResult() { result_.SetArray(); }

  void BeginViewDraw(int32_t id, const char* name);
  void EndViewDraw();

 private:
  rapidjson::Value MakeRect(float left, float top, float right, float bottom);
  rapidjson::Value MakePoint(float x, float y);
  rapidjson::Value MakePoints(float* x, float* y, uint32_t count);
  rapidjson::Value MakePainter(const textra_backend_paint_t* painter);
  rapidjson::Value MakePainter(const MarkdownPaint* painter);
  rapidjson::Value MakeGradient(MarkdownLinearGradient* gradient);
  rapidjson::Value MakeFont(uint32_t id);
  rapidjson::Value MakePath(MarkdownPath* path);

  struct Context {
    PointF translate_{0, 0};
  };

  MockMarkdownResourceLoader* resource_loader_;
  Context context_;
  std::vector<Context> context_stack_;

  rapidjson::Document result_;
  rapidjson::Value current_;
};
}  // namespace serval::markdown::testing
#endif  // MARKDOWN_TESTING_MARKDOWN_MOCK_PLATFORM_MOCK_MARKDOWN_CANVAS_H_
