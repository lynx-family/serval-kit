// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/platform/android/markdown_platform_android.h"

#include "markdown/platform/android/markdown_class_cache.h"
#include "markdown/platform/android/markdown_java_canvas_helper.h"
namespace serval::markdown {
namespace {
class AndroidMarkdownPlatform final : public MarkdownPlatform {
 public:
  MarkdownTextEngine GetTextLayout() override {
    thread_local auto engine = CreateNativeMarkdownEngine();
    return engine;
  }

  MarkdownCanvasExtend* GetMarkdownCanvasExtend(
      MarkdownCanvas* canvas) override {
    return static_cast<MarkdownJavaCanvasHelper*>(canvas);
  }
};
}  // namespace

std::unique_ptr<MarkdownPlatform> CreateAndroidMarkdownPlatform() {
  return std::make_unique<AndroidMarkdownPlatform>();
}
}  // namespace serval::markdown
