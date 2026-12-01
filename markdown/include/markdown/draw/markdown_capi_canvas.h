// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
#ifndef MARKDOWN_INCLUDE_MARKDOWN_DRAW_MARKDOWN_CAPI_CANVAS_H_
#define MARKDOWN_INCLUDE_MARKDOWN_DRAW_MARKDOWN_CAPI_CANVAS_H_

#include <textra/capi/host/capi_handle.h>

#include <memory>
#include <utility>

namespace serval::markdown {
// Host-owned marker/border paint. Layout styles and drawing cross the engine
// boundary only as C handles; this is not a Textra Painter subclass.
class MarkdownPaint {
 public:
  MarkdownPaint() {
    textra_host::CreateHandle(style_, textra_style_create);
    textra_style_set_foreground_color(style_.get(), 0);
    textra_style_set_text_stroke(style_.get(), 0, 0);
    textra_style_set_text_size(style_.get(), 14);
  }
  void SetFillColor(uint32_t color) {
    textra_style_set_foreground_color(style_.get(), color);
  }
  uint32_t GetFillColor() const {
    uint32_t color = 0;
    textra_style_get_foreground_color(style_.get(), &color);
    return color;
  }
  void SetStrokeColor(uint32_t color) {
    textra_style_set_text_stroke(style_.get(), color, GetStrokeWidth());
  }
  uint32_t GetStrokeColor() const {
    uint32_t color = 0;
    float width = 0;
    textra_style_get_text_stroke(style_.get(), &color, &width);
    return color;
  }
  void SetStrokeWidth(float width) {
    textra_style_set_text_stroke(style_.get(), GetStrokeColor(), width);
  }
  float GetStrokeWidth() const {
    uint32_t color = 0;
    float width = 0;
    textra_style_get_text_stroke(style_.get(), &color, &width);
    return width;
  }
  void SetCap(uint32_t cap) { cap_ = cap; }
  uint32_t GetCap() const { return cap_; }
  textra_canvas_paint_options_t Options() const {
    return {sizeof(textra_canvas_paint_options_t), style_.get(), cap_};
  }

 private:
  textra_host::Style style_;
  uint32_t cap_ = 0;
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
  virtual void Save() { Record(textra_canvas_save(Canvas())); }
  virtual void Restore() { Record(textra_canvas_restore(Canvas())); }
  virtual void Translate(float x, float y) {
    Record(textra_canvas_translate(Canvas(), x, y));
  }
  void ClipRect(float left, float top, float right, float bottom,
                bool antialias) {
    const textra_rect_t rect{left, top, right, bottom};
    Record(textra_canvas_clip_rect(Canvas(), &rect, antialias));
  }
  void DrawLine(float x1, float y1, float x2, float y2,
                const MarkdownPaint* paint) {
    auto options = PaintOptions(paint);
    Record(textra_canvas_draw_line(Canvas(), x1, y1, x2, y2, &options));
  }
  void DrawRect(float left, float top, float right, float bottom,
                const MarkdownPaint* paint) {
    const textra_rect_t rect{left, top, right, bottom};
    auto options = PaintOptions(paint);
    Record(textra_canvas_draw_rect(Canvas(), &rect, &options));
  }
  void DrawRoundRect(float left, float top, float right, float bottom,
                     float radius, const MarkdownPaint* paint) {
    const textra_rect_t rect{left, top, right, bottom};
    auto options = PaintOptions(paint);
    Record(textra_canvas_draw_round_rect(Canvas(), &rect, radius, &options));
  }
  void DrawCircle(float x, float y, float radius, const MarkdownPaint* paint) {
    auto options = PaintOptions(paint);
    Record(textra_canvas_draw_circle(Canvas(), x, y, radius, &options));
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
    canvas_.reset();
  }
  void Record(textra_status_t status) {
    if (status_ == TEXTRA_STATUS_OK)
      status_ = status;
  }

 private:
  static textra_canvas_paint_options_t PaintOptions(
      const MarkdownPaint* paint) {
    return paint ? paint->Options()
                 : textra_canvas_paint_options_t{
                       sizeof(textra_canvas_paint_options_t), nullptr, 0};
  }
  textra_canvas_t* Canvas() {
    if (borrowed_)
      return borrowed_;
    if (!canvas_) {
      auto options = Options();
      Record(
          textra_host::CreateHandle(canvas_, textra_canvas_create, &options));
    }
    return canvas_.get();
  }
  bool EnsureDrawer() {
    if (!drawer_) {
      auto canvas = Options();
      textra_layout_drawer_options_t options{};
      options.struct_size = sizeof(options);
      options.canvas = &canvas;
      Record(textra_host::CreateHandle(drawer_, textra_layout_drawer_create,
                                       &options));
    }
    return drawer_ != nullptr;
  }
  textra_host::Canvas canvas_;
  textra_host::Drawer drawer_;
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
inline textra_host::RunDelegate BindInlineObject(
    std::shared_ptr<MarkdownInlineObject> object) {
  object->Layout();
  auto owner = std::make_unique<std::shared_ptr<MarkdownInlineObject>>(
      std::move(object));
  textra_run_callbacks_t callbacks{};
  callbacks.struct_size = sizeof(callbacks);
  callbacks.version = 1;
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
  textra_host::RunDelegate result;
  if (textra_host::CreateHandle(result, textra_run_delegate_create, &callbacks,
                                owner.get()) == TEXTRA_STATUS_OK)
    owner.release();
  return result;
}
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_DRAW_MARKDOWN_CAPI_CANVAS_H_
