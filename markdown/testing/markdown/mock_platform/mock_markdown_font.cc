// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
#include "testing/markdown/mock_platform/mock_markdown_font.h"

#include <fstream>
#include <iterator>
#include <vector>

namespace serval::markdown::testing {
namespace {
const std::vector<char>& FontData() {
  static const auto data = [] {
    std::ifstream file("markdown/testing/markdown/fonts/markdown_fixture.ttf",
                       std::ios::binary);
    return std::vector<char>(std::istreambuf_iterator<char>(file), {});
  }();
  return data;
}

textra_rendering_backend_t FixtureBackend() {
  return TEXTRA_RENDERING_BACKEND_SKITY;
}
const textra_backend_typeface_api_t& TypefaceApi() {
  static const auto api = [] {
    textra_backend_typeface_api_t api{};
    api.struct_size = sizeof(api);
    api.version = TEXTRA_ABI_VERSION;
    api.destroy = [](void*, void*) {
    };
    api.font_data = [](void*, void*, const void** out) {
      *out = FontData().data();
      return TEXTRA_STATUS_OK;
    };
    api.font_data_size = [](void*, void*, uint64_t* out) {
      *out = FontData().size();
      return TEXTRA_STATUS_OK;
    };
    api.font_index = [](void*, void*, int32_t* out) {
      *out = 0;
      return TEXTRA_STATUS_OK;
    };
    api.units_per_em = [](void*, void*, uint32_t* out) {
      *out = 1000;
      return TEXTRA_STATUS_OK;
    };
    api.font_style = [](void*, void*, textra_font_style_t* out) {
      *out = {TEXTRA_FONT_WEIGHT_NORMAL, TEXTRA_FONT_WIDTH_NORMAL,
              TEXTRA_FONT_SLANT_UPRIGHT};
      return TEXTRA_STATUS_OK;
    };
    api.font_callbacks.horizontal_advance = [](void*, const textra_font_t* font,
                                               uint16_t, float* out) {
      *out = textra_font_get_size(font);
      return TEXTRA_STATUS_OK;
    };
    api.font_callbacks.horizontal_advances =
        [](void*, const textra_font_t* font, const uint16_t*, uint32_t count,
           float* out) {
          for (uint32_t i = 0; i < count; ++i)
            out[i] = textra_font_get_size(font);
          return TEXTRA_STATUS_OK;
        };
    api.unichar_to_glyph = [](void*, void*, uint32_t cp, uint32_t,
                              uint16_t* out) {
      *out = static_cast<uint16_t>(cp);
      return TEXTRA_STATUS_OK;
    };
    api.unichars_to_glyphs = [](void*, void*, const uint32_t* cp,
                                uint32_t count, uint16_t* out) {
      for (uint32_t i = 0; i < count; ++i)
        out[i] = static_cast<uint16_t>(cp[i]);
      return TEXTRA_STATUS_OK;
    };
    api.font_callbacks.width_bound = [](void*, const textra_font_t*, uint16_t,
                                        textra_rect_t* out) {
      *out = {};
      return TEXTRA_STATUS_OK;
    };
    api.font_callbacks.width_bounds = [](void*, const textra_font_t*,
                                         const uint16_t*, uint32_t count,
                                         textra_rect_t* out) {
      for (uint32_t i = 0; i < count; ++i)
        out[i] = {};
      return TEXTRA_STATUS_OK;
    };
    api.font_callbacks.get_metrics = [](void*, const textra_font_t* font,
                                        textra_font_metrics_t* out) {
      const float size = textra_font_get_size(font);
      *out = textra_font_metrics_make(-size, size * 0.1f, size);
      return TEXTRA_STATUS_OK;
    };
    return api;
  }();
  return api;
}
const textra_backend_font_manager_api_t& ManagerApi() {
  static const auto api = [] {
    textra_backend_font_manager_api_t api{};
    api.struct_size = sizeof(api);
    api.version = TEXTRA_ABI_VERSION;
    api.destroy = [](void*, void*) {
    };
    api.count_families = [](void*, void*, int32_t* count) {
      *count = 1;
      return TEXTRA_STATUS_OK;
    };
    api.match_family_style = [](void*, void* manager, const char*,
                                const textra_font_style_t*, void** out) {
      *out = manager;
      return TEXTRA_STATUS_OK;
    };
    api.create_typeface_from_native_font = [](void*, void*, const void* font,
                                              void** out) {
      *out = const_cast<void*>(font);
      return TEXTRA_STATUS_OK;
    };
    api.get_native_font = [](void*, void*, void* font, const void** out) {
      *out = font;
      return TEXTRA_STATUS_OK;
    };
    api.match_generic_family = api.match_family_style;
    api.match_family_style_literal = api.match_family_style;
    api.legacy_make_typeface = api.match_family_style;
    api.legacy_make_typeface_literal = api.match_family_style;
    api.match_family_style_character =
        [](void*, void* manager, const char*, const textra_font_style_t*,
           const char* const*, uint32_t, uint32_t, void** out) {
          *out = manager;
          return TEXTRA_STATUS_OK;
        };
    return api;
  }();
  return api;
}
}  // namespace

textra_rendering_backend_t MockMarkdownBackend() {
  return FixtureBackend();
}

MarkdownTextEngine CreateMockMarkdownEngine() {
  if (FontData().empty())
    return {};
  textra_text_layout_options_t options{};
  options.struct_size = sizeof(options);
  options.default_font_family = "LynxMarkdownFixture";
  options.default_font_family_length = 19;
  textra_font_manager_options_t manager{};
  manager.struct_size = sizeof(manager);
  manager.font_manager = const_cast<std::vector<char>*>(&FontData());
  manager.manager_callbacks = &ManagerApi();
  manager.typeface_callbacks = &TypefaceApi();
  options.backend = FixtureBackend();
  options.default_font_manager = &manager;
  textra_text_layout_t* engine = nullptr;
  if (textra_text_layout_create(&options, &engine) != TEXTRA_STATUS_OK)
    return {};
  return MarkdownTextEngine(engine, textra_text_layout_destroy);
}

serval::text::FontDescriptor MockMarkdownFont() {
  serval::text::FontDescriptor descriptor;
  serval::text::CreateHandle(descriptor, textra_font_descriptor_create);
  textra_typeface_options_t options{};
  options.struct_size = sizeof(options);
  options.backend = FixtureBackend();
  options.native_font = &FontData();
  options.callbacks = &TypefaceApi();
  if (textra_font_descriptor_set_typeface(descriptor.get(), &options) !=
      TEXTRA_STATUS_OK)
    return nullptr;
  return descriptor;
}
}  // namespace serval::markdown::testing
