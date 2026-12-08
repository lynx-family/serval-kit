// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
#include "mock_markdown_canvas.h"
#include <utility>
#include "markdown/draw/markdown_path.h"
#include "markdown/element/markdown_document.h"
#include "markdown/utils/markdown_string_utils.h"
#include "mock_markdown_font.h"
#include "rapidjson/prettywriter.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"
#include "testing/markdown/mock_platform/mock_markdown_resource_loader.h"
namespace serval::markdown::testing {
textra_canvas_options_t MockMarkdownCanvas::NativeOptions() {
  static const auto api = [] {
    textra_backend_canvas_api_t api{};
    api.struct_size = sizeof(api);
    api.version = TEXTRA_ABI_VERSION;
    api.save = [](void* owner) {
      static_cast<MockMarkdownCanvas*>(owner)->Save();
      return TEXTRA_STATUS_OK;
    };
    api.restore = [](void* owner) {
      static_cast<MockMarkdownCanvas*>(owner)->Restore();
      return TEXTRA_STATUS_OK;
    };
    api.translate = [](void* owner, float x, float y) {
      static_cast<MockMarkdownCanvas*>(owner)->Translate(x, y);
      return TEXTRA_STATUS_OK;
    };
    api.clip_rect = [](void* owner, float l, float t, float r, float b,
                       textra_bool_t antialias) {
      static_cast<MockMarkdownCanvas*>(owner)->ClipRect(l, t, r, b, antialias);
      return TEXTRA_STATUS_OK;
    };
    api.draw_line = [](void* owner, float x1, float y1, float x2, float y2,
                       const textra_paint_t* paint) {
      static_cast<MockMarkdownCanvas*>(owner)->DrawLine(x1, y1, x2, y2, paint);
      return TEXTRA_STATUS_OK;
    };
    api.draw_rect = [](void* owner, float l, float t, float r, float b,
                       const textra_paint_t* paint) {
      static_cast<MockMarkdownCanvas*>(owner)->DrawRect(l, t, r, b, paint);
      return TEXTRA_STATUS_OK;
    };
    api.draw_circle = [](void* owner, float x, float y, float radius,
                         const textra_paint_t* paint) {
      static_cast<MockMarkdownCanvas*>(owner)->DrawCircle(x, y, radius, paint);
      return TEXTRA_STATUS_OK;
    };
    api.draw_round_rect = [](void* owner, float l, float t, float r, float b,
                             float radius, const textra_paint_t* paint) {
      static_cast<MockMarkdownCanvas*>(owner)->DrawRoundRect(l, t, r, b, radius,
                                                             paint);
      return TEXTRA_STATUS_OK;
    };
    api.draw_glyphs = [](void* owner, const textra_font_t* font, uint32_t count,
                         const uint16_t* glyphs, textra_write_direction_t,
                         float ox, float oy, const float* x, const float* y,
                         const textra_paint_t* paint) {
      static_cast<MockMarkdownCanvas*>(owner)->DrawGlyphs(font, count, glyphs,
                                                          ox, oy, x, y, paint);
      return TEXTRA_STATUS_OK;
    };
    return api;
  }();
  textra_canvas_options_t options{};
  options.struct_size = sizeof(options);
  options.backend = MockMarkdownBackend();
  options.native_canvas = this;
  options.callbacks = &api;
  return options;
}

rapidjson::Value MockMarkdownCanvas::MakeRect(float left, float top,
                                              float right, float bottom) {
  auto& allocator = result_.GetAllocator();
  rapidjson::Value value;
  value.SetObject();
  value.AddMember("left", left + context_.translate_.x_, allocator);
  value.AddMember("top", top + context_.translate_.y_, allocator);
  value.AddMember("right", right + context_.translate_.x_, allocator);
  value.AddMember("bottom", bottom + context_.translate_.y_, allocator);
  return value;
}

rapidjson::Value MockMarkdownCanvas::MakePoint(float x, float y) {
  auto& allocator = result_.GetAllocator();
  rapidjson::Value value;
  value.SetObject();
  value.AddMember("x", x + context_.translate_.x_, allocator);
  value.AddMember("y", y + context_.translate_.y_, allocator);
  return value;
}
rapidjson::Value MockMarkdownCanvas::MakePainter(
    const textra_paint_t* painter) {
  auto& allocator = result_.GetAllocator();
  rapidjson::Value value;
  value.SetObject();
  if (painter == nullptr)
    return value;
  float stroke_width = 0, text_size = 14;
  uint32_t fill_color = 0, stroke_color = 0;
  textra_bool_t bold = TEXTRA_FALSE, italic = TEXTRA_FALSE;
  textra_paint_get_stroke_width(painter, &stroke_width);
  textra_paint_get_text_size(painter, &text_size);
  textra_paint_get_fill_color(painter, &fill_color);
  textra_paint_get_stroke_color(painter, &stroke_color);
  textra_paint_get_fake_bold(painter, &bold);
  textra_paint_get_fake_italic(painter, &italic);
  value.AddMember("stroke_width", stroke_width, allocator);
  value.AddMember("fill_color", fill_color, allocator);
  value.AddMember("stroke_color", stroke_color, allocator);
  value.AddMember("text_size", text_size, allocator);
  value.AddMember("bold", bold != 0, allocator);
  value.AddMember("italic", italic != 0, allocator);
  return value;
}
rapidjson::Value MockMarkdownCanvas::MakePainter(const MarkdownPaint* painter) {
  if (!painter)
    return MakePainter(static_cast<const textra_paint_t*>(nullptr));
  serval::text::Paint view;
  if (serval::text::CreateHandle(view, textra_paint_create) != TEXTRA_STATUS_OK)
    return MakePainter(static_cast<const textra_paint_t*>(nullptr));
  textra_paint_set_stroke_width(view.get(), painter->GetStrokeWidth());
  textra_paint_set_fill_color(view.get(), painter->GetFillColor());
  textra_paint_set_stroke_color(view.get(), painter->GetStrokeColor());
  textra_paint_set_text_size(view.get(), 14);
  return MakePainter(view.get());
}
rapidjson::Value MockMarkdownCanvas::MakePoints(float* x, float* y,
                                                uint32_t count) {
  auto& allocator = result_.GetAllocator();
  rapidjson::Value value;
  value.SetArray();
  for (auto i = 0u; i < count; i++) {
    value.PushBack(MakePoint(x[i], y[i]), allocator);
  }
  return value;
}
rapidjson::Value MockMarkdownCanvas::MakeFont(uint32_t id) {
  auto& allocator = result_.GetAllocator();
  rapidjson::Value value;
  value.SetString(resource_loader_->family_cache_[id], allocator);
  return value;
}

rapidjson::Value MockMarkdownCanvas::MakeGradient(
    MarkdownLinearGradient* gradient) {
  auto& allocator = result_.GetAllocator();
  rapidjson::Value value;
  value.SetObject();
  if (gradient == nullptr) {
    return value;
  }
  value.AddMember("start", MakePoint(gradient->start.x_, gradient->start.y_),
                  allocator);
  value.AddMember("end", MakePoint(gradient->end.x_, gradient->end.y_),
                  allocator);
  rapidjson::Value colors;
  colors.SetArray();
  for (const auto color : gradient->colors) {
    colors.PushBack(color, allocator);
  }
  value.AddMember("colors", std::move(colors), allocator);
  rapidjson::Value stops;
  stops.SetArray();
  for (const auto stop : gradient->stops) {
    stops.PushBack(stop, allocator);
  }
  value.AddMember("stops", std::move(stops), allocator);
  return value;
}

std::string MockMarkdownCanvas::GetResult() const {
  rapidjson::StringBuffer s;
  rapidjson::PrettyWriter writer(s);
  writer.SetIndent(' ', 2);
  result_.Accept(writer);
  return s.GetString();
}

void MockMarkdownCanvas::StartPaint() {
  result_.SetArray();
  current_.SetArray();
}
void MockMarkdownCanvas::EndPaint() {
  if (!current_.Empty()) {
    result_.PushBack(current_, result_.GetAllocator());
  }
}
void MockMarkdownCanvas::Save() {
  context_stack_.emplace_back(context_);
}
void MockMarkdownCanvas::Restore() {
  context_ = context_stack_.back();
  context_stack_.pop_back();
}
void MockMarkdownCanvas::Translate(const float dx, const float dy) {
  context_.translate_ += PointF{dx, dy};
}

void MockMarkdownCanvas::ClipRect(float left, float top, float right,
                                  float bottom, bool doAntiAlias) {
  rapidjson::Value op;
  op.SetObject();
  op.AddMember("op", "clip", result_.GetAllocator());
  op.AddMember("rect", MakeRect(left, top, right, bottom),
               result_.GetAllocator());
  current_.PushBack(op, result_.GetAllocator());
}

void MockMarkdownCanvas::DrawLine(float x1, float y1, float x2, float y2,
                                  const textra_paint_t* painter) {
  rapidjson::Value op;
  op.SetObject();
  op.AddMember("op", "line", result_.GetAllocator());
  op.AddMember("p1", MakePoint(x1, y1), result_.GetAllocator());
  op.AddMember("p2", MakePoint(x2, y2), result_.GetAllocator());
  op.AddMember("painter", MakePainter(painter), result_.GetAllocator());
  current_.PushBack(op, result_.GetAllocator());
}
void MockMarkdownCanvas::DrawRect(float left, float top, float right,
                                  float bottom, const textra_paint_t* painter) {
  rapidjson::Value op;
  op.SetObject();
  op.AddMember("op", "rect", result_.GetAllocator());
  op.AddMember("rect", MakeRect(left, top, right, bottom),
               result_.GetAllocator());
  op.AddMember("painter", MakePainter(painter), result_.GetAllocator());
  current_.PushBack(op, result_.GetAllocator());
}

void MockMarkdownCanvas::DrawCircle(float x, float y, float radius,
                                    const textra_paint_t* painter) {
  rapidjson::Value op;
  op.SetObject();
  op.AddMember("op", "circle", result_.GetAllocator());
  op.AddMember("center", MakePoint(x, y), result_.GetAllocator());
  op.AddMember("radius", radius, result_.GetAllocator());
  op.AddMember("painter", MakePainter(painter), result_.GetAllocator());
  current_.PushBack(op, result_.GetAllocator());
}

void MockMarkdownCanvas::DrawGlyphs(const textra_font_t* font,
                                    uint32_t glyph_count,
                                    const uint16_t* glyphs, float origin_x,
                                    float origin_y, const float* x,
                                    const float* y,
                                    const textra_paint_t* painter) {
  rapidjson::Value op;
  op.SetObject();
  op.AddMember("op", "glyphs", result_.GetAllocator());
  const auto t = U16StringToU8(std::u16string_view(
      reinterpret_cast<const char16_t*>(glyphs), glyph_count));
  op.AddMember("text", t, result_.GetAllocator());
  op.AddMember("font", MakeFont(0), result_.GetAllocator());
  op.AddMember("origin", MakePoint(origin_x, origin_y), result_.GetAllocator());
  op.AddMember("painter", MakePainter(painter), result_.GetAllocator());
  op["painter"]["text_size"].SetFloat(textra_font_get_size(font));
  current_.PushBack(op, result_.GetAllocator());
}

void MockMarkdownCanvas::DrawImage(const char* src, float left, float top,
                                   float right, float bottom,
                                   const textra_paint_t* painter) {
  rapidjson::Value op;
  op.SetObject();
  op.AddMember("op", "image", result_.GetAllocator());
  op.AddMember("src", std::string(src), result_.GetAllocator());
  op.AddMember("rect", MakeRect(left, top, right, bottom),
               result_.GetAllocator());
  current_.PushBack(op, result_.GetAllocator());
}
void MockMarkdownCanvas::DrawView(const char* src, float left, float top,
                                  float right, float bottom) {
  rapidjson::Value op;
  op.SetObject();
  op.AddMember("op", "view", result_.GetAllocator());
  op.AddMember("id", std::string(src), result_.GetAllocator());
  op.AddMember("rect", MakeRect(left, top, right, bottom),
               result_.GetAllocator());
  current_.PushBack(op, result_.GetAllocator());
}

void MockMarkdownCanvas::DrawRoundRect(float left, float top, float right,
                                       float bottom, float radius,
                                       const textra_paint_t* painter) {
  rapidjson::Value op;
  op.SetObject();
  op.AddMember("op", "round rect", result_.GetAllocator());
  op.AddMember("radius", radius, result_.GetAllocator());
  op.AddMember("rect", MakeRect(left, top, right, bottom),
               result_.GetAllocator());
  current_.PushBack(op, result_.GetAllocator());
}

void MockMarkdownCanvas::ClipPath(MarkdownPath* path) {
  rapidjson::Value op;
  op.SetObject();
  op.AddMember("op", "clip path", result_.GetAllocator());
  op.AddMember("path", MakePath(path), result_.GetAllocator());
  current_.PushBack(op, result_.GetAllocator());
}

void MockMarkdownCanvas::DrawDelegateOnPath(MarkdownInlineObject* run_delegate,
                                            MarkdownPath* path,
                                            MarkdownPaint* painter) {
  ClipPath(path);
  const auto* delegate = static_cast<const MockDelegate*>(run_delegate);
  if (delegate != nullptr && delegate->type_ == MockDelegateType::kGradient) {
    const auto* gradient = static_cast<const MockGradient*>(delegate);
    rapidjson::Value op;
    op.SetObject();
    op.AddMember("op", "gradient", result_.GetAllocator());
    op.AddMember("gradient", std::string(gradient->gradient_),
                 result_.GetAllocator());
    current_.PushBack(op, result_.GetAllocator());
  } else {
    run_delegate->Draw(this, 0, 0);
  }
}

void MockMarkdownCanvas::DrawMarkdownPath(MarkdownPath* path,
                                          MarkdownPaint* painter) {
  rapidjson::Value op;
  op.SetObject();
  op.AddMember("op", "draw path", result_.GetAllocator());
  op.AddMember("painter", MakePainter(painter), result_.GetAllocator());
  op.AddMember("path", MakePath(path), result_.GetAllocator());
  current_.PushBack(op, result_.GetAllocator());
}

void MockMarkdownCanvas::DrawLinearGradientOnRect(
    MarkdownLinearGradient* gradient, RectF rect, MarkdownPaint* painter) {
  rapidjson::Value op;
  op.SetObject();
  op.AddMember("op", "gradient rect", result_.GetAllocator());
  op.AddMember("gradient", MakeGradient(gradient), result_.GetAllocator());
  op.AddMember("rect",
               MakeRect(rect.GetLeft(), rect.GetTop(), rect.GetRight(),
                        rect.GetBottom()),
               result_.GetAllocator());
  op.AddMember("painter", MakePainter(painter), result_.GetAllocator());
  current_.PushBack(op, result_.GetAllocator());
}

void MockMarkdownCanvas::DrawLinearGradientOnPath(
    MarkdownLinearGradient* gradient, MarkdownPath* path, RectF bounds,
    MarkdownPaint* painter) {
  rapidjson::Value op;
  op.SetObject();
  op.AddMember("op", "gradient path", result_.GetAllocator());
  op.AddMember("gradient", MakeGradient(gradient), result_.GetAllocator());
  op.AddMember("path", MakePath(path), result_.GetAllocator());
  op.AddMember("bounds",
               MakeRect(bounds.GetLeft(), bounds.GetTop(), bounds.GetRight(),
                        bounds.GetBottom()),
               result_.GetAllocator());
  op.AddMember("painter", MakePainter(painter), result_.GetAllocator());
  current_.PushBack(op, result_.GetAllocator());
}

rapidjson::Value MockMarkdownCanvas::MakePath(MarkdownPath* path) {
  rapidjson::Value p;
  p.SetArray();
  for (auto& op : path->path_ops_) {
    rapidjson::Value o;
    o.SetObject();
    switch (op.op_) {
      case MarkdownPath::kArc: {
        o.AddMember("type", "arc", result_.GetAllocator());
        auto& arc = op.data_.arc_;
        o.AddMember("center", MakePoint(arc.center_.x_, arc.center_.y_),
                    result_.GetAllocator());
        o.AddMember("radius", arc.radius_, result_.GetAllocator());
        o.AddMember("start", arc.start_angle_, result_.GetAllocator());
        o.AddMember("end", arc.end_angle_, result_.GetAllocator());
      } break;
      case MarkdownPath::kOval: {
        o.AddMember("type", "oval", result_.GetAllocator());
        auto& rect = op.data_.rect_;
        o.AddMember("rect",
                    MakeRect(rect.GetLeft(), rect.GetTop(), rect.GetRight(),
                             rect.GetBottom()),
                    result_.GetAllocator());
      } break;
      case MarkdownPath::kRect: {
        o.AddMember("type", "rect", result_.GetAllocator());
        auto& rect = op.data_.rect_;
        o.AddMember("rect",
                    MakeRect(rect.GetLeft(), rect.GetTop(), rect.GetRight(),
                             rect.GetBottom()),
                    result_.GetAllocator());
      } break;
      case MarkdownPath::kRoundRect: {
        o.AddMember("type", "round rect", result_.GetAllocator());
        auto& rect = op.data_.round_rect_;
        o.AddMember("rect",
                    MakeRect(rect.rect_.GetLeft(), rect.rect_.GetTop(),
                             rect.rect_.GetRight(), rect.rect_.GetBottom()),
                    result_.GetAllocator());
        o.AddMember("radius", MakePoint(rect.radius_x_, rect.radius_y_),
                    result_.GetAllocator());
      } break;
      case MarkdownPath::kMoveTo: {
        o.AddMember("type", "move", result_.GetAllocator());
        auto& point = op.data_.point_;
        o.AddMember("point", MakePoint(point.x_, point.y_),
                    result_.GetAllocator());
      } break;
      case MarkdownPath::kLineTo: {
        o.AddMember("type", "line", result_.GetAllocator());
        auto& point = op.data_.point_;
        o.AddMember("point", MakePoint(point.x_, point.y_),
                    result_.GetAllocator());
      } break;
      case MarkdownPath::kCubicTo: {
        o.AddMember("type", "cubic", result_.GetAllocator());
        auto& cubic = op.data_.cubic_;
        o.AddMember("c1", MakePoint(cubic.control_1_.x_, cubic.control_1_.y_),
                    result_.GetAllocator());
        o.AddMember("c2", MakePoint(cubic.control_2_.x_, cubic.control_2_.y_),
                    result_.GetAllocator());
        o.AddMember("end", MakePoint(cubic.end_.x_, cubic.end_.y_),
                    result_.GetAllocator());
      } break;
      case MarkdownPath::kQuadTo: {
        o.AddMember("type", "quad", result_.GetAllocator());
        auto& quad = op.data_.quad_;
        o.AddMember("control", MakePoint(quad.control_.x_, quad.control_.y_),
                    result_.GetAllocator());
        o.AddMember("end", MakePoint(quad.end_.x_, quad.end_.y_),
                    result_.GetAllocator());
      } break;
      default:
        break;
    }
    p.PushBack(o, result_.GetAllocator());
  }
  return p;
}
void MockMarkdownCanvas::BeginViewDraw(int32_t id, const char* name) {
  if (!current_.Empty()) {
    result_.PushBack(current_, result_.GetAllocator());
  }
  current_.SetArray();
  rapidjson::Value begin;
  begin.SetObject();
  begin.AddMember("id", id, result_.GetAllocator());
  rapidjson::Value nv;
  nv.SetString(name, result_.GetAllocator());
  begin.AddMember("name", nv, result_.GetAllocator());
  current_.PushBack(begin, result_.GetAllocator());
}
void MockMarkdownCanvas::EndViewDraw() {
  if (!current_.Empty()) {
    result_.PushBack(current_, result_.GetAllocator());
  }
  current_.SetArray();
}
}  // namespace serval::markdown::testing
