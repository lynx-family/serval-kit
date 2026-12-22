// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_DRAWABLE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_DRAWABLE_H_
#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_textlayout_headers.h"
namespace serval::markdown {

class MarkdownPath;
class MarkdownPlatformView;

struct MeasureSpec {
  float width_{MaxLayoutSize};
  textra_layout_mode_t width_mode_{TEXTRA_LAYOUT_MODE_INDEFINITE};
  float height_{MaxLayoutSize};
  textra_layout_mode_t height_mode_{TEXTRA_LAYOUT_MODE_INDEFINITE};
};

class MarkdownDrawable : public MarkdownInlineObject {
 public:
  MarkdownDrawable() = default;
  ~MarkdownDrawable() override = default;

  // TTText calls this when a run is inserted, before its width is known.
  void Layout() final {}
  float GetAdvance() const override { return measure_result_.width_; }
  float GetAscent() const override { return -measure_result_.baseline_; }
  float GetDescent() const override {
    return measure_result_.height_ - measure_result_.baseline_;
  }
  void Draw(MarkdownCanvas* canvas, float x, float y) override = 0;

  // Measure and Align run during layout; Draw and SetBounds run during render.
  MeasureResult Measure(MeasureSpec spec) {
    measure_result_ = OnMeasure(spec);
    return measure_result_;
  }
  virtual void Align(float x, float y) {}
  virtual void SetBounds(RectF bounds) {}
  virtual MarkdownPlatformView* AsPlatformView() { return nullptr; }
  virtual MarkdownVerticalAlign GetVerticalAlign() const {
    return MarkdownVerticalAlign::kBaseline;
  }
  // In layout units; a positive length moves the view upward.
  virtual float GetVerticalAlignLength() const { return 0; }

 protected:
  virtual MeasureResult OnMeasure(MeasureSpec spec) = 0;
  MeasureResult measure_result_{};
};

class MarkdownBackgroundDrawable : public MarkdownDrawable {
 public:
  ~MarkdownBackgroundDrawable() override = default;

  void Draw(MarkdownCanvas* canvas, float x, float y) final {
    DrawOnRect(
        canvas,
        RectF::MakeLTWH(x, y, measure_result_.width_, measure_result_.height_),
        nullptr);
  }

  virtual void DrawOnRect(MarkdownCanvas* canvas, RectF rect,
                          MarkdownPaint* painter) = 0;
  virtual void DrawOnPath(MarkdownCanvas* canvas, MarkdownPath* path,
                          RectF bounds, MarkdownPaint* painter) = 0;
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_DRAWABLE_H_
