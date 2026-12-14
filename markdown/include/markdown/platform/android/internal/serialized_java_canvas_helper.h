// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
#ifndef MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_ANDROID_INTERNAL_SERIALIZED_JAVA_CANVAS_HELPER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_ANDROID_INTERNAL_SERIALIZED_JAVA_CANVAS_HELPER_H_

#include <textra/textra.h>

#include <cstdint>
#include <limits>

#include "markdown/platform/android/buffer_output_stream.h"

namespace serval::markdown::internal {
// Stable command values consumed by the Android Java canvas reader.
// These are host serialization records, independent of Textra's C++ classes.
enum class SerializedCanvasOp : uint8_t {
  kSave = 2,
  kRestore = 3,
  kTranslate = 4,
  kClipRect = 8,
  kDrawLine = 13,
  kDrawRect = 14,
  kDrawCircle = 16,
  kDrawText = 20,
  kDrawRunDelegate = 22,
  kDrawRoundRect = 27,
};
class SerializedJavaCanvas {
 public:
  textra_canvas_options_t Options() {
    textra_canvas_options_t options{};
    options.struct_size = sizeof(options);
    options.backend = TEXTRA_RENDERING_BACKEND_ANDROID;
    options.native_canvas = this;
    options.callbacks = &Callbacks();
    return options;
  }
  static SerializedJavaCanvas* FromCallback(textra_canvas_t* canvas) {
    if (!canvas || canvas->backend != TEXTRA_RENDERING_BACKEND_ANDROID ||
        canvas->callbacks != &Callbacks())
      return nullptr;
    return static_cast<SerializedJavaCanvas*>(canvas->native_canvas);
  }

  BufferOutputStream& GetBuffer() { return stream_; }
  textra_status_t Status() const { return status_; }
  void ClearBuffer() {
    stream_.Clear();
    status_ = TEXTRA_STATUS_OK;
  }
  void DrawRunDelegate(int id, float left, float top, float right, float bottom,
                       float radius = 0) {
    Op(SerializedCanvasOp::kDrawRunDelegate);
    stream_.WriteInt32(id);
    Rect(left, top, right, bottom);
    stream_.WriteFloat(radius);
  }

 private:
  void Op(SerializedCanvasOp op) {
    stream_.WriteType(static_cast<uint8_t>(op));
  }
  void Rect(float left, float top, float right, float bottom) {
    stream_.WriteFloat(left);
    stream_.WriteFloat(top);
    stream_.WriteFloat(right);
    stream_.WriteFloat(bottom);
  }
  void WritePaint(const textra_paint_t* paint,
                  const textra_font_t* font = nullptr) {
    float stroke_width = 0, text_size = 0, text_skew = 0;
    uint32_t fill_color = 0, stroke_color = 0;
    textra_paint_cap_t cap = TEXTRA_PAINT_CAP_BUTT;
    textra_bool_t bold = TEXTRA_FALSE, italic = TEXTRA_FALSE;
    textra_bool_t underline = TEXTRA_FALSE;
    textra_paint_get_stroke_width(paint, &stroke_width);
    textra_paint_get_fill_color(paint, &fill_color);
    textra_paint_get_stroke_color(paint, &stroke_color);
    textra_paint_get_text_size(paint, &text_size);
    textra_paint_get_text_skew(paint, &text_skew);
    textra_paint_get_cap(paint, &cap);
    textra_paint_get_fake_bold(paint, &bold);
    textra_paint_get_fake_italic(paint, &italic);
    textra_paint_get_underline(paint, &underline);
    const auto* gradient = textra_paint_get_gradient(paint);
    stream_.WriteFloat(stroke_width);
    stream_.WriteInt32(fill_color);
    stream_.WriteInt32(stroke_color);
    stream_.WriteFloat(font ? textra_font_get_size(font) : text_size);
    stream_.WriteFloat(text_skew);
    uint8_t flags = static_cast<uint8_t>(cap & 0x3);
    if (bold)
      flags |= 1 << 2;
    if (italic)
      flags |= 1 << 3;
    if (underline)
      flags |= 1 << 4;
    if (gradient)
      flags |= 1 << 5;
    if (textra_paint_has_fill_color(paint))
      flags |= 1 << 6;
    if (textra_paint_has_stroke_color(paint))
      flags |= 1 << 7;
    stream_.WriteInt8(static_cast<int8_t>(flags));
    if (!gradient)
      return;
    const auto& fill = *gradient;
    stream_.WriteInt8(fill.type);
    switch (fill.type) {
      case TEXTRA_GRADIENT_TYPE_LINEAR:
        Rect(fill.start.x, fill.start.y, fill.end.x, fill.end.y);
        break;
      case TEXTRA_GRADIENT_TYPE_RADIAL:
        Rect(fill.center.x, fill.center.y, fill.radius_x, fill.radius_y);
        break;
      case TEXTRA_GRADIENT_TYPE_CONIC:
        stream_.WriteFloat(fill.center.x);
        stream_.WriteFloat(fill.center.y);
        stream_.WriteFloat(fill.start_angle);
        break;
    }
    stream_.WriteInt32(fill.stop_count);
    for (uint32_t i = 0; i < fill.stop_count; ++i)
      stream_.WriteInt32(fill.colors[i]);
    for (uint32_t i = 0; i < fill.stop_count; ++i)
      stream_.WriteFloat(fill.positions[i]);
  }
  static const textra_backend_canvas_api_t& Callbacks() {
    static const auto callbacks = [] {
      textra_backend_canvas_api_t api{};
      api.struct_size = sizeof(api);
      api.version = TEXTRA_ABI_VERSION;
      api.save = [](void* native) {
        static_cast<SerializedJavaCanvas*>(native)->Op(
            SerializedCanvasOp::kSave);
        return TEXTRA_STATUS_OK;
      };
      api.restore = [](void* native) {
        static_cast<SerializedJavaCanvas*>(native)->Op(
            SerializedCanvasOp::kRestore);
        return TEXTRA_STATUS_OK;
      };
      api.translate = [](void* native, float x, float y) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        canvas.Op(SerializedCanvasOp::kTranslate);
        canvas.stream_.WriteFloat(x);
        canvas.stream_.WriteFloat(y);
        return TEXTRA_STATUS_OK;
      };
      api.clip_rect = [](void* native, float left, float top, float right,
                         float bottom, textra_bool_t) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        canvas.Op(SerializedCanvasOp::kClipRect);
        canvas.Rect(left, top, right, bottom);
        return TEXTRA_STATUS_OK;
      };
      api.draw_line = [](void* native, float x1, float y1, float x2, float y2,
                         const textra_paint_t* paint) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        canvas.Op(SerializedCanvasOp::kDrawLine);
        canvas.Rect(x1, y1, x2, y2);
        canvas.WritePaint(paint);
        return TEXTRA_STATUS_OK;
      };
      api.draw_rect = [](void* native, float left, float top, float right,
                         float bottom, const textra_paint_t* paint) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        canvas.Op(SerializedCanvasOp::kDrawRect);
        canvas.Rect(left, top, right, bottom);
        canvas.WritePaint(paint);
        return TEXTRA_STATUS_OK;
      };
      api.draw_round_rect = [](void* native, float left, float top, float right,
                               float bottom, float radius,
                               const textra_paint_t* paint) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        canvas.Op(SerializedCanvasOp::kDrawRoundRect);
        canvas.Rect(left, top, right, bottom);
        canvas.stream_.WriteFloat(radius);
        canvas.WritePaint(paint);
        return TEXTRA_STATUS_OK;
      };
      api.draw_circle = [](void* native, float x, float y, float radius,
                           const textra_paint_t* paint) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        canvas.Op(SerializedCanvasOp::kDrawCircle);
        canvas.stream_.WriteFloat(x);
        canvas.stream_.WriteFloat(y);
        canvas.stream_.WriteFloat(radius);
        canvas.WritePaint(paint);
        return TEXTRA_STATUS_OK;
      };
      api.draw_glyphs = [](void* native, const textra_font_t* font,
                           uint32_t count, const uint16_t* glyphs,
                           textra_write_direction_t direction, float origin_x,
                           float origin_y, const float* x, const float*,
                           const textra_paint_t* paint) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        if (!count)
          return TEXTRA_STATUS_OK;
        const auto id = reinterpret_cast<uintptr_t>(
            textra_typeface_get_native_font(textra_font_get_typeface(font)));
        if (id > std::numeric_limits<uint32_t>::max())
          return canvas.status_ = TEXTRA_STATUS_BACKEND_MISMATCH;
        canvas.Op(SerializedCanvasOp::kDrawText);
        canvas.stream_.WriteType(static_cast<uint32_t>(id));
        canvas.stream_.WriteInt32(count);
        // Preserve the logical-text order expected by Java drawText.
        const bool rtl = direction == TEXTRA_WRITE_DIRECTION_RTL;
        for (uint32_t i = 0; i < count; ++i)
          canvas.stream_.WriteType(glyphs[rtl ? count - 1 - i : i]);
        canvas.stream_.WriteFloat(x[0] + origin_x);
        canvas.stream_.WriteFloat(origin_y);
        canvas.WritePaint(paint, font);
        return TEXTRA_STATUS_OK;
      };
      return api;
    }();
    return callbacks;
  }
  BufferOutputStream stream_{true};
  textra_status_t status_ = TEXTRA_STATUS_OK;
};
}  // namespace serval::markdown::internal
#endif  // MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_ANDROID_INTERNAL_SERIALIZED_JAVA_CANVAS_HELPER_H_
