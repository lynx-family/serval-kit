// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_ANDROID_MARKDOWN_JAVA_CANVAS_HELPER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_ANDROID_MARKDOWN_JAVA_CANVAS_HELPER_H_

#include "markdown/platform/android/internal/serialized_java_canvas_helper.h"

#include <memory>

#include "markdown/draw/markdown_canvas.h"
#include "markdown/utils/markdown_definition.h"

namespace serval::markdown {

enum class MarkdownCanvasOpExtend : int8_t {
  kClipPath,
  kDrawPath,
  kDrawDelegateOnPath,
  kDrawLinearGradientOnRect,
  kDrawLinearGradientOnPath,
};
class MarkdownJavaCanvasHelper : public MarkdownCanvas,
                                 public MarkdownCanvasExtend {
  static constexpr int8_t kCanvasOPExtend = -1;

 public:
  textra_canvas_options_t NativeOptions() override {
    return serialized_.Options();
  }
  BufferOutputStream& GetBuffer() { return serialized_.GetBuffer(); }
  void ClearBuffer() {
    serialized_.ClearBuffer();
    ResetStatus();
  }
  MarkdownJavaCanvasHelper();
  ~MarkdownJavaCanvasHelper() override;

  void DrawInlineObject(const MarkdownInlineObject* delegate, float left,
                        float top, float right, float bottom,
                        const MarkdownPaint* painter) override;

  void ClipPath(MarkdownPath* path) override;

  void DrawMarkdownPath(MarkdownPath* path, MarkdownPaint* painter) override;

  void DrawDelegateOnPath(MarkdownInlineObject* run_delegate,
                          MarkdownPath* path, MarkdownPaint* painter) override;

  void DrawLinearGradientOnRect(
      serval::markdown::MarkdownLinearGradient* gradient,
      serval::markdown::RectF rect, MarkdownPaint* painter) override;

  void DrawLinearGradientOnPath(
      serval::markdown::MarkdownLinearGradient* gradient,
      serval::markdown::MarkdownPath* path, serval::markdown::RectF bounds,
      MarkdownPaint* painter) override;

 public:
  void WritePaint(MarkdownPaint* painter);
  void WritePath(serval::markdown::MarkdownPath* path);
  void WriteGradient(serval::markdown::MarkdownLinearGradient* gradient);
  void WritePoint(serval::markdown::PointF point) {
    stream_->WriteFloat(point.x_);
    stream_->WriteFloat(point.y_);
  }
  void WriteRect(RectF rect) {
    stream_->WriteFloat(rect.GetLeft());
    stream_->WriteFloat(rect.GetTop());
    stream_->WriteFloat(rect.GetRight());
    stream_->WriteFloat(rect.GetBottom());
  }

 private:
  internal::SerializedJavaCanvas serialized_;
  BufferOutputStream* stream_;
};

}  // namespace serval::markdown

#endif  // MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_ANDROID_MARKDOWN_JAVA_CANVAS_HELPER_H_
