// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/platform/harmony/internal/harmony_resource_loader_impl.h"

#include "markdown/platform/harmony/internal/harmony_utils.h"

namespace serval::markdown {
namespace {
template <typename... Args>
InlineViewPlaceholderSpec QueryPlaceholder(napi_env env,
                                           HarmonyValueRef& callback,
                                           Args... args) {
  if (callback.IsNull())
    return {};
  auto result =
      HarmonyValues::CallFunction(env, nullptr, callback.GetValue(), args...);
  napi_value flag;
  if (!result ||
      napi_get_named_property(env, result, "lazyable", &flag) != napi_ok ||
      !HarmonyValues::ConvertValue<bool>(env, flag))
    return {};
  auto number = [&](const char* name, float fallback) {
    napi_value property;
    double value;
    if (napi_get_named_property(env, result, name, &property) != napi_ok ||
        napi_get_value_double(env, property, &value) != napi_ok)
      return fallback;
    return static_cast<float>(value);
  };
  return {{number("width", -1), number("height", -1), number("baseline", 0)},
          static_cast<MarkdownVerticalAlign>(
              static_cast<int>(number("verticalAlign", 0))),
          number("verticalAlignLength", 0),
          true};
}
}  // namespace
HarmonyResourceLoaderImpl::HarmonyResourceLoaderImpl(napi_env env)
    : env_(env) {}

OH_Drawing_Font* HarmonyResourceLoaderImpl::LoadFont(const char* family,
                                                     int32_t weight,
                                                     int32_t style) {
  if (font_loader_.IsNull()) {
    return nullptr;
  }
  return nullptr;
}
ArkUI_NodeHandle HarmonyResourceLoaderImpl::LoadInlineView(const char* id,
                                                           float max_width,
                                                           float max_height) {
  if (inline_view_loader_.IsNull()) {
    return nullptr;
  }
  auto value = HarmonyValues::CallFunction(env_, nullptr,
                                           inline_view_loader_.GetValue(), id);
  if (value == nullptr) {
    return nullptr;
  }
  return HarmonyValues::ConvertValue<ArkUI_NodeHandle>(env_, value);
}
ArkUI_NodeHandle HarmonyResourceLoaderImpl::LoadImageView(
    const char* src, float desire_width, float desire_height, float max_width,
    float max_height, float border_radius) {
  if (image_loader_.IsNull())
    return nullptr;
  auto result = HarmonyValues::CallFunction(
      env_, nullptr, image_loader_.GetValue(), src, desire_width, desire_height,
      max_width, max_height, border_radius);
  return result ? HarmonyValues::ConvertValue<ArkUI_NodeHandle>(env_, result)
                : nullptr;
}
HarmonyReplacementView HarmonyResourceLoaderImpl::LoadReplacementView(
    void* ud, int id, float max_width, float max_height) {
  if (replacement_view_loader_.IsNull()) {
    return {};
  }
  auto value = HarmonyValues::CallFunction(
      env_, nullptr, replacement_view_loader_.GetValue(), ud);
  if (value == nullptr) {
    return {};
  }
  HarmonyReplacementView result;
  result.view_ = HarmonyValues::ConvertValue<ArkUI_NodeHandle>(env_, value);
  result.alt_text_ = "v";
  return result;
}

ImagePlaceholderSpec HarmonyResourceLoaderImpl::MeasureImage(
    const char* src, float desire_width, float desire_height, float max_width,
    float max_height) {
  auto spec = QueryPlaceholder(env_, image_measurer_, src, desire_width,
                               desire_height, max_width, max_height);
  return {{spec.size_.width_, spec.size_.height_}, spec.lazyable_};
}
InlineViewPlaceholderSpec HarmonyResourceLoaderImpl::MeasureInlineView(
    const char* id, float max_width, float max_height) {
  return QueryPlaceholder(env_, inline_view_measurer_, id, max_width,
                          max_height);
}
DrawablePlaceholderSpec HarmonyResourceLoaderImpl::MeasureFormula(
    const char* formula, float font_size, float max_width, bool display_mode) {
  auto spec = QueryPlaceholder(env_, formula_measurer_, formula, font_size,
                               max_width, display_mode);
  return {spec.size_, spec.lazyable_};
}
}  // namespace serval::markdown
