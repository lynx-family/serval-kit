// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/platform/harmony/markdown_platform_harmony.h"

#include <memory>

#include "markdown/platform/harmony/internal/harmony_markdown_canvas.h"
namespace serval::markdown {
namespace {
class HarmonyMarkdownPlatform final : public MarkdownPlatform {
 public:
  MarkdownTextEngine GetTextLayout() override {
    thread_local auto engine = CreateNativeMarkdownEngine();
    return engine;
  }

  MarkdownCanvasExtend* GetMarkdownCanvasExtend(
      MarkdownCanvas* canvas) override {
    return static_cast<HarmonyMarkdownCanvas*>(canvas);
  }
};
}  // namespace

std::unique_ptr<MarkdownPlatform> CreateHarmonyMarkdownPlatform() {
  return std::make_unique<HarmonyMarkdownPlatform>();
}
}  // namespace serval::markdown
