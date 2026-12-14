// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/platform/ios/internal/markdown_platform_ios.h"

#include <memory>
#include "markdown/platform/ios/internal/markdown_canvas_ios.h"

namespace serval::markdown {
namespace {
class IOSMarkdownPlatform final : public MarkdownPlatform {
 public:
  MarkdownTextEngine GetTextLayout() override {
    thread_local auto engine = CreateNativeMarkdownEngine();
    return engine;
  }

  MarkdownCanvasExtend* GetMarkdownCanvasExtend(
      MarkdownCanvas* canvas) override {
    return static_cast<MarkdownCanvasIOS*>(canvas);
  }
};
}  // namespace

std::unique_ptr<MarkdownPlatform> CreateIOSMarkdownPlatform() {
  return std::make_unique<IOSMarkdownPlatform>();
}
}  // namespace serval::markdown
