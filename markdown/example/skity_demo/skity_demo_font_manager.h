// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_EXAMPLE_SKITY_DEMO_SKITY_DEMO_FONT_MANAGER_H_
#define MARKDOWN_EXAMPLE_SKITY_DEMO_SKITY_DEMO_FONT_MANAGER_H_

#include <textra/capi/host/capi_handle.h>
#include <textra/capi/host/skity_font_callbacks.h>

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace serval::markdown::example {
class SkityDemoFontManager {
 public:
  explicit SkityDemoFontManager(std::filesystem::path font_root) {
    const std::vector<std::pair<std::string, std::filesystem::path>> fonts = {
        {"sans-serif", font_root / "Noto_Sans_CJK/NotoSansCJK-Regular.ttc"},
        {"Inter", font_root / "Inter/Inter-VariableFont_opsz,wght.ttf"},
        {"NotoSansCJK", font_root / "Noto_Sans_CJK/NotoSansCJK-Regular.ttc"},
        {"NotoSansSC",
         font_root / "Noto_Sans_SC/NotoSansSC-VariableFont_wght.ttf"},
        {"Menlo",
         font_root / "JetBrains_Mono/JetBrainsMono-VariableFont_wght.ttf"},
        {"NotoColorEmoji",
         font_root / "Noto_Color_Emoji/NotoColorEmoji-Regular.ttf"},
        {"NotoKufiArabic",
         font_root / "Noto_Kufi_Arabic/NotoKufiArabic-VariableFont_wght.ttf"},
        {"NotoSansHebrew", font_root /
                               "Noto_Sans_Hebrew/"
                               "NotoSansHebrew-VariableFont_wdth,wght.ttf"},
        {"NotoSansThai",
         font_root / "Noto_Sans_Thai/NotoSansThai-VariableFont_wdth,wght.ttf"},
    };

    for (const auto& item : fonts) {
      auto face = skity::Typeface::MakeFromFile(item.second.string().c_str());
      if (face)
        font_map_[item.first] = std::move(face);
    }
  }

  textra_host::FontDescriptor GetFont(const char* family) const {
    auto face = Match(family);
    if (!face)
      return {};
    textra_host::FontDescriptor descriptor;
    if (textra_host::CreateHandle(descriptor, textra_font_descriptor_create) !=
        TEXTRA_STATUS_OK)
      return {};
    void* native = nullptr;
    if (textra_host::AdoptSkityTypeface(std::move(face), &native) !=
        TEXTRA_STATUS_OK)
      return {};
    textra_typeface_options_t options{};
    options.struct_size = sizeof(options);
    options.backend =
        textra_get_self_rendering_backend(TEXTRA_RENDERING_BACKEND_SKITY);
    options.native_font = native;
    options.callbacks = &textra_host::SkityTypefaceCallbacks();
    if (textra_font_descriptor_set_typeface(descriptor.get(), &options) !=
        TEXTRA_STATUS_OK) {
      options.callbacks->destroy(nullptr, native);
      return {};
    }
    return descriptor;
  }

  static const textra_backend_font_manager_api_t& Callbacks() {
    static const auto callbacks = [] {
      textra_backend_font_manager_api_t api{};
      api.struct_size = sizeof(api);
      api.version = TEXTRA_FONT_MANAGER_API_VERSION;
      api.destroy = [](void*, void* value) {
        delete static_cast<std::shared_ptr<SkityDemoFontManager>*>(value);
      };
      api.count_families = [](void*, void* value, int32_t* count) {
        *count = static_cast<int32_t>(Manager(value).font_map_.size());
        return TEXTRA_STATUS_OK;
      };
      api.match_family_style = [](void*, void* value, const char* family,
                                  const textra_font_style_t*, void** result) {
        return textra_host::AdoptSkityTypeface(Manager(value).Match(family),
                                               result);
      };
      api.match_generic_family = api.match_family_style;
      api.match_family_style_literal = api.match_family_style;
      api.legacy_make_typeface = api.match_family_style;
      api.legacy_make_typeface_literal = api.match_family_style;
      api.match_family_style_character =
          [](void*, void* value, const char*, const textra_font_style_t*,
             const char* const*, uint32_t, uint32_t character, void** result) {
            for (const auto& item : Manager(value).font_map_) {
              if (item.second->UnicharToGlyph(character))
                return textra_host::AdoptSkityTypeface(item.second, result);
            }
            *result = nullptr;
            return TEXTRA_STATUS_OK;
          };
      api.make_from_file = [](void*, void*, const char* path, int32_t,
                              void** result) {
        return textra_host::AdoptSkityTypeface(
            skity::Typeface::MakeFromFile(path), result);
      };
      return api;
    }();
    return callbacks;
  }

 private:
  static SkityDemoFontManager& Manager(void* value) {
    return **static_cast<std::shared_ptr<SkityDemoFontManager>*>(value);
  }
  std::shared_ptr<skity::Typeface> Match(const char* family) const {
    auto iter = font_map_.find(family ? family : "sans-serif");
    return iter == font_map_.end() ? nullptr : iter->second;
  }
  std::unordered_map<std::string, std::shared_ptr<skity::Typeface>> font_map_;
};
}  // namespace serval::markdown::example
#endif  // MARKDOWN_EXAMPLE_SKITY_DEMO_SKITY_DEMO_FONT_MANAGER_H_
