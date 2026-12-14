// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/platform/android/markdown_java_canvas_helper.h"

#include "markdown/draw/markdown_path.h"
#include "markdown/platform/android/markdown_run_delegate.h"

namespace serval::markdown {

MarkdownJavaCanvasHelper::MarkdownJavaCanvasHelper() {
  stream_ = &GetBuffer();
}
MarkdownJavaCanvasHelper::~MarkdownJavaCanvasHelper() = default;
void MarkdownJavaCanvasHelper::DrawInlineObject(
    const MarkdownInlineObject* delegate, float left, float top, float right,
    float bottom, const MarkdownPaint* painter) {
  auto* java_delegate = static_cast<const MarkdownRunDelegate*>(delegate);
  float radius = java_delegate->GetRadius();
  stream_->WriteInt8(
      static_cast<int8_t>(internal::SerializedCanvasOp::kDrawRunDelegate));
  stream_->WriteInt32(java_delegate->GetID());
  stream_->WriteFloat(left);
  stream_->WriteFloat(top);
  stream_->WriteFloat(right);
  stream_->WriteFloat(bottom);
  stream_->WriteFloat(radius);
}

void MarkdownJavaCanvasHelper::ClipPath(serval::markdown::MarkdownPath* path) {
  stream_->WriteInt8(kCanvasOPExtend);
  stream_->WriteInt8(static_cast<int8_t>(MarkdownCanvasOpExtend::kClipPath));
  WritePath(path);
}

void MarkdownJavaCanvasHelper::DrawMarkdownPath(
    serval::markdown::MarkdownPath* path, MarkdownPaint* painter) {
  stream_->WriteInt8(kCanvasOPExtend);
  stream_->WriteInt8(static_cast<int8_t>(MarkdownCanvasOpExtend::kDrawPath));
  WritePath(path);
  WritePaint(painter);
}

void MarkdownJavaCanvasHelper::DrawDelegateOnPath(
    MarkdownInlineObject* run_delegate, serval::markdown::MarkdownPath* path,
    MarkdownPaint* painter) {
  stream_->WriteInt8(kCanvasOPExtend);
  stream_->WriteInt8(
      static_cast<int8_t>(MarkdownCanvasOpExtend::kDrawDelegateOnPath));
  auto* java_delegate = static_cast<const MarkdownRunDelegate*>(run_delegate);
  stream_->WriteInt32(java_delegate->GetID());
  WritePath(path);
  WritePaint(painter);
}

void MarkdownJavaCanvasHelper::DrawLinearGradientOnRect(
    serval::markdown::MarkdownLinearGradient* gradient,
    serval::markdown::RectF rect, MarkdownPaint* painter) {
  if (gradient == nullptr || painter == nullptr) {
    return;
  }
  stream_->WriteInt8(kCanvasOPExtend);
  stream_->WriteInt8(
      static_cast<int8_t>(MarkdownCanvasOpExtend::kDrawLinearGradientOnRect));
  WriteGradient(gradient);
  WriteRect(rect);
  WritePaint(painter);
}

void MarkdownJavaCanvasHelper::DrawLinearGradientOnPath(
    serval::markdown::MarkdownLinearGradient* gradient,
    serval::markdown::MarkdownPath* path, serval::markdown::RectF bounds,
    MarkdownPaint* painter) {
  if (gradient == nullptr || path == nullptr || painter == nullptr) {
    return;
  }
  stream_->WriteInt8(kCanvasOPExtend);
  stream_->WriteInt8(
      static_cast<int8_t>(MarkdownCanvasOpExtend::kDrawLinearGradientOnPath));
  WriteGradient(gradient);
  WritePath(path);
  WriteRect(bounds);
  WritePaint(painter);
}

void MarkdownJavaCanvasHelper::WritePaint(MarkdownPaint* painter) {
  stream_->WriteFloat(painter->GetStrokeWidth());
  stream_->WriteInt32(painter->GetFillColor());
  stream_->WriteInt32(painter->GetStrokeColor());
  stream_->WriteFloat(14);
  stream_->WriteInt8(static_cast<int8_t>(painter->GetCap() & 0x3));
}

void MarkdownJavaCanvasHelper::WriteGradient(
    serval::markdown::MarkdownLinearGradient* gradient) {
  WritePoint(gradient->start);
  WritePoint(gradient->end);
  stream_->WriteInt32(static_cast<int32_t>(gradient->colors.size()));
  for (const auto color : gradient->colors) {
    stream_->WriteInt32(static_cast<int32_t>(color));
  }
  stream_->WriteInt32(static_cast<int32_t>(gradient->stops.size()));
  for (const auto stop : gradient->stops) {
    stream_->WriteFloat(stop);
  }
}

void MarkdownJavaCanvasHelper::WritePath(serval::markdown::MarkdownPath* path) {
  auto size = static_cast<int32_t>(path->path_ops_.size());
  stream_->WriteInt32(size);
  for (const auto& op : path->path_ops_) {
    stream_->WriteInt8(static_cast<int8_t>(op.op_));
    switch (op.op_) {
      case serval::markdown::MarkdownPath::kArc: {
        auto& arc = op.data_.arc_;
        WritePoint(arc.center_);
        stream_->WriteFloat(arc.radius_);
        stream_->WriteFloat(arc.start_angle_);
        stream_->WriteFloat(arc.end_angle_);
      } break;
      case serval::markdown::MarkdownPath::kOval: {
        WriteRect(op.data_.rect_);
      } break;
      case serval::markdown::MarkdownPath::kRect: {
        WriteRect(op.data_.rect_);
        break;
      }
      case serval::markdown::MarkdownPath::kRoundRect: {
        WriteRect(op.data_.round_rect_.rect_);
        stream_->WriteFloat(op.data_.round_rect_.radius_x_);
        stream_->WriteFloat(op.data_.round_rect_.radius_y_);
        break;
      }
      case serval::markdown::MarkdownPath::kMoveTo: {
        WritePoint(op.data_.point_);
        break;
      }
      case serval::markdown::MarkdownPath::kLineTo: {
        WritePoint(op.data_.point_);
        break;
      }
      case serval::markdown::MarkdownPath::kCubicTo: {
        WritePoint(op.data_.cubic_.control_1_);
        WritePoint(op.data_.cubic_.control_2_);
        WritePoint(op.data_.cubic_.end_);
        break;
      }
      case serval::markdown::MarkdownPath::kQuadTo: {
        WritePoint(op.data_.quad_.control_);
        WritePoint(op.data_.quad_.end_);
        break;
      }
    }
  }
}

}  // namespace serval::markdown
