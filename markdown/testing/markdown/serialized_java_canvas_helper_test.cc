// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "markdown/platform/android/internal/serialized_java_canvas_helper.h"
#include "markdown/utils/textra_handle.h"

namespace serval {
namespace markdown {

namespace {
serval::text::Paint DefaultPaint() {
  serval::text::Paint paint;
  serval::text::CreateHandle(paint, textra_paint_create);
  textra_paint_set_text_size(paint.get(), 14);
  return paint;
}
serval::text::Font ProtocolFont(uintptr_t id, float size) {
  static int native_typeface;
  textra_backend_typeface_api_t api{};
  api.struct_size = sizeof(api);
  api.version = TEXTRA_ABI_VERSION;
  api.destroy = [](void*, void*) {
  };
  api.font_style = [](void*, void*, textra_font_style_t* out) {
    *out = {400, 5, 0};
    return TEXTRA_STATUS_OK;
  };
  api.get_native_font = [](void* userdata, void*, const void** out) {
    *out = userdata;
    return TEXTRA_STATUS_OK;
  };
  textra_typeface_options_t options{};
  options.struct_size = sizeof(options);
  options.backend = TEXTRA_RENDERING_BACKEND_SKIA;
  options.native_font = &native_typeface;
  options.callbacks = &api;
  options.userdata = reinterpret_cast<void*>(id);
  serval::text::FontDescriptor descriptor;
  if (serval::text::CreateHandle(descriptor, textra_font_descriptor_create) !=
          TEXTRA_STATUS_OK ||
      textra_font_descriptor_set_typeface(descriptor.get(), &options) !=
          TEXTRA_STATUS_OK)
    return {};
  serval::text::Typeface face;
  if (serval::text::CreateHandle(face, textra_font_descriptor_get_typeface,
                                 descriptor.get()) != TEXTRA_STATUS_OK)
    return {};
  return serval::text::Font(textra_font_create(face.get(), size));
}
class CommandReader {
 public:
  explicit CommandReader(BufferOutputStream& buffer)
      : data_(buffer.GetBuffer()), size_(buffer.GetSize()) {}

  template <typename T>
  T Read() {
    T value{};
    EXPECT_LE(offset_ + sizeof(T), size_);
    if (offset_ + sizeof(T) <= size_) {
      std::memcpy(&value, data_ + offset_, sizeof(T));
      offset_ += sizeof(T);
    }
    return value;
  }

  void ExpectDefaultPaint(uint8_t flags = 0) {
    EXPECT_FLOAT_EQ(Read<float>(), 0);
    EXPECT_EQ(Read<uint32_t>(), 0u);
    EXPECT_EQ(Read<uint32_t>(), 0u);
    EXPECT_FLOAT_EQ(Read<float>(), 14);
    EXPECT_FLOAT_EQ(Read<float>(), 0);
    EXPECT_EQ(Read<uint8_t>(), flags);
  }

  void ExpectEnd() { EXPECT_EQ(offset_, size_); }

 private:
  const uint8_t* data_;
  size_t size_;
  size_t offset_ = 0;
};
}  // namespace

TEST(SerializedJavaCanvasHelper, KeepsExistingBufferDefaultByteOrder) {
  BufferOutputStream buffer;
  buffer.WriteInt32(0x01020304);
  const std::vector<uint8_t> expected = {1, 2, 3, 4};
  EXPECT_EQ(std::vector<uint8_t>(buffer.GetBuffer(),
                                 buffer.GetBuffer() + buffer.GetSize()),
            expected);
}

TEST(SerializedJavaCanvasHelper,
     PreservesJavaTransformOpcodesAndFloatEncoding) {
  internal::SerializedJavaCanvas canvas;
  auto options = canvas.Options();
  const auto& api = *options.callbacks;
  api.save(options.native_canvas);
  api.translate(options.native_canvas, 1.f, 2.f);
  api.restore(options.native_canvas);
  const std::vector<uint8_t> expected = {2, 4, 0, 0,    0x80, 0x3f,
                                         0, 0, 0, 0x40, 3};
  auto& buffer = canvas.GetBuffer();
  EXPECT_EQ(std::vector<uint8_t>(buffer.GetBuffer(),
                                 buffer.GetBuffer() + buffer.GetSize()),
            expected);
  canvas.ClearBuffer();
  EXPECT_EQ(buffer.GetSize(), 0u);
  api.save(options.native_canvas);
  ASSERT_EQ(buffer.GetSize(), 1u);
  EXPECT_EQ(buffer.GetBuffer()[0], 2u);
}

TEST(SerializedJavaCanvasHelper, PreservesPaintAndLinearGradientEncoding) {
  internal::SerializedJavaCanvas canvas;
  auto options = canvas.Options();
  const auto& api = *options.callbacks;
  auto paint = DefaultPaint();
  textra_paint_set_fill_color(paint.get(), 0xff030201);
  textra_paint_set_stroke_width(paint.get(), 1.f);
  textra_paint_set_text_size(paint.get(), 16.f);
  api.draw_rect(options.native_canvas, 1, 2, 3, 4, paint.get());
  std::vector<uint8_t> expected = {
      14, 0, 0,    0x80, 0x3f, 0,    0,    0,    0x40, 0, 0, 0x40, 0x40,
      0,  0, 0x80, 0x40, 0,    0,    0x80, 0x3f, 1,    2, 3, 0xff, 0,
      0,  0, 0,    0,    0,    0x80, 0x41, 0,    0,    0, 0, 0x40};
  auto& buffer = canvas.GetBuffer();
  EXPECT_EQ(std::vector<uint8_t>(buffer.GetBuffer(),
                                 buffer.GetBuffer() + buffer.GetSize()),
            expected);

  const uint32_t colors[] = {0xff030201, 0xff060504};
  const float positions[] = {0, 1};
  textra_resolved_gradient_t gradient{};
  gradient.struct_size = sizeof(gradient);
  gradient.type = TEXTRA_GRADIENT_TYPE_LINEAR;
  gradient.end = {1, 2};
  gradient.colors = colors;
  gradient.positions = positions;
  gradient.stop_count = 2;
  ASSERT_EQ(textra_paint_set_fill_gradient(paint.get(), &gradient),
            TEXTRA_STATUS_OK);
  canvas.ClearBuffer();
  api.draw_rect(options.native_canvas, 1, 2, 3, 4, paint.get());
  expected.back() = 0x60;
  const std::vector<uint8_t> gradient_bytes = {
      1, 0, 0, 0, 0, 0,    0, 0, 0, 0,    0, 0x80, 0x3f, 0, 0, 0, 0x40, 2,   0,
      0, 0, 1, 2, 3, 0xff, 4, 5, 6, 0xff, 0, 0,    0,    0, 0, 0, 0x80, 0x3f};
  expected.insert(expected.end(), gradient_bytes.begin(), gradient_bytes.end());
  EXPECT_EQ(std::vector<uint8_t>(buffer.GetBuffer(),
                                 buffer.GetBuffer() + buffer.GetSize()),
            expected);
}

TEST(SerializedJavaCanvasHelper, PreservesClipAndShapeCommands) {
  internal::SerializedJavaCanvas canvas;
  auto options = canvas.Options();
  const auto& api = *options.callbacks;
  auto paint = DefaultPaint();
  api.clip_rect(options.native_canvas, 1, 2, 3, 4, TEXTRA_TRUE);
  api.draw_line(options.native_canvas, 5, 6, 7, 8, paint.get());
  textra_paint_set_fake_bold(paint.get(), 1);
  textra_paint_set_fake_italic(paint.get(), 1);
  textra_paint_set_underline(paint.get(), 1);
  textra_paint_set_cap(paint.get(), 1);
  api.draw_circle(options.native_canvas, 9, 10, 11, paint.get());
  api.draw_round_rect(options.native_canvas, 12, 13, 14, 15, 16, paint.get());

  CommandReader reader(canvas.GetBuffer());
  EXPECT_EQ(reader.Read<uint8_t>(), 8u);
  for (float value : {1.f, 2.f, 3.f, 4.f}) {
    EXPECT_FLOAT_EQ(reader.Read<float>(), value);
  }
  EXPECT_EQ(reader.Read<uint8_t>(), 13u);
  for (float value : {5.f, 6.f, 7.f, 8.f}) {
    EXPECT_FLOAT_EQ(reader.Read<float>(), value);
  }
  reader.ExpectDefaultPaint();
  EXPECT_EQ(reader.Read<uint8_t>(), 16u);
  for (float value : {9.f, 10.f, 11.f}) {
    EXPECT_FLOAT_EQ(reader.Read<float>(), value);
  }
  reader.ExpectDefaultPaint(0x1d);
  EXPECT_EQ(reader.Read<uint8_t>(), 27u);
  for (float value : {12.f, 13.f, 14.f, 15.f, 16.f}) {
    EXPECT_FLOAT_EQ(reader.Read<float>(), value);
  }
  reader.ExpectDefaultPaint(0x1d);
  reader.ExpectEnd();
}

TEST(SerializedJavaCanvasHelper, PreservesGlyphOrderAndOrigin) {
  internal::SerializedJavaCanvas canvas;
  auto options = canvas.Options();
  const auto& api = *options.callbacks;
  auto font = ProtocolFont(1, 14);
  ASSERT_NE(font, nullptr);
  auto paint = DefaultPaint();
  const uint16_t glyphs[] = {0x1234, 0x5678};
  float x[] = {2, 5};
  float y[] = {0, 0};
  api.draw_glyphs(options.native_canvas, font.get(), 0, nullptr,
                  TEXTRA_WRITE_DIRECTION_LTR, 0, 0, nullptr, nullptr,
                  paint.get());
  EXPECT_EQ(canvas.GetBuffer().GetSize(), 0u);
  for (uint32_t text_bytes : {0u, 1u}) {
    canvas.ClearBuffer();
    ASSERT_EQ(api.draw_glyphs(options.native_canvas, font.get(), 2, glyphs,
                              text_bytes ? TEXTRA_WRITE_DIRECTION_RTL
                                         : TEXTRA_WRITE_DIRECTION_LTR,
                              10, 20, x, y, paint.get()),
              TEXTRA_STATUS_OK);
    CommandReader reader(canvas.GetBuffer());
    EXPECT_EQ(reader.Read<uint8_t>(), 20u);
    EXPECT_EQ(reader.Read<uint32_t>(), 1u);
    EXPECT_EQ(reader.Read<int32_t>(), 2);
    EXPECT_EQ(reader.Read<uint16_t>(), glyphs[text_bytes == 1 ? 1 : 0]);
    EXPECT_EQ(reader.Read<uint16_t>(), glyphs[text_bytes == 1 ? 0 : 1]);
    EXPECT_FLOAT_EQ(reader.Read<float>(), 12);
    EXPECT_FLOAT_EQ(reader.Read<float>(), 20);
    reader.ExpectDefaultPaint();
    reader.ExpectEnd();
  }
}

TEST(SerializedJavaCanvasHelper, PreservesRadialAndConicGradientEncoding) {
  for (auto type : {TEXTRA_GRADIENT_TYPE_RADIAL, TEXTRA_GRADIENT_TYPE_CONIC}) {
    internal::SerializedJavaCanvas canvas;
    auto options = canvas.Options();
    const auto& api = *options.callbacks;
    auto paint = DefaultPaint();
    const uint32_t colors[] = {0xff010203, 0xff040506};
    const float positions[] = {0.25f, 0.75f};
    textra_resolved_gradient_t gradient{};
    gradient.struct_size = sizeof(gradient);
    gradient.type = type;
    gradient.center = {3, 4};
    gradient.radius_x = 5;
    gradient.radius_y = 6;
    gradient.start_angle = 7;
    gradient.colors = colors;
    gradient.positions = positions;
    gradient.stop_count = 2;
    ASSERT_EQ(textra_paint_set_fill_gradient(paint.get(), &gradient),
              TEXTRA_STATUS_OK);
    api.draw_circle(options.native_canvas, 0, 1, 2, paint.get());

    CommandReader reader(canvas.GetBuffer());
    EXPECT_EQ(reader.Read<uint8_t>(), 16u);
    for (float value : {0.f, 1.f, 2.f}) {
      EXPECT_FLOAT_EQ(reader.Read<float>(), value);
    }
    reader.ExpectDefaultPaint(0x20);
    EXPECT_EQ(reader.Read<int8_t>(), static_cast<int8_t>(type));
    EXPECT_FLOAT_EQ(reader.Read<float>(), 3);
    EXPECT_FLOAT_EQ(reader.Read<float>(), 4);
    if (type == TEXTRA_GRADIENT_TYPE_RADIAL) {
      EXPECT_FLOAT_EQ(reader.Read<float>(), 5);
      EXPECT_FLOAT_EQ(reader.Read<float>(), 6);
    } else {
      EXPECT_FLOAT_EQ(reader.Read<float>(), 7);
    }
    EXPECT_EQ(reader.Read<int32_t>(), 2);
    EXPECT_EQ(reader.Read<uint32_t>(), 0xff010203u);
    EXPECT_EQ(reader.Read<uint32_t>(), 0xff040506u);
    EXPECT_FLOAT_EQ(reader.Read<float>(), 0.25f);
    EXPECT_FLOAT_EQ(reader.Read<float>(), 0.75f);
    reader.ExpectEnd();
  }
}

}  // namespace markdown
}  // namespace serval
