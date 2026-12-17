// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_RUN_DELEGATES_H_
#define MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_RUN_DELEGATES_H_
#include <algorithm>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "markdown/draw/markdown_canvas.h"
#include "markdown/element/markdown_context.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/element/markdown_paragraph.h"
#include "markdown/layout/markdown_selection.h"
#include "markdown/style/markdown_style.h"
#include "markdown/style/markdown_style_value.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_textlayout_headers.h"
namespace serval::markdown {
// Center an inline object on the surrounding text's estimated ascent/descent.
inline float CenteredInlineBaseline(float height, float font_size) {
  return (height + 0.68f * font_size) / 2;
}

class MarkdownUnorderedListMarkDelegate : public MarkdownDrawable {
 public:
  MarkdownUnorderedListMarkDelegate(
      MarkdownMarkType type, const MarkdownUnorderedListMarkerStyle& style)
      : type_(type), style_(style) {
    height_ = style.size_.width_ + style.block_.margin_top_ +
              style.block_.margin_bottom_;
    width_ = style.size_.width_ + style.block_.margin_left_ +
             style.block_.margin_right_;
  }
  float GetAscent() const override { return -height_; }

  float GetDescent() const override { return 0; }

  float GetAdvance() const override { return width_; }

  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override {
    canvas->Save();
    canvas->Translate(x, y);
    canvas->Translate(style_.block_.margin_left_, style_.block_.margin_top_);
    auto painter = canvas->CreatePainter();
    painter->SetStrokeWidth(MarkdownScreenMetrics::DPToPx(1));
    switch (type_) {
      case MarkdownMarkType::kCircle:
        painter->SetFillColor(style_.marker_.color_);
        canvas->DrawCircle(style_.size_.width_ / 2, style_.size_.width_ / 2,
                           style_.size_.width_ / 2, painter.get());
        break;
      case MarkdownMarkType::kRing:
        painter->SetStrokeColor(style_.marker_.color_);
        canvas->DrawCircle(style_.size_.width_ / 2, style_.size_.width_ / 2,
                           style_.size_.width_ / 2 - 0.5, painter.get());
        break;
      case MarkdownMarkType::kSquare:
        painter->SetFillColor(style_.marker_.color_);
        canvas->DrawRect(0, 0, style_.size_.width_, style_.size_.width_,
                         painter.get());
        break;
      default:
        break;
    }
    canvas->Restore();
  }

 private:
  float width_;
  float height_;
  MarkdownMarkType type_;
  MarkdownUnorderedListMarkerStyle style_;

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override {
    return {.width_ = width_, .height_ = height_, .baseline_ = height_};
  }
};

class MarkdownTaskListMarkerDelegate : public MarkdownDrawable {
 public:
  MarkdownTaskListMarkerDelegate(bool checked,
                                 MarkdownTaskListMarkerStyle style,
                                 float font_size)
      : checked_(checked),
        style_(style),
        baseline_(CenteredInlineBaseline(style.width_, font_size)) {}

  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override;

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override {
    return {.width_ = style_.GetAdvance(),
            .height_ = style_.width_,
            .baseline_ = baseline_};
  }

 private:
  bool checked_;
  MarkdownTaskListMarkerStyle style_;
  float baseline_;
};

class MarkdownEmptySpaceDelegate : public MarkdownDrawable {
 public:
  explicit MarkdownEmptySpaceDelegate(float space) : width_(space) {}
  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override {}

 private:
  float width_;

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override {
    return {.width_ = width_, .height_ = 0, .baseline_ = 0};
  }
};

class MarkdownRefDelegate : public MarkdownDrawable {
 public:
  MarkdownRefDelegate(std::shared_ptr<MarkdownContext> context,
                      std::shared_ptr<MarkdownParagraphElement> element,
                      MarkdownRefStyle style, float base_text_size)
      : context_(std::move(context)),
        element_(std::move(element)),
        style_(std::move(style)),
        base_text_height_(base_text_size * 0.9f) {}
  ~MarkdownRefDelegate() override = default;
  bool Equals(RunDelegate* other) override { return this == other; }
  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override;

 private:
  std::shared_ptr<MarkdownContext> context_;
  std::shared_ptr<MarkdownParagraphElement> element_;
  std::unique_ptr<tttext::LayoutRegion> page_;
  float width_{};
  float height_{};
  MarkdownRefStyle style_;
  float base_text_height_;

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override;
};

class MarkdownTextDelegate : public MarkdownDrawable {
 public:
  MarkdownTextDelegate(MarkdownContext* context,
                       std::unique_ptr<tttext::Paragraph> text, float width,
                       float height);
  MarkdownTextDelegate(MarkdownContext* context,
                       std::unique_ptr<tttext::Paragraph> text,
                       MarkdownBlockStylePart block, float width, float height);

  static std::shared_ptr<MarkdownTextDelegate> FromText(
      MarkdownContext* context, std::string_view text,
      const tttext::Style& style);

  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override;

 private:
  MarkdownContext* context_{nullptr};
  std::optional<float> layout_width_;
  float ascent_{0};
  float descent_{0};
  float advance_{0};
  std::unique_ptr<tttext::Paragraph> text_;
  std::unique_ptr<tttext::LayoutRegion> page_;
  float width_;
  float height_;
  MarkdownBlockStylePart block_style_{};

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override;
};

enum class InlineBorderDirection {
  kLeft,
  kRight,
};
class MarkdownInlineBorderDelegate : public MarkdownDrawable {
 public:
  MarkdownInlineBorderDelegate(InlineBorderDirection direction,
                               MarkdownBorderStylePart border_style,
                               MarkdownBlockStylePart block_style,
                               uint32_t background_color, uint32_t char_offset);
  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override;
  void SetEnable(bool enable) { enable_ = enable; }
  void UpdateDrawRect(std::vector<RectF>&& rect);
  const std::vector<RectF>& GetDrawRect() const { return draw_rect_; }
  uint32_t GetCharOffset() const { return char_offset_; }
  void SetBackgroundDrawable(std::shared_ptr<MarkdownDrawable> drawable) {
    background_drawable_ = std::move(drawable);
  }
  void SetCharOffset(uint32_t char_offset) { char_offset_ = char_offset; }
  void SetRectType(MarkdownSelection::RectType rect_type) {
    border_rect_type_ = rect_type;
  }
  MarkdownSelection::RectType GetRectType() const { return border_rect_type_; }
  void DrawOnRects(tttext::ICanvasHelper* canvas, float x, float y,
                   const std::vector<RectF>& rects);

 private:
  bool enable_{true};
  InlineBorderDirection direction_;
  MarkdownBorderStylePart border_style_;
  MarkdownBlockStylePart block_style_;
  uint32_t background_color_;
  std::vector<RectF> draw_rect_;
  uint32_t char_offset_{0};
  std::shared_ptr<MarkdownDrawable> background_drawable_;
  MarkdownSelection::RectType border_rect_type_;

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override {
    const float width =
        border_style_.border_width_ +
        (direction_ == InlineBorderDirection::kLeft
             ? (block_style_.margin_left_ + block_style_.padding_left_)
             : (block_style_.margin_right_ + block_style_.padding_right_));
    return {.width_ = width, .height_ = 0, .baseline_ = 0};
  }
};

class MarkdownInlineViewWrapper : public MarkdownDrawable {
 public:
  // Replacement nodes default to center; embedded views use their alignment.
  MarkdownInlineViewWrapper(std::shared_ptr<MarkdownDrawable> view,
                            float font_size,
                            bool use_view_vertical_align = false)
      : view_(std::move(view)),
        font_size_(font_size),
        use_view_vertical_align_(use_view_vertical_align) {}

  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override {
    view_->Draw(canvas, x, y);
  }

  void Align(float x, float y) override { view_->Align(x, y); }

  void SetBounds(RectF bounds) override { view_->SetBounds(bounds); }

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override {
    auto size = view_->Measure(spec);
    const auto vertical_align = use_view_vertical_align_
                                    ? view_->GetVerticalAlign()
                                    : MarkdownVerticalAlign::kCenter;
    // Match x-markdown's estimated text ascent and descent.
    switch (vertical_align) {
      case MarkdownVerticalAlign::kBaseline:
        break;
      case MarkdownVerticalAlign::kTop:
      case MarkdownVerticalAlign::kTextTop:
        size.baseline_ = 0.92f * font_size_;
        break;
      case MarkdownVerticalAlign::kBottom:
      case MarkdownVerticalAlign::kTextBottom:
        size.baseline_ = size.height_ - 0.24f * font_size_;
        break;
      case MarkdownVerticalAlign::kCenter:
        size.baseline_ = CenteredInlineBaseline(size.height_, font_size_);
        break;
      case MarkdownVerticalAlign::kLength:
        size.baseline_ += view_->GetVerticalAlignLength();
        break;
    }
    return size;
  }

 private:
  std::shared_ptr<MarkdownDrawable> view_;
  float font_size_;
  bool use_view_vertical_align_;
};

class BlockViewWrapper : public MarkdownDrawable {
 public:
  BlockViewWrapper(std::shared_ptr<MarkdownDrawable> delegate,
                   float hanging_indent)
      : delegate_(std::move(delegate)), hanging_indent_(hanging_indent) {}

  void Align(float x, float y) override { delegate_->Align(ContentLeft(x), y); }

  void SetBounds(RectF bounds) override {
    bounds.SetLeft(ContentLeft(bounds.GetLeft()));
    bounds.SetWidth(delegate_->GetAdvance());
    delegate_->SetBounds(bounds);
  }

  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override {
    delegate_->Draw(canvas, ContentLeft(x), y);
  }

 private:
  float ContentLeft(float x) const {
    // TTText has already moved x past the hanging indent on this line.
    const float content_left = x - hanging_indent_;
    const float content_width = GetAdvance() + hanging_indent_;
    return content_left + (content_width - delegate_->GetAdvance()) / 2;
  }

  std::shared_ptr<MarkdownDrawable> delegate_;
  float hanging_indent_;

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override {
    spec.width_mode_ = tttext::LayoutMode::kDefinite;
    const auto child = delegate_->Measure(spec);
    return {.width_ = std::max(0.f, spec.width_ - hanging_indent_),
            .height_ = child.height_,
            .baseline_ = child.baseline_};
  }
};

class RoundRectImageWrapper : public MarkdownDrawable {
 public:
  RoundRectImageWrapper(MarkdownContext* context,
                        std::shared_ptr<MarkdownDrawable> delegate,
                        float radius)
      : context_(context), radius_(radius), delegate_(std::move(delegate)) {}
  ~RoundRectImageWrapper() override = default;
  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override;

 private:
  MarkdownContext* context_{nullptr};
  float radius_;
  std::shared_ptr<MarkdownDrawable> delegate_;

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override {
    const auto child = delegate_->Measure(spec);
    return child;
  }
};

class CircleDelegate : public MarkdownDrawable {
 public:
  CircleDelegate(float radius, uint32_t color)
      : radius_(radius), color_(color) {}
  ~CircleDelegate() override = default;
  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override;

 private:
  float radius_{0};
  uint32_t color_{0};

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override {
    const float size = radius_ * 2;
    return {.width_ = size, .height_ = size, .baseline_ = size};
  }
};
class ImageWithCaption final : public MarkdownDrawable {
 public:
  ImageWithCaption(
      MarkdownContext* context, std::shared_ptr<MarkdownDrawable> image,
      std::unique_ptr<tttext::Paragraph> caption,
      const MarkdownCaptionPosition position = MarkdownCaptionPosition::kBottom,
      const MarkdownTextAlign align = MarkdownTextAlign::kCenter)
      : context_(context),
        image_(std::move(image)),
        caption_(std::move(caption)),
        caption_position_(position),
        align_(align) {}
  void Align(float x, float y) override;
  void SetBounds(RectF bounds) override;
  void Draw(tttext::ICanvasHelper* canvas, float x, float y) override;

 private:
  float ContentLeft(float width) const;
  float ImageTop() const;
  MarkdownContext* context_{nullptr};
  std::shared_ptr<MarkdownDrawable> image_;
  std::unique_ptr<tttext::Paragraph> caption_;
  std::unique_ptr<tttext::LayoutRegion> region_;
  MarkdownCaptionPosition caption_position_;
  MarkdownTextAlign align_;
  float width_{};
  float height_{};
  std::optional<float> layout_width_;

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override;
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_RUN_DELEGATES_H_
