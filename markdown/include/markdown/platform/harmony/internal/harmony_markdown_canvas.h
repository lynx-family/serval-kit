// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_HARMONY_INTERNAL_HARMONY_MARKDOWN_CANVAS_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_HARMONY_INTERNAL_HARMONY_MARKDOWN_CANVAS_H_
#include <native_drawing/drawing_types.h>

#include "markdown/draw/markdown_canvas.h"
#include "markdown/draw/native_canvas_helper.h"
namespace serval::markdown {
class HarmonyMarkdownCanvas : public NativeCanvasHelper,
                              public MarkdownCanvasExtend {
 public:
  explicit HarmonyMarkdownCanvas(OH_Drawing_Canvas* canvas)
      : NativeCanvasHelper(TEXTRA_RENDERING_BACKEND_OHOS, canvas),
        canvas_(canvas) {}
  ~HarmonyMarkdownCanvas() override = default;
  OH_Drawing_Canvas* GetNativeCanvas() const { return canvas_; }
  void ClipPath(MarkdownPath* path) override;
  void DrawMarkdownPath(MarkdownPath* path, MarkdownPaint* painter) override;
  void DrawDelegateOnPath(MarkdownInlineObject* run_delegate,
                          MarkdownPath* path, MarkdownPaint* painter) override;
  void DrawLinearGradientOnRect(MarkdownLinearGradient* gradient, RectF rect,
                                MarkdownPaint* painter) override;
  void DrawLinearGradientOnPath(MarkdownLinearGradient* gradient,
                                MarkdownPath* path, RectF bounds,
                                MarkdownPaint* painter) override;

 private:
  OH_Drawing_Canvas* canvas_;
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_HARMONY_INTERNAL_HARMONY_MARKDOWN_CANVAS_H_
