// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
#ifndef MARKDOWN_INCLUDE_MARKDOWN_DRAW_NATIVE_CANVAS_HELPER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_DRAW_NATIVE_CANVAS_HELPER_H_
#include "markdown/draw/markdown_capi_canvas.h"

namespace serval::markdown {
// The platform owns the SDK drawing target; Textra receives only C options.
class NativeCanvasHelper : public MarkdownCanvas {
 public:
  NativeCanvasHelper(textra_rendering_backend_t backend, void* target)
      : backend_(backend), target_(target) {}
  ~NativeCanvasHelper() override {
    ResetAdapters();
    if (auto destroy = TEXTRA_CANVAS_CALLBACK(&native_options_, destroy))
      destroy(native_options_.native_canvas);
  }

  textra_canvas_options_t NativeOptions() override {
    if (!native_options_.callbacks) {
      native_options_.struct_size = sizeof(native_options_);
      native_options_.backend = backend_;
      native_options_.native_canvas = target_;
      Record(textra_native_canvas_callbacks_initialize(&native_options_));
    }
    return native_options_;
  }

 private:
  textra_rendering_backend_t backend_;
  void* target_;
  textra_canvas_options_t native_options_{};
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_DRAW_NATIVE_CANVAS_HELPER_H_
