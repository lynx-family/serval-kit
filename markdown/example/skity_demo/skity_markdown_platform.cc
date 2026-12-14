// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "skity_demo/skity_markdown_platform.h"

#include <utility>

#include "skity_demo/skity_demo_font_manager.h"
#include "skity_demo/skity_markdown_canvas.h"

namespace serval::markdown::example {

SkityMarkdownPlatform::SkityMarkdownPlatform(std::filesystem::path font_root)
    : font_manager_(
          std::make_shared<SkityDemoFontManager>(std::move(font_root))),
      text_layout_() {
  auto owner =
      std::make_unique<std::shared_ptr<SkityDemoFontManager>>(font_manager_);
  textra_font_manager_options_t fonts{};
  fonts.struct_size = sizeof(fonts);
  fonts.font_manager = owner.get();
  fonts.manager_callbacks = &SkityDemoFontManager::Callbacks();
  fonts.typeface_callbacks = SkityDemoFontManager::TypefaceCallbacks();
  textra_text_layout_options_t options{};
  options.struct_size = sizeof(options);
  options.backend =
      textra_get_self_rendering_backend(TEXTRA_RENDERING_BACKEND_SKITY);
  options.default_font_manager = &fonts;
  textra_text_layout_t* layout = nullptr;
  if (textra_text_layout_create(&options, &layout) == TEXTRA_STATUS_OK) {
    owner.release();
    text_layout_ = MarkdownTextEngine(layout, textra_text_layout_destroy);
  }
}

MarkdownTextEngine SkityMarkdownPlatform::GetTextLayout() {
  return text_layout_;
}

MarkdownCanvasExtend* SkityMarkdownPlatform::GetMarkdownCanvasExtend(
    MarkdownCanvas* canvas) {
  return static_cast<SkityMarkdownCanvas*>(canvas);
}

SkityDemoFontManager* SkityMarkdownPlatform::GetFontManager() const {
  return font_manager_.get();
}

}  // namespace serval::markdown::example
