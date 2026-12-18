// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
#ifndef MARKDOWN_INCLUDE_MARKDOWN_DRAW_MARKDOWN_CAPI_CANVAS_H_
#define MARKDOWN_INCLUDE_MARKDOWN_DRAW_MARKDOWN_CAPI_CANVAS_H_

#include "markdown/utils/textra_handle.h"

#include <memory>
#include <utility>

namespace serval::markdown {
// Host-owned marker/border paint. Layout styles and drawing cross the engine
// boundary only as C handles; this is not a Textra Painter subclass.
class MarkdownPaint {
 public:
  void SetFillColor(uint32_t color) {
    fill_color_ = color;
    dirty_ = true;
  }
  uint32_t GetFillColor() const { return fill_color_; }
  void SetStrokeColor(uint32_t color) {
    stroke_color_ = color;
    dirty_ = true;
  }
  uint32_t GetStrokeColor() const { return stroke_color_; }
  void SetStrokeWidth(float width) {
    stroke_width_ = width;
    dirty_ = true;
  }
  float GetStrokeWidth() const { return stroke_width_; }
  void SetCap(uint32_t cap) {
    cap_ = cap;
    dirty_ = true;
  }
  uint32_t GetCap() const { return cap_; }
  textra_status_t GetPaint(const textra_paint_t** out) const {
    if (!paint_) {
      auto status = serval::text::CreateHandle(paint_, textra_paint_create);
      if (status != TEXTRA_STATUS_OK)
        return status;
      status = textra_paint_set_text_size(paint_.get(), 14);
      if (status != TEXTRA_STATUS_OK)
        return status;
    }
    if (dirty_) {
      // A zero color means the channel is unset, including on reused paints.
      auto status = fill_color_
                        ? textra_paint_set_fill_color(paint_.get(), fill_color_)
                        : textra_paint_clear_fill_color(paint_.get());
      if (status != TEXTRA_STATUS_OK)
        return status;
      status = stroke_color_
                   ? textra_paint_set_stroke_color(paint_.get(), stroke_color_)
                   : textra_paint_clear_stroke_color(paint_.get());
      if (status != TEXTRA_STATUS_OK)
        return status;
      status = textra_paint_set_stroke_width(paint_.get(), stroke_width_);
      if (status != TEXTRA_STATUS_OK)
        return status;
      status = textra_paint_set_cap(paint_.get(),
                                    static_cast<textra_paint_cap_t>(cap_));
      if (status != TEXTRA_STATUS_OK)
        return status;
      dirty_ = false;
    }
    *out = paint_.get();
    return TEXTRA_STATUS_OK;
  }

 private:
  uint32_t cap_ = 0;
  uint32_t fill_color_ = 0;
  uint32_t stroke_color_ = 0;
  float stroke_width_ = 0;
  mutable serval::text::Paint paint_;
  mutable bool dirty_ = true;
};

class MarkdownInlineObject;

class MarkdownCanvas {
 public:
  virtual ~MarkdownCanvas() = default;
  // Only the host SDK context and C callback table vary by platform.
  virtual textra_canvas_options_t NativeOptions() = 0;
  textra_canvas_options_t Options() {
    auto options = NativeOptions();
    options.delegate_userdata = this;
    return options;
  }
  std::unique_ptr<MarkdownPaint> CreatePainter() {
    return std::make_unique<MarkdownPaint>();
  }
  virtual void DrawInlineObject(const MarkdownInlineObject*, float left,
                                float top, float right, float bottom,
                                const MarkdownPaint* paint = nullptr) {}
  textra_status_t Status() const { return status_; }
  void ResetStatus() { status_ = TEXTRA_STATUS_OK; }
  virtual void Save() {
    auto* canvas = Canvas();
    if (auto callback = TEXTRA_CANVAS_CALLBACK(canvas, save))
      Record(callback(canvas->native_canvas));
  }
  virtual void Restore() {
    auto* canvas = Canvas();
    if (auto callback = TEXTRA_CANVAS_CALLBACK(canvas, restore))
      Record(callback(canvas->native_canvas));
  }
  virtual void Translate(float x, float y) {
    auto* canvas = Canvas();
    if (auto callback = TEXTRA_CANVAS_CALLBACK(canvas, translate))
      Record(callback(canvas->native_canvas, x, y));
  }
  void ClipRect(float left, float top, float right, float bottom,
                bool antialias) {
    auto* canvas = Canvas();
    if (auto callback = TEXTRA_CANVAS_CALLBACK(canvas, clip_rect))
      Record(callback(canvas->native_canvas, left, top, right, bottom,
                      antialias ? TEXTRA_TRUE : TEXTRA_FALSE));
  }
  void DrawLine(float x1, float y1, float x2, float y2,
                const MarkdownPaint* paint) {
    auto* canvas = Canvas();
    DrawPrimitive(TEXTRA_CANVAS_CALLBACK(canvas, draw_line), paint, x1, y1, x2,
                  y2);
  }
  void DrawRect(float left, float top, float right, float bottom,
                const MarkdownPaint* paint) {
    auto* canvas = Canvas();
    DrawPrimitive(TEXTRA_CANVAS_CALLBACK(canvas, draw_rect), paint, left, top,
                  right, bottom);
  }
  void DrawRoundRect(float left, float top, float right, float bottom,
                     float radius, const MarkdownPaint* paint) {
    auto* canvas = Canvas();
    DrawPrimitive(TEXTRA_CANVAS_CALLBACK(canvas, draw_round_rect), paint, left,
                  top, right, bottom, radius);
  }
  void DrawCircle(float x, float y, float radius, const MarkdownPaint* paint) {
    auto* canvas = Canvas();
    DrawPrimitive(TEXTRA_CANVAS_CALLBACK(canvas, draw_circle), paint, x, y,
                  radius);
  }
  void DrawRegion(const textra_layout_region_t* region) {
    if (borrowed_) {
      Record(textra_canvas_draw_region(borrowed_, region, 0, 0));
    } else if (EnsureDrawer()) {
      Record(textra_layout_drawer_draw_region(drawer_.get(), region));
    }
  }
  void DrawLine(const textra_layout_region_t* region, uint32_t index,
                const textra_text_range_t* range = nullptr) {
    if (EnsureDrawer())
      Record(
          textra_layout_drawer_draw_line(drawer_.get(), region, index, range));
  }
  static MarkdownCanvas* FromCallback(textra_canvas_t* canvas) {
    void* owner = nullptr;
    if (textra_canvas_get_delegate_userdata(canvas, &owner) != TEXTRA_STATUS_OK)
      return nullptr;
    return static_cast<MarkdownCanvas*>(owner);
  }
  class CallbackScope {
   public:
    CallbackScope(MarkdownCanvas& owner, textra_canvas_t* canvas)
        : owner_(owner), previous_(owner.borrowed_) {
      owner.borrowed_ = canvas;
    }
    ~CallbackScope() { owner_.borrowed_ = previous_; }
    CallbackScope(const CallbackScope&) = delete;
    CallbackScope& operator=(const CallbackScope&) = delete;

   private:
    MarkdownCanvas& owner_;
    textra_canvas_t* previous_;
  };

 protected:
  // A derived context with an owning destroy callback must release adapters
  // before destroying its native context. Built-in SDK canvas contexts borrow.
  void ResetAdapters() {
    drawer_.reset();
    canvas_ = {};
  }
  void Record(textra_status_t status) {
    if (status_ == TEXTRA_STATUS_OK)
      status_ = status;
  }

 private:
  template <typename Callback, typename... Args>
  void DrawPrimitive(Callback callback, const MarkdownPaint* paint,
                     Args... args) {
    if (!callback)
      return;
    const textra_paint_t* value = nullptr;
    if (paint) {
      const auto status = paint->GetPaint(&value);
      if (status != TEXTRA_STATUS_OK) {
        Record(status);
        return;
      }
    } else {
      if (!default_paint_) {
        auto status =
            serval::text::CreateHandle(default_paint_, textra_paint_create);
        if (status != TEXTRA_STATUS_OK) {
          Record(status);
          return;
        }
      }
      value = default_paint_.get();
    }
    Record(callback(Canvas()->native_canvas, args..., value));
  }
  textra_canvas_t* Canvas() {
    if (borrowed_)
      return borrowed_;
    if (!canvas_.struct_size)
      canvas_ = Options();
    return &canvas_;
  }
  bool EnsureDrawer() {
    if (!drawer_) {
      textra_layout_drawer_options_t options{};
      options.struct_size = sizeof(options);
      options.canvas = Canvas();
      Record(serval::text::CreateHandle(drawer_, textra_layout_drawer_create,
                                        &options));
    }
    return drawer_ != nullptr;
  }
  textra_canvas_t canvas_{};
  serval::text::Paint default_paint_;
  serval::text::Drawer drawer_;
  textra_canvas_t* borrowed_ = nullptr;
  textra_status_t status_ = TEXTRA_STATUS_OK;
};

// Host resources measure child content before binding to a C delegate.
// The C measurement callback only reads stable geometry and never lays out
// another paragraph reentrantly.
class MarkdownInlineObject {
 public:
  virtual ~MarkdownInlineObject() = default;
  virtual float GetAscent() const = 0;
  virtual float GetDescent() const = 0;
  virtual float GetAdvance() const = 0;
  virtual void Layout() {}
  virtual void Draw(MarkdownCanvas*, float x, float y) {}
};
inline serval::text::RunDelegate BindInlineObject(
    std::shared_ptr<MarkdownInlineObject> object) {
  object->Layout();
  auto owner = std::make_unique<std::shared_ptr<MarkdownInlineObject>>(
      std::move(object));
  textra_run_callbacks_t callbacks{};
  callbacks.struct_size = sizeof(callbacks);
  callbacks.version = TEXTRA_ABI_VERSION;
  callbacks.measure = [](void* userdata, textra_run_metrics_t* metrics) {
    const auto& object =
        *static_cast<std::shared_ptr<MarkdownInlineObject>*>(userdata);
    metrics->ascent = object->GetAscent();
    metrics->descent = object->GetDescent();
    metrics->advance = object->GetAdvance();
    return TEXTRA_STATUS_OK;
  };
  callbacks.draw = [](void* userdata, textra_canvas_t* canvas, float x,
                      float y) {
    auto* host = MarkdownCanvas::FromCallback(canvas);
    if (!host)
      return TEXTRA_STATUS_BACKEND_MISMATCH;
    MarkdownCanvas::CallbackScope scope(*host, canvas);
    (*static_cast<std::shared_ptr<MarkdownInlineObject>*>(userdata))
        ->Draw(host, x, y);
    return host->Status();
  };
  callbacks.destroy = [](void* userdata) {
    delete static_cast<std::shared_ptr<MarkdownInlineObject>*>(userdata);
  };
  serval::text::RunDelegate result;
  if (serval::text::CreateHandle(result, textra_run_delegate_create, &callbacks,
                                 owner.get()) == TEXTRA_STATUS_OK)
    owner.release();
  return result;
}
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_DRAW_MARKDOWN_CAPI_CANVAS_H_
