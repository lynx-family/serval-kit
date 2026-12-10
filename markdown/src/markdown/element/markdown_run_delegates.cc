// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/element/markdown_run_delegates.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "markdown/draw/markdown_path.h"
#include "markdown/element/markdown_context.h"
#include "markdown/utils/markdown_platform.h"
#include "markdown/utils/markdown_textlayout_headers.h"
namespace serval::markdown {
void MarkdownTaskListMarkerDelegate::Draw(tttext::ICanvasHelper* canvas,
                                          float x, float y) {
  const float size = style_.width_;
  const float stroke = size / 8;
  const float radius = size / 6;
  auto painter = canvas->CreatePainter();
  painter->SetStrokeWidth(stroke);
  if (!checked_) {
    const float inset = stroke / 2;
    painter->SetStrokeColor(style_.color_);
    canvas->DrawRoundRect(x + inset, y + inset, x + size - inset,
                          y + size - inset, radius - inset, painter.get());
    return;
  }
  painter->SetFillColor(style_.color_);
  canvas->DrawRoundRect(x, y, x + size, y + size, radius, painter.get());
  painter->SetFillColor(tttext::TTColor::UNDEFINED);
  painter->SetStrokeColor(style_.check_color_);
  painter->SetCap(tttext::Cap::kRound_Cap);
  const float joint_x = x + size * 0.43f;
  const float joint_y = y + size * 0.68f;
  canvas->DrawLine(x + size * 0.20f, y + size * 0.46f, joint_x, joint_y,
                   painter.get());
  canvas->DrawLine(joint_x, joint_y, x + size * 0.80f, y + size * 0.31f,
                   painter.get());
}

MeasureResult MarkdownRefDelegate::OnMeasure(MeasureSpec spec) {
  spec.width_ = std::max(0.f, spec.width_ - style_.block_.margin_left_ -
                                  style_.block_.margin_right_);
  element_->MeasureDelegates(spec);
  if (!context_) {
    return {};
  }
  auto* paragraph = element_->GetParagraph();
  paragraph->GetParagraphStyle().SetHorizontalAlign(
      tttext::ParagraphHorizontalAlignment::kLeft);
  auto* layout = context_->GetTextLayout();
  page_ = std::make_unique<tttext::LayoutRegion>(
      spec.width_, std::numeric_limits<float>::max(),
      tttext::LayoutMode::kAtMost, tttext::LayoutMode::kAtMost);
  tttext::TTTextContext context;
  context.SetHarmonyShaperForceLowAPI(true);
  layout->Layout(paragraph, page_.get(), context);
  if (page_->IsEmpty()) {
    page_.reset();
    return {};
  }
  float text_width = MarkdownPlatform::GetMdLayoutRegionWidth(page_.get());
  float text_height = MarkdownPlatform::GetMdLayoutRegionHeight(page_.get());
  if (style_.ref_.background_type_ == MarkdownBackgroundType::kCapsule) {
    constexpr float sqrt5_2 = 2.2360679775 * 0.5;
    float diameter = text_height * sqrt5_2;
    width_ = diameter + std::max(0.f, text_width - text_height * 0.5f);
    height_ = diameter;
  } else {
    width_ = text_width;
    height_ = text_height;
  }
  return {
      .width_ =
          width_ + style_.block_.margin_left_ + style_.block_.margin_right_,
      .height_ = height_,
      .baseline_ = base_text_height_,
  };
}

void serval::markdown::MarkdownRefDelegate::Draw(tttext::ICanvasHelper* canvas,
                                                 float x, float y) {
  if (!page_) {
    return;
  }
  canvas->Save();
  canvas->Translate(style_.block_.margin_left_ + x, y);
  auto drawer_painter = canvas->CreatePainter();
  tttext::LayoutDrawer drawer(canvas);
  if (style_.ref_.background_type_ == MarkdownBackgroundType::kCapsule) {
    drawer_painter->SetFillColor(style_.base_.background_color_);
    float r = height_ * 0.5;
    if (width_ == height_) {
      canvas->DrawCircle(r, r, r, drawer_painter.get());
    } else {
      canvas->DrawCircle(r, r, r, drawer_painter.get());
      canvas->DrawCircle(width_ - r, r, r, drawer_painter.get());
      canvas->DrawRect(r, 0, width_ - r, height_, drawer_painter.get());
    }
    float offset_x =
        (width_ - MarkdownPlatform::GetMdLayoutRegionWidth(page_.get())) * 0.5;
    float offset_y =
        (height_ - MarkdownPlatform::GetMdLayoutRegionHeight(page_.get())) *
        0.5;
    canvas->Translate(offset_x, offset_y);
    drawer.DrawLayoutPage(page_.get());
  } else {
    drawer.DrawLayoutPage(page_.get());
  }
  canvas->Restore();
}

MarkdownTextDelegate::MarkdownTextDelegate(
    MarkdownContext* context, std::unique_ptr<tttext::Paragraph> text,
    float width, float height)
    : context_(context),
      text_(std::move(text)),
      width_(width),
      height_(height) {
  MarkdownStyleInitializer::ResetBlockStyle(&block_style_);
}

MarkdownTextDelegate::MarkdownTextDelegate(
    MarkdownContext* context,
    std::shared_ptr<MarkdownParagraphElement> alt_paragraph, float width,
    float height)
    : MarkdownTextDelegate(context, std::unique_ptr<tttext::Paragraph>{}, width,
                           height) {
  alt_paragraph_ = std::move(alt_paragraph);
}

MarkdownTextDelegate::MarkdownTextDelegate(
    MarkdownContext* context, std::unique_ptr<tttext::Paragraph> text,
    MarkdownBlockStylePart block, float width, float height)
    : context_(context),
      text_(std::move(text)),
      width_(width),
      height_(height),
      block_style_(block) {}

std::shared_ptr<MarkdownTextDelegate> MarkdownTextDelegate::FromText(
    MarkdownContext* context, std::string_view text,
    const tttext::Style& style) {
  auto para = tttext::Paragraph::Create();
  para->AddTextRun(&style, text.data(), static_cast<uint32_t>(text.size()));
  return std::make_shared<MarkdownTextDelegate>(context, std::move(para), -1,
                                                -1);
}

MeasureResult MarkdownTextDelegate::OnMeasure(MeasureSpec spec) {
  const float width = width_ > 0 ? width_ : spec.width_;
  // A deferred run in formatted alt text can change size at the same width.
  if ((!alt_paragraph_ && layout_width_ == width) || context_ == nullptr) {
    return measure_result_;
  }
  auto* paragraph = text_.get();
  if (alt_paragraph_) {
    alt_paragraph_->MeasureDelegates(
        {.width_ = width, .width_mode_ = tttext::LayoutMode::kAtMost});
    paragraph = alt_paragraph_->GetParagraph();
  }
  auto* layout = context_->GetTextLayout();
  page_ = std::make_unique<tttext::LayoutRegion>(
      width, height_ > 0 ? height_ : std::numeric_limits<float>::max(),
      tttext::LayoutMode::kAtMost, tttext::LayoutMode::kAtMost);
  tttext::TTTextContext context;
  context.SetHarmonyShaperForceLowAPI(true);
  context.SetLastLineCanOverflow(true);
  layout->LayoutEx(paragraph, page_.get(), context);
  if (width_ <= 0 || height_ <= 0) {
    const float layout_width =
        width_ > 0
            ? width_
            : std::ceil(MarkdownPlatform::GetMdLayoutRegionWidth(page_.get()));
    const float layout_height =
        height_ > 0
            ? height_
            : std::ceil(MarkdownPlatform::GetMdLayoutRegionHeight(page_.get()));
    context.Reset();
    page_ = std::make_unique<tttext::LayoutRegion>(
        layout_width, layout_height, tttext::LayoutMode::kDefinite,
        tttext::LayoutMode::kDefinite);
    layout->LayoutEx(paragraph, page_.get(), context);
  }
  context.Reset();
  const float left = block_style_.margin_left_;
  const float top = block_style_.margin_top_;
  const float right = block_style_.margin_right_;
  const float bottom = block_style_.margin_bottom_;
  if (page_->GetLineCount() == 0) {
    advance_ = left + right;
    ascent_ = -top;
    descent_ = bottom;
  } else {
    auto text_width = MarkdownPlatform::GetMdLayoutRegionWidth(page_.get());
    auto text_height = MarkdownPlatform::GetMdLayoutRegionHeight(page_.get());
    const float text_base_line = page_->GetLine(0)->GetLineBaseLine();
    advance_ = text_width + left + right;
    ascent_ = -(text_base_line + top);
    descent_ = (text_height - text_base_line) + bottom;
  }
  measure_result_ = {
      .width_ = advance_,
      .height_ = descent_ - ascent_,
      .baseline_ = -ascent_,
  };
  if (width_ > 0) {
    measure_result_.width_ = width_;
  }
  if (height_ > 0) {
    measure_result_.height_ = height_;
  }
  layout_width_ = width;
  return measure_result_;
}

void MarkdownTextDelegate::Draw(tttext::ICanvasHelper* canvas, float x,
                                float y) {
  auto painter = canvas->CreatePainter();
  canvas->Translate(x, y);
  tttext::LayoutDrawer drawer(canvas);
  drawer.DrawLayoutPage(page_.get());
  canvas->Translate(-x, -y);
}

MarkdownInlineBorderDelegate::MarkdownInlineBorderDelegate(
    serval::markdown::InlineBorderDirection direction,
    serval::markdown::MarkdownBorderStylePart border_style,
    serval::markdown::MarkdownBlockStylePart block_style,
    uint32_t background_color, uint32_t char_offset)
    : direction_(direction),
      border_style_(border_style),
      block_style_(block_style),
      background_color_(background_color),
      char_offset_(char_offset) {
  border_rect_type_ = MarkdownSelection::RectType::kCharBounding;
}

void MarkdownInlineBorderDelegate::UpdateDrawRect(std::vector<RectF>&& rect) {
  draw_rect_ = std::move(rect);
}

void MarkdownInlineBorderDelegate::Draw(tttext::ICanvasHelper* canvas, float x,
                                        float y) {
  canvas->Save();
  if (enable_ && !draw_rect_.empty()) {
    DrawOnRects(canvas, x, y, draw_rect_);
  }
  canvas->Restore();
}

void MarkdownInlineBorderDelegate::DrawOnRects(
    tttext::ICanvasHelper* canvas, float x, float y,
    const std::vector<RectF>& rects) {
  auto painter_ = canvas->CreatePainter();
  canvas->Save();
  for (auto& rect : rects) {
    // background
    painter_->SetFillColor(background_color_);
    float left_offset =
        (&rect == &(rects.front())) ? -block_style_.padding_left_ : 0;
    float right_offset =
        (&rect == &(rects.back())) ? block_style_.padding_right_ : 0;
    canvas->DrawRoundRect(rect.GetLeft() + left_offset, rect.GetTop(),
                          rect.GetRight() + right_offset, rect.GetBottom(),
                          border_style_.border_radius_, painter_.get());
    if (background_drawable_ != nullptr) {
      canvas->Save();
      background_drawable_->Measure(
          {.width_ = rect.GetWidth(),
           .width_mode_ = tttext::LayoutMode::kDefinite,
           .height_ = rect.GetHeight(),
           .height_mode_ = tttext::LayoutMode::kDefinite});
      background_drawable_->Draw(canvas, rect.GetLeft(), rect.GetTop());
      canvas->Restore();
    }
    // border
    if (border_style_.border_width_ > 0) {
      painter_->SetStrokeWidth(border_style_.border_width_);
      painter_->SetStrokeColor(border_style_.border_color_);
      canvas->DrawRoundRect(
          rect.GetLeft() + left_offset - border_style_.border_width_ / 2,
          rect.GetTop() - border_style_.border_width_ / 2,
          rect.GetRight() + right_offset + border_style_.border_width_ / 2,
          rect.GetBottom() + border_style_.border_width_ / 2,
          border_style_.border_radius_, painter_.get());
    }
  }
  canvas->Restore();
}

void CircleDelegate::Draw(tttext::ICanvasHelper* canvas, float x, float y) {
  auto painter = canvas->CreatePainter();
  painter->SetFillColor(color_);
  canvas->DrawCircle(x + radius_, y + radius_, radius_, painter.get());
}
void RoundRectImageWrapper::Draw(tttext::ICanvasHelper* canvas, float x,
                                 float y) {
  auto* markdown_canvas =
      context_ == nullptr ? nullptr : context_->GetMarkdownCanvasExtend(canvas);
  if (canvas == nullptr || markdown_canvas == nullptr) {
    return;
  }
  canvas->Save();
  MarkdownPath path;
  path.AddRoundRect({.rect_ = RectF::MakeLTRB(x, y, x + GetAdvance(),
                                              y + GetDescent() - GetAscent()),
                     .radius_x_ = radius_,
                     .radius_y_ = radius_});
  markdown_canvas->ClipPath(&path);
  delegate_->Draw(canvas, x, y);
  canvas->Restore();
}

MeasureResult ImageWithCaption::OnMeasure(MeasureSpec spec) {
  image_->Measure(spec);
  if (layout_width_ != spec.width_ && context_ != nullptr) {
    auto* layout = context_->GetTextLayout();
    region_ = std::make_unique<tttext::LayoutRegion>(
        spec.width_, std::numeric_limits<float>::max(),
        tttext::LayoutMode::kAtMost, tttext::LayoutMode::kAtMost);
    tttext::TTTextContext context;
    context.SetLastLineCanOverflow(false);
    layout->LayoutEx(caption_.get(), region_.get(), context);
    auto content_width =
        MarkdownPlatform::GetMdLayoutRegionWidth(region_.get());
    auto content_height =
        MarkdownPlatform::GetMdLayoutRegionHeight(region_.get());
    region_ =
        std::make_unique<tttext::LayoutRegion>(content_width, content_height);
    tttext::TTTextContext context2;
    layout->LayoutEx(caption_.get(), region_.get(), context2);
    layout_width_ = spec.width_;
  }
  if (region_ == nullptr) {
    width_ = image_->GetAdvance();
    height_ = image_->GetDescent() - image_->GetAscent();
    return {.width_ = width_, .height_ = height_, .baseline_ = height_};
  }
  const auto content_width = region_->GetPageWidth();
  const auto content_height = region_->GetPageHeight();
  width_ = std::max(image_->GetAdvance(), content_width);
  height_ = image_->GetDescent() - image_->GetAscent() + content_height;
  return {.width_ = width_, .height_ = height_, .baseline_ = height_};
}
void ImageWithCaption::Draw(tttext::ICanvasHelper* canvas, float x, float y) {
  auto align = align_;
  if (align == MarkdownTextAlign::kStart || align == MarkdownTextAlign::kEnd) {
    const bool is_rtl =
        caption_->GetResolvedWriteDirection() == tttext::WriteDirection::kRTL;
    align = (align == MarkdownTextAlign::kStart) == is_rtl
                ? MarkdownTextAlign::kRight
                : MarkdownTextAlign::kLeft;
  }
  float image_x_offset = x;
  if (align == MarkdownTextAlign::kLeft) {
  } else if (align == MarkdownTextAlign::kRight) {
    image_x_offset += std::max(0.f, width_ - image_->GetAdvance());
  } else {
    image_x_offset += std::max(0.f, (width_ - image_->GetAdvance()) / 2);
  }
  const float image_y_offset =
      y + (caption_position_ == MarkdownCaptionPosition::kBottom
               ? 0
               : region_->GetPageHeight());
  image_->Draw(canvas, image_x_offset, image_y_offset);
  float text_x_offset = x;
  if (align == MarkdownTextAlign::kLeft) {
  } else if (align == MarkdownTextAlign::kRight) {
    text_x_offset += std::max(0.f, (width_ - region_->GetPageWidth()));
  } else {
    text_x_offset += std::max(0.f, (width_ - region_->GetPageWidth()) / 2);
  }
  const float text_y_offset =
      y + (caption_position_ == MarkdownCaptionPosition::kBottom
               ? image_->GetDescent() - image_->GetAscent()
               : 0);
  canvas->Translate(text_x_offset, text_y_offset);
  tttext::LayoutDrawer drawer(canvas);
  drawer.DrawLayoutPage(region_.get());
  canvas->Translate(-text_x_offset, -text_y_offset);
}
}  // namespace serval::markdown
