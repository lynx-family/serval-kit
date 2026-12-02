// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/element/markdown_attachments.h"

#include <algorithm>
#include <cmath>

#include "markdown/draw/markdown_canvas.h"
#include "markdown/draw/markdown_path.h"
#include "markdown/parser/markdown_source_map.h"
#include "markdown/utils/markdown_float_comparison.h"
#include "markdown/utils/markdown_platform.h"
#include "markdown/utils/markdown_screen_metrics.h"
namespace serval::markdown {
void MarkdownTextAttachment::ResolveSourceRange(
    const MarkdownSourceMap& source_map, int32_t char_origin) {
  if (index_type_ == CharIndexType::kSource) {
    const auto range =
        source_map.MarkdownRangeToCharRange({start_index_, end_index_});
    // Negative parsed indices are reserved for animation-relative positions.
    start_index_ = std::max(0, range.start_ - char_origin);
    end_index_ = std::max(0, range.end_ - char_origin);
    index_type_ = CharIndexType::kParsedContent;
  }
}

namespace {

RectF MakeLineBounds(PointF start, PointF end, float stroke_width) {
  float left = std::min(start.x_, end.x_);
  float top = std::min(start.y_, end.y_);
  float right = std::max(start.x_, end.x_);
  float bottom = std::max(start.y_, end.y_);
  const float half_stroke = std::max(stroke_width, 1.f) * 0.5f;
  if (FloatsEqual(left, right)) {
    left -= half_stroke;
    right += half_stroke;
  }
  if (FloatsEqual(top, bottom)) {
    top -= half_stroke;
    bottom += half_stroke;
  }
  return RectF::MakeLTRB(left, top, right, bottom);
}

}  // namespace

void MarkdownTextAttachment::DrawOnMultiLines(
    tttext::ICanvasHelper* canvas, const std::vector<RectF>& lines_rect,
    float total_length, MarkdownCanvasExtend* canvas_extend) const {
  float total_width = total_length;
  if (total_width <= 0) {
    for (auto& r : lines_rect) {
      total_width += r.GetWidth();
    }
  }
  float offset_width = 0;
  for (auto& r : lines_rect) {
    canvas->Save();
    const float left = offset_width == 0 ? 0 : r.GetLeft();
    const float right = FloatsEqual(offset_width + r.GetWidth(), total_width)
                            ? 1e6
                            : r.GetRight();
    canvas->ClipRect(left, 0, right, 1e6, false);
    DrawOnRect(canvas,
               RectF::MakeLTWH(r.GetLeft() - offset_width, r.GetTop(),
                               total_width, r.GetHeight()),
               canvas_extend);
    canvas->Restore();
    offset_width += r.GetWidth();
  }
}

float CalculateLength(const MarkdownLengthContext& context,
                      const MarkdownStyleValue* value,
                      const float default_value) {
  if (value == nullptr || !value->IsValid()) {
    return default_value;
  }
  return value->CalculateLengthValue(context);
}

void MarkdownTextAttachment::DrawOnRect(
    tttext::ICanvasHelper* canvas, RectF rect,
    MarkdownCanvasExtend* canvas_extend) const {
  MarkdownLengthContext length_context{
      .screen_width_ =
          static_cast<float>(MarkdownScreenMetrics::GetScreenWidth()),
      .screen_height_ =
          static_cast<float>(MarkdownScreenMetrics::GetScreenHeight()),
      .base_length_ = rect.GetWidth(),
      .dpi_ = MarkdownScreenMetrics::GetDensity(),
  };
  const float left =
      rect.GetLeft() + CalculateLength(length_context, rect_.left_.get(), 0);
  const float right =
      rect.GetLeft() +
      CalculateLength(length_context, rect_.right_.get(), rect.GetWidth());
  length_context.base_length_ = rect.GetHeight();
  const float top =
      rect.GetTop() + CalculateLength(length_context, rect_.top_.get(), 0);
  const float bottom =
      rect.GetTop() +
      CalculateLength(length_context, rect_.bottom_.get(), rect.GetHeight());

  DrawRect(canvas, RectF::MakeLTRB(left, top, right, bottom), rect_,
           canvas_extend);
  const float border_left =
      CalculateLength(length_context, border_left_.width_.get(), 0);
  DrawLine(canvas, {left + border_left / 2, top},
           {left + border_left / 2, bottom}, length_context, border_left_,
           border_left, canvas_extend);
  const float border_right =
      CalculateLength(length_context, border_right_.width_.get(), 0);
  DrawLine(canvas, {right - border_right / 2, top},
           {right - border_right / 2, bottom}, length_context, border_right_,
           border_right, canvas_extend);
  length_context.base_length_ = rect.GetWidth();
  const float border_top =
      CalculateLength(length_context, border_top_.width_.get(), 0);
  DrawLine(canvas, {left, top + border_top / 2}, {right, top + border_top / 2},
           length_context, border_top_, border_top, canvas_extend);
  const float border_bottom =
      CalculateLength(length_context, border_bottom_.width_.get(), 0);
  DrawLine(canvas, {left, bottom - border_bottom / 2},
           {right, bottom - border_bottom / 2}, length_context, border_bottom_,
           border_bottom, canvas_extend);
}

void MarkdownTextAttachment::DrawRect(tttext::ICanvasHelper* canvas, RectF rect,
                                      const MarkdownAttachmentRectStyle& style,
                                      MarkdownCanvasExtend* canvas_extend) {
  if (style.color_ == 0 && style.gradient_ == nullptr)
    return;
  auto painter = canvas->CreatePainter();
  painter->SetFillColor(style.color_);
  painter->SetStrokeColor(style.stroke_color_);
  MarkdownLengthContext length_context{
      .screen_width_ =
          static_cast<float>(MarkdownScreenMetrics::GetScreenWidth()),
      .screen_height_ =
          static_cast<float>(MarkdownScreenMetrics::GetScreenHeight()),
      .dpi_ = MarkdownScreenMetrics::GetDensity(),
  };
  painter->SetStrokeWidth(
      CalculateLength(length_context, style.stroke_width_.get(), 0));
  float radius = CalculateLength(length_context, style.radius_.get(), 0);
  if (style.gradient_ != nullptr) {
    painter->SetFillColor(tttext::TTColor::WHITE);
    if (radius == 0) {
      style.gradient_->DrawOnRect(canvas, rect, painter.get(), canvas_extend);
    } else {
      MarkdownPath path;
      path.AddRoundRect(
          {.rect_ = rect, .radius_x_ = radius, .radius_y_ = radius});
      style.gradient_->DrawOnPath(canvas, &path, rect, painter.get(),
                                  canvas_extend);
    }
  } else {
    if (radius == 0) {
      canvas->DrawRect(rect.GetLeft(), rect.GetTop(), rect.GetRight(),
                       rect.GetBottom(), painter.get());
    } else {
      canvas->DrawRoundRect(rect.GetLeft(), rect.GetTop(), rect.GetRight(),
                            rect.GetBottom(), radius, painter.get());
    }
  }
}

MarkdownPath CreatePath(
    serval::markdown::PointF start, serval::markdown::PointF end,
    const MarkdownLengthContext& context,
    const serval::markdown::MarkdownAttachmentLineStyle& style) {
  MarkdownPath path;
  if (style.line_type_ == MarkdownLineType::kSolid) {
    path.MoveTo(start);
    path.LineTo(end);
  } else if (style.line_type_ == MarkdownLineType::kDashed) {
    auto diff = end - start;
    float length = diff.LengthToZero();
    constexpr float kDefaultElementLength = 2.5f;
    constexpr float kDefaultEmptyLength = 1.5f;
    float empty_len =
        CalculateLength(context, style.empty_size_.get(),
                        MarkdownScreenMetrics::DPToPx(kDefaultEmptyLength));
    float element_len =
        CalculateLength(context, style.element_size_.get(),
                        MarkdownScreenMetrics::DPToPx(kDefaultElementLength));
    auto min_element_num =
        static_cast<int>(std::floor(length / (empty_len + element_len)));
    const int element_num = std::max(min_element_num, 1);
    if (element_num > 1) {
      const int num_empty = element_num - 1;
      empty_len = (length - element_len * min_element_num) / num_empty;
    }
    auto empty_rate = (empty_len / length);
    auto element_rate = (element_len / length);
    for (int i = 0; i < element_num; i++) {
      auto dash_start = start + (diff * ((empty_rate + element_rate) * i));
      auto dash_end =
          start +
          (diff *
           std::min((empty_rate + element_rate) * i + element_rate, 1.f));
      path.MoveTo(dash_start);
      path.LineTo(dash_end);
    }
  }
  return path;
}

void MarkdownTextAttachment::DrawLine(tttext::ICanvasHelper* canvas,
                                      PointF start, PointF end,
                                      const MarkdownLengthContext& context,
                                      const MarkdownAttachmentLineStyle& style,
                                      float width,
                                      MarkdownCanvasExtend* canvas_extend) {
  if (style.line_type_ == MarkdownLineType::kNone)
    return;
  auto painter = canvas->CreatePainter();
  painter->SetStrokeColor(style.color_);
  painter->SetStrokeWidth(width);
  if (style.line_type_ == MarkdownLineType::kSolid &&
      style.gradient_ == nullptr) {
    canvas->DrawLine(start.x_, start.y_, end.x_, end.y_, painter.get());
  } else {
    auto path = CreatePath(start, end, context, style);
    if (style.gradient_ != nullptr) {
      const auto bounds = MakeLineBounds(start, end, width);
      painter->SetStrokeColor(tttext::TTColor::WHITE);
      style.gradient_->DrawOnPath(canvas, &path, bounds, painter.get(),
                                  canvas_extend);
    } else {
      if (canvas_extend == nullptr) {
        return;
      }
      canvas_extend->DrawMarkdownPath(&path, painter.get());
    }
  }
}

}  // namespace serval::markdown
