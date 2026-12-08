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
  textra_canvas_options_t NativeOptions() override {
    textra_canvas_options_t options{};
    options.struct_size = sizeof(options);
    options.backend = backend_;
    options.native_canvas = target_;
    Record(textra_native_canvas_callbacks_initialize(&options));
    return options;
  }

 private:
  textra_rendering_backend_t backend_;
  void* target_;
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_DRAW_NATIVE_CANVAS_HELPER_H_
