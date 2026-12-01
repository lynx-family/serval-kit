// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
#ifndef MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_ANDROID_INTERNAL_SERIALIZED_JAVA_CANVAS_HELPER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_ANDROID_INTERNAL_SERIALIZED_JAVA_CANVAS_HELPER_H_

#include <textra/capi/textra.h>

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
    options.userdata = const_cast<char*>(&kContextTag);
    return options;
  }
  static SerializedJavaCanvas* FromCallback(textra_canvas_t* canvas) {
    textra_rendering_backend_t backend = 0;
    void* native = nullptr;
    void* tag = nullptr;
    if (textra_canvas_get_native_context(canvas, &backend, &native, &tag) !=
            TEXTRA_STATUS_OK ||
        backend != TEXTRA_RENDERING_BACKEND_ANDROID || tag != &kContextTag)
      return nullptr;
    return static_cast<SerializedJavaCanvas*>(native);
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
  void WritePaint(const textra_backend_paint_t& paint) {
    stream_.WriteFloat(paint.stroke_width);
    stream_.WriteInt32(paint.fill_color);
    stream_.WriteInt32(paint.stroke_color);
    stream_.WriteFloat(paint.text_size);
    stream_.WriteFloat(paint.text_skew);
    int8_t flags = static_cast<int8_t>(paint.cap & 0x3);
    if (paint.bold)
      flags |= 1 << 2;
    if (paint.italic)
      flags |= 1 << 3;
    if (paint.underline)
      flags |= 1 << 4;
    if (paint.gradient)
      flags |= 1 << 5;
    stream_.WriteInt8(flags);
    if (!paint.gradient)
      return;
    const auto& fill = *paint.gradient;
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
      api.version = TEXTRA_CANVAS_API_VERSION;
      api.save = [](void*, void* native) {
        static_cast<SerializedJavaCanvas*>(native)->Op(
            SerializedCanvasOp::kSave);
        return TEXTRA_STATUS_OK;
      };
      api.restore = [](void*, void* native) {
        static_cast<SerializedJavaCanvas*>(native)->Op(
            SerializedCanvasOp::kRestore);
        return TEXTRA_STATUS_OK;
      };
      api.translate = [](void*, void* native, float x, float y) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        canvas.Op(SerializedCanvasOp::kTranslate);
        canvas.stream_.WriteFloat(x);
        canvas.stream_.WriteFloat(y);
        return TEXTRA_STATUS_OK;
      };
      api.clip_rect = [](void*, void* native, float left, float top,
                         float right, float bottom, textra_bool_t) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        canvas.Op(SerializedCanvasOp::kClipRect);
        canvas.Rect(left, top, right, bottom);
        return TEXTRA_STATUS_OK;
      };
      api.draw_line = [](void*, void* native, float x1, float y1, float x2,
                         float y2, const textra_backend_paint_t* paint) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        canvas.Op(SerializedCanvasOp::kDrawLine);
        canvas.Rect(x1, y1, x2, y2);
        canvas.WritePaint(*paint);
        return TEXTRA_STATUS_OK;
      };
      api.draw_rect = [](void*, void* native, float left, float top,
                         float right, float bottom,
                         const textra_backend_paint_t* paint) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        canvas.Op(SerializedCanvasOp::kDrawRect);
        canvas.Rect(left, top, right, bottom);
        canvas.WritePaint(*paint);
        return TEXTRA_STATUS_OK;
      };
      api.draw_round_rect = [](void*, void* native, float left, float top,
                               float right, float bottom, float radius,
                               const textra_backend_paint_t* paint) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        canvas.Op(SerializedCanvasOp::kDrawRoundRect);
        canvas.Rect(left, top, right, bottom);
        canvas.stream_.WriteFloat(radius);
        canvas.WritePaint(*paint);
        return TEXTRA_STATUS_OK;
      };
      api.draw_circle = [](void*, void* native, float x, float y, float radius,
                           const textra_backend_paint_t* paint) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        canvas.Op(SerializedCanvasOp::kDrawCircle);
        canvas.stream_.WriteFloat(x);
        canvas.stream_.WriteFloat(y);
        canvas.stream_.WriteFloat(radius);
        canvas.WritePaint(*paint);
        return TEXTRA_STATUS_OK;
      };
      api.draw_glyphs = [](void*, void* native, void* face, uint32_t count,
                           const uint16_t* glyphs, const char*,
                           uint32_t text_bytes, float origin_x, float origin_y,
                           float* x, float*,
                           const textra_backend_paint_t* paint) {
        auto& canvas = *static_cast<SerializedJavaCanvas*>(native);
        if (!count)
          return TEXTRA_STATUS_OK;
        const auto id = reinterpret_cast<uintptr_t>(face);
        if (id > std::numeric_limits<uint32_t>::max())
          return canvas.status_ = TEXTRA_STATUS_BACKEND_MISMATCH;
        canvas.Op(SerializedCanvasOp::kDrawText);
        canvas.stream_.WriteType(static_cast<uint32_t>(id));
        canvas.stream_.WriteInt32(count);
        // Android shaping uses a one-byte marker for RTL logical text.
        const bool rtl = text_bytes == 1;
        for (uint32_t i = 0; i < count; ++i)
          canvas.stream_.WriteType(glyphs[rtl ? count - 1 - i : i]);
        canvas.stream_.WriteFloat(x[0] + origin_x);
        canvas.stream_.WriteFloat(origin_y);
        canvas.WritePaint(*paint);
        return TEXTRA_STATUS_OK;
      };
      return api;
    }();
    return callbacks;
  }
  inline static const char kContextTag = 0;
  BufferOutputStream stream_{true};
  textra_status_t status_ = TEXTRA_STATUS_OK;
};
}  // namespace serval::markdown::internal
#endif  // MARKDOWN_INCLUDE_MARKDOWN_PLATFORM_ANDROID_INTERNAL_SERIALIZED_JAVA_CANVAS_HELPER_H_
