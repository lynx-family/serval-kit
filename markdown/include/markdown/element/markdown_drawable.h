// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_DRAWABLE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_DRAWABLE_H_
#include <cstdint>
#include <string>

#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_textlayout_headers.h"
namespace serval::markdown {

class MarkdownPath;

struct MeasureSpec {
  static constexpr float LAYOUT_MAX_SIZE = 1e5;
  float width_{LAYOUT_MAX_SIZE};
  tttext::LayoutMode width_mode_{tttext::LayoutMode::kIndefinite};
  float height_{LAYOUT_MAX_SIZE};
  tttext::LayoutMode height_mode_{tttext::LayoutMode::kIndefinite};
};

class MarkdownDrawable : public tttext::RunDelegate {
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
  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override = 0;

  // Measure and Align run during layout; Draw and SetBounds run during render.
  MeasureResult Measure(MeasureSpec spec) {
    measure_result_ = OnMeasure(spec);
    return measure_result_;
  }
  virtual void Align(float x, float y) {}
  virtual void SetBounds(RectF bounds) {}
  virtual MarkdownVerticalAlign GetVerticalAlign() const {
    return MarkdownVerticalAlign::kBaseline;
  }
  // In layout units; a positive length moves the view upward.
  virtual float GetVerticalAlignLength() const { return 0; }

 protected:
  virtual MeasureResult OnMeasure(MeasureSpec spec) = 0;
  MeasureResult measure_result_{};
};

struct MarkdownImage {
  std::string url_;
  int32_t char_index_;
  MarkdownDrawable* image_;  // Owned by the image run, possibly via a caption.
};

struct MarkdownInlineView {
  std::string id_;
  int32_t char_index_;
  bool is_block_view_;
  MarkdownDrawable* view_;  // Original view owned by the run or its wrapper.
};

class MarkdownBackgroundDrawable : public MarkdownDrawable {
 public:
  ~MarkdownBackgroundDrawable() override = default;

  void Draw(tttext::ICanvasHelper* canvas, float x, float y) final {
    DrawOnRect(
        canvas,
        RectF::MakeLTWH(x, y, measure_result_.width_, measure_result_.height_),
        nullptr);
  }

  virtual void DrawOnRect(tttext::ICanvasHelper* canvas, RectF rect,
                          tttext::Painter* painter) = 0;
  virtual void DrawOnPath(tttext::ICanvasHelper* canvas, MarkdownPath* path,
                          RectF bounds, tttext::Painter* painter) = 0;
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_DRAWABLE_H_
