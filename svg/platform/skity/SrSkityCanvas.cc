// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "platform/skity/SrSkityCanvas.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include "element/SrSVGNode.h"
#include "element/SrSVGPattern.h"
#include "skity/effect/path_effect.hpp"
#include "skity/geometry/stroke.hpp"
#include "skity/graphic/path_builder.hpp"
#include "skity/graphic/path_op.hpp"
#include "skity/skity.hpp"
#include "utils/SrFloatComparison.h"
#include "utils/SrSVGPatternUtils.h"

#include <cstdint>
#include <string>

namespace serval {
namespace svg {
namespace skity {

static constexpr double kPi = 3.14159265358979323846264338327950288;

::skity::Matrix CreateAffineMatrix(const float* xform) {
  return {xform[0], xform[2], xform[4], xform[1], xform[3],
          xform[5], 0.f,      0.f,      1.f};
}

static bool ClipOversizedPatternFill(::skity::Canvas* canvas,
                                     const ::skity::Path& path,
                                     ::skity::Path* clipped_path) {
  const auto matrix = canvas->GetTotalMatrix();
  const auto bounds = matrix.MapRect(path.GetBounds());
  // The software rasterizer converts supersampled edges to signed 16.16
  // coordinates before clipping. Bound large pattern geometry first.
  constexpr float kSafeDeviceCoordinate = 4096.f;
  if (std::abs(bounds.Left()) < kSafeDeviceCoordinate &&
      std::abs(bounds.Top()) < kSafeDeviceCoordinate &&
      std::abs(bounds.Right()) < kSafeDeviceCoordinate &&
      std::abs(bounds.Bottom()) < kSafeDeviceCoordinate) {
    return false;
  }
  ::skity::Matrix inverse;
  if (!matrix.Invert(&inverse)) {
    return false;
  }
  ::skity::PathBuilder clip;
  // Keep new boolean-operation edges outside the antialiased canvas clip.
  clip.AddRect(canvas->GetGlobalClipBounds().MakeOutset(1.f, 1.f));
  ::skity::Path result;
  if (!::skity::PathOp::Execute(path.CopyWithMatrix(matrix), clip.Detach(),
                                ::skity::PathOp::Op::kIntersect, &result)) {
    return false;
  }
  *clipped_path = result.CopyWithMatrix(inverse);
  return true;
}

static inline void MultiplyTransformArray(const float (&lhs)[6],
                                          const float (&rhs)[6],
                                          float (&out)[6]) {
  out[0] = lhs[0] * rhs[0] + lhs[2] * rhs[1];
  out[1] = lhs[1] * rhs[0] + lhs[3] * rhs[1];
  out[2] = lhs[0] * rhs[2] + lhs[2] * rhs[3];
  out[3] = lhs[1] * rhs[2] + lhs[3] * rhs[3];
  out[4] = lhs[0] * rhs[4] + lhs[2] * rhs[5] + lhs[4];
  out[5] = lhs[1] * rhs[4] + lhs[3] * rhs[5] + lhs[5];
}

std::shared_ptr<::skity::ColorFilter> BuildSkityColorFilter(
    const canvas::SrFilterPrimitiveModel& primitive) {
  if (primitive.color_matrix_type == "luminanceToAlpha") {
    static const float kLumaToAlpha[20] = {
        0.f,     0.f,     0.f,     0.f, 0.f,  //
        0.f,     0.f,     0.f,     0.f, 0.f,  //
        0.f,     0.f,     0.f,     0.f, 0.f,  //
        0.2126f, 0.7152f, 0.0722f, 0.f, 0.f,
    };
    return ::skity::ColorFilters::Matrix(kLumaToAlpha);
  }
  if (primitive.color_matrix_values.size() != 20) {
    return nullptr;
  }
  return ::skity::ColorFilters::Matrix(primitive.color_matrix_values.data());
}

std::shared_ptr<::skity::ImageFilter> BuildSkityImageFilter(
    const canvas::SrFilterModel& filter) {
  std::shared_ptr<::skity::ImageFilter> current_filter;
  for (const auto& primitive : filter.primitives) {
    std::shared_ptr<::skity::ImageFilter> next_filter;
    switch (primitive.type) {
      case canvas::SrFilterPrimitiveType::kGaussianBlur: {
        if (primitive.std_deviation_x <= 0.f &&
            primitive.std_deviation_y <= 0.f) {
          continue;
        }
        next_filter = ::skity::ImageFilters::Blur(primitive.std_deviation_x,
                                                  primitive.std_deviation_y);
        break;
      }
      case canvas::SrFilterPrimitiveType::kOffset: {
        if (primitive.dx == 0.f && primitive.dy == 0.f) {
          continue;
        }
        next_filter = ::skity::ImageFilters::MatrixTransform(
            ::skity::Matrix::Translate(primitive.dx, primitive.dy));
        break;
      }
      case canvas::SrFilterPrimitiveType::kColorMatrix: {
        auto color_filter = BuildSkityColorFilter(primitive);
        if (!color_filter) {
          return nullptr;
        }
        next_filter = ::skity::ImageFilters::ColorFilter(color_filter);
        break;
      }
      case canvas::SrFilterPrimitiveType::kComposite:
      case canvas::SrFilterPrimitiveType::kBlend:
      case canvas::SrFilterPrimitiveType::kFlood:
        return nullptr;
    }

    if (!next_filter) {
      continue;
    }
    current_filter = current_filter ? ::skity::ImageFilters::Compose(
                                          next_filter, current_filter)
                                    : next_filter;
  }
  return current_filter;
}

static inline void CopyTransformArray(const float (&src)[6], float (&out)[6]) {
  for (size_t i = 0; i < 6; ++i) {
    out[i] = src[i];
  }
}

static inline void CopyTransformArray(const std::array<float, 6>& src,
                                      float (&out)[6]) {
  for (size_t i = 0; i < src.size(); ++i) {
    out[i] = src[i];
  }
}

static inline void ResolveObjectBoundingBoxTransform(const float (&form)[6],
                                                     float left, float top,
                                                     float width, float height,
                                                     float (&out)[6]) {
  if (width == 0.f || height == 0.f) {
    CopyTransformArray(form, out);
    return;
  }
  const float bbox_to_user[6] = {width, 0.f, 0.f, height, left, top};
  const float user_to_bbox[6] = {1.f / width,  0.f,           0.f,
                                 1.f / height, -left / width, -top / height};
  float temp[6];
  MultiplyTransformArray(bbox_to_user, form, temp);
  MultiplyTransformArray(temp, user_to_bbox, out);
}

static ::skity::Matrix CreateRadialGradientAspectMatrix(::skity::Rect bound) {
  float form[6] = {1.f, 0.f, 0.f, 1.f, 0.f, 0.f};
  if (bound.Width() > bound.Height() && bound.Width() != 0.f) {
    float scale = bound.Height() / bound.Width();
    form[3] = scale;
    form[5] = bound.Top() * (1.f - scale);
  } else if (bound.Height() > bound.Width() && bound.Height() != 0.f) {
    float scale = bound.Width() / bound.Height();
    form[0] = scale;
    form[4] = bound.Left() * (1.f - scale);
  }
  return CreateAffineMatrix(form);
}

static void SRSVGArcToBezier(::skity::PathBuilder* path, double cx, double cy,
                             double a, double b, double e1x, double e1y,
                             double theta, double start, double sweep) {
  // Maximum of 45 degrees per cubic Bezier segment
  int numSegments = (int)ceil(fabs(sweep * 4 / kPi));

  double eta1 = start;
  double cosTheta = cos(theta);
  double sinTheta = sin(theta);
  double cosEta1 = cos(eta1);
  double sinEta1 = sin(eta1);
  double ep1x = (-a * cosTheta * sinEta1) - (b * sinTheta * cosEta1);
  double ep1y = (-a * sinTheta * sinEta1) + (b * cosTheta * cosEta1);

  double anglePerSegment = sweep / numSegments;
  for (int i = 0; i < numSegments; i++) {
    double eta2 = eta1 + anglePerSegment;
    double sinEta2 = sin(eta2);
    double cosEta2 = cos(eta2);
    double e2x = cx + (a * cosTheta * cosEta2) - (b * sinTheta * sinEta2);
    double e2y = cy + (a * sinTheta * cosEta2) + (b * cosTheta * sinEta2);
    double ep2x = -a * cosTheta * sinEta2 - b * sinTheta * cosEta2;
    double ep2y = -a * sinTheta * sinEta2 + b * cosTheta * cosEta2;
    double tanDiff2 = tan((eta2 - eta1) / 2);
    double alpha =
        sin(eta2 - eta1) * (sqrt(4 + (3 * tanDiff2 * tanDiff2)) - 1) / 3;
    double q1x = e1x + alpha * ep1x;
    double q1y = e1y + alpha * ep1y;
    double q2x = e2x - alpha * ep2x;
    double q2y = e2y - alpha * ep2y;
    path->CubicTo(q1x, q1y, q2x, q2y, e2x, e2y);
    eta1 = eta2;
    e1x = e2x;
    e1y = e2y;
    ep1x = ep2x;
    ep1y = ep2y;
  }
}

static void SrSVGDrawArc(::skity::PathBuilder* path, float x, float y, float x1,
                         float y1, float a, float b, float theta,
                         const bool isMoreThanHalf, const bool isPositiveArc) {
  float thetaD = (kPi * theta) / 180;
  float cosTheta = cosf(thetaD);
  float sinTheta = sinf(thetaD);
  float x0p = (x * cosTheta + y * sinTheta) / a;
  float y0p = (-x * sinTheta + y * cosTheta) / b;
  float x1p = (x1 * cosTheta + y1 * sinTheta) / a;
  float y1p = (-x1 * sinTheta + y1 * cosTheta) / b;

  float dx = x0p - x1p;
  float dy = y0p - y1p;
  float xm = (x0p + x1p) / 2;
  float ym = (y0p + y1p) / 2;

  float dCircle = dx * dx + dy * dy;
  if (fabsf(dCircle) < 1e-6) {
    // Path parse error in elliptical arc: all points are coincident
    return;
  }
  float disc = 1.0f / dCircle - 1.0f / 4.0f;
  if (disc < 0) {
    float adjust = sqrtf(dCircle) / 1.99999f;
    SrSVGDrawArc(path, x, y, x1, y1, a * adjust, b * adjust, theta,
                 isMoreThanHalf, isPositiveArc);
    return;
  }
  float s = sqrtf(disc);
  float sDx = s * dx;
  float sDy = s * dy;
  float cx;
  float cy;
  if (isMoreThanHalf == isPositiveArc) {
    cx = xm - sDy;
    cy = ym + sDx;
  } else {
    cx = xm + sDy;
    cy = ym - sDx;
  }
  float eta0 = atan2((y0p - cy), (x0p - cx));
  float eta1 = atan2((y1p - cy), (x1p - cx));
  float sweep = (eta1 - eta0);
  if (isPositiveArc != (sweep >= 0)) {
    if (sweep > 0) {
      sweep -= 2 * kPi;
    } else {
      sweep += 2 * kPi;
    }
  }
  cx *= a;
  cy *= b;
  double tCx = cx;
  cx = cx * cosTheta - cy * sinTheta;
  cy = tCx * sinTheta + cy * cosTheta;
  SRSVGArcToBezier(path, cx, cy, a, b, x, y, thetaD, eta0, sweep);
}

::skity::Paint::Cap ConvertStrokeCap(SrSVGStrokeCap cap) {
  switch (cap) {
    case SR_SVG_STROKE_CAP_ROUND:
      return ::skity::Paint::kRound_Cap;
    case SR_SVG_STROKE_CAP_SQUARE:
      return ::skity::Paint::kSquare_Cap;
    case SR_SVG_STROKE_CAP_BUTT:
    default:
      return ::skity::Paint::kButt_Cap;
  }
}

::skity::Paint::Join ConvertStrokeJoin(SrSVGStrokeJoin join) {
  switch (join) {
    case SR_SVG_STROKE_JOIN_ROUND:
      return ::skity::Paint::kRound_Join;
    case SR_SVG_STROKE_JOIN_BEVEL:
      return ::skity::Paint::kBevel_Join;
    case SR_SVG_STROKE_JOIN_MITER:
    default:
      return ::skity::Paint::kMiter_Join;
  }
}

static void SetSkityFillType(::skity::Path& path, SrSVGFillRule rule) {
  const auto fill_type = rule == SR_SVG_EO_FILL
                             ? ::skity::Path::PathFillType::kEvenOdd
                             : ::skity::Path::PathFillType::kWinding;
  if (path.GetFillType() != fill_type) {
    ::skity::PathBuilder(std::move(path))
        .SetFillType(fill_type)
        .DetachTo(&path);
  }
}

static ::skity::PathBuilder BuildPolyline(const float* points,
                                          uint32_t n_points) {
  ::skity::PathBuilder builder;
  builder.MoveTo(points[0], points[1]);
  for (uint32_t i = 1; i < n_points; ++i) {
    builder.LineTo(points[2 * i], points[2 * i + 1]);
  }
  return builder;
}

SrWinPath::~SrWinPath() {}

void SrWinPath::AddPath(canvas::Path* path) {
  if (auto win_path = static_cast<SrWinPath*>(path)) {
    ::skity::PathBuilder builder(std::move(path_));
    if (win_path == this) {
      builder.AddPath(builder.Snapshot());
    } else {
      builder.AddPath(win_path->path_);
    }
    builder.DetachTo(&path_);
  }
}

SrSVGBox SrWinPath::GetBounds() const {
  auto bounds = path_.GetBounds();
  for (const auto& sibling : clip_siblings_)
    bounds.Join(sibling.GetBounds());
  return (SrSVGBox){.left = bounds.X(),
                    .top = bounds.Y(),
                    .width = bounds.Width(),
                    .height = bounds.Height()};
}

std::unique_ptr<canvas::Path> SrWinPath::CreateTransformCopy(
    const float (&xform)[6]) const {
  const auto matrix = CreateAffineMatrix(xform);
  auto copy = std::make_unique<SrWinPath>(path_.CopyWithMatrix(matrix));
  copy->clip_siblings_.reserve(clip_siblings_.size());
  for (const auto& sibling : clip_siblings_)
    copy->clip_siblings_.push_back(sibling.CopyWithMatrix(matrix));
  return copy;
}

void SrWinPath::Transform(const float (&xform)[6]) {
  const auto matrix = CreateAffineMatrix(xform);
  path_ = path_.CopyWithMatrix(matrix);
  for (auto& sibling : clip_siblings_)
    sibling = sibling.CopyWithMatrix(matrix);
}

void SrWinPath::SetFillType(SrSVGFillRule rule) {
  SetSkityFillType(path_, rule);
}

SrSVGFillRule SrWinPath::ClipFillRule() const {
  return path_.GetFillType() == ::skity::Path::PathFillType::kEvenOdd
             ? SR_SVG_EO_FILL
             : SR_SVG_FILL;
}

// skity path factory

std::unique_ptr<canvas::Path> SrPathFactorySkity::CreateCircle(float cx,
                                                               float cy,
                                                               float r) {
  ::skity::PathBuilder builder;
  return std::make_unique<SrWinPath>(builder.AddCircle(cx, cy, r).Detach());
}

std::unique_ptr<canvas::Path> SrPathFactorySkity::CreateMutable() {
  return std::make_unique<SrWinPath>();
}

std::unique_ptr<canvas::Path> SrPathFactorySkity::CreateRect(float x, float y,
                                                             float rx, float ry,
                                                             float width,
                                                             float height) {
  ::skity::PathBuilder builder;
  auto rect = ::skity::Rect(x, y, x + width, y + height);
  return std::make_unique<SrWinPath>(
      builder.AddRoundRect(rect, rx, ry).Detach());
}

std::unique_ptr<canvas::Path> SrPathFactorySkity::CreateLine(float start_x,
                                                             float start_y,
                                                             float end_x,
                                                             float end_y) {
  ::skity::PathBuilder builder;
  builder.MoveTo(start_x, start_y).LineTo(end_x, end_y);
  return std::make_unique<SrWinPath>(builder.Detach());
}

std::unique_ptr<canvas::Path> SrPathFactorySkity::CreateEllipse(
    float center_x, float center_y, float radius_x, float radius_y) {
  auto path = SrPathFactorySkity::CreateCircle(0.f, 0.f, 1.f);
  const float xform[6] = {radius_x, 0.f, 0.f, radius_y, center_x, center_y};
  path->Transform(xform);
  return path;
}

std::unique_ptr<canvas::Path> SrPathFactorySkity::CreatePolygon(
    float points[], uint32_t n_points) {
  if (!points || n_points < 2) {
    return nullptr;
  }
  return std::make_unique<SrWinPath>(
      BuildPolyline(points, n_points).Close().Detach());
}

std::unique_ptr<canvas::Path> SrPathFactorySkity::CreatePolyline(
    float points[], uint32_t n_points) {
  if (!points || n_points < 2) {
    return nullptr;
  }
  return std::make_unique<SrWinPath>(BuildPolyline(points, n_points).Detach());
}

static ::skity::Path BuildPath(const uint8_t* ops, uint64_t n_ops,
                               const float* args) {
  ::skity::PathBuilder path;
  uint64_t iArg = 0;
  float x = .0f, y = .0f;
  float cp1x = .0f, cp1y = .0f, cp2x = .0f, cp2y = .0f;
  for (uint64_t i = 0; i < n_ops; i++) {
    switch (ops[i]) {
      case SPO_MOVE_TO:
        x = args[iArg++];
        y = args[iArg++];
        path.MoveTo(x, y);
        break;
      case SPO_LINE_TO:
        x = args[iArg++];
        y = args[iArg++];
        path.LineTo(x, y);
        break;
      case SPO_CUBIC_BEZ:
        cp1x = args[iArg++];
        cp1y = args[iArg++];
        cp2x = args[iArg++];
        cp2y = args[iArg++];
        x = args[iArg++];
        y = args[iArg++];
        path.CubicTo(cp1x, cp1y, cp2x, cp2y, x, y);
        break;
      case SPO_QUAD_ARC:
        cp1x = args[iArg++];
        cp1y = args[iArg++];
        x = args[iArg++];
        y = args[iArg++];
        path.QuadTo(cp1x, cp1y, x, y);
        break;
      case SPO_ELLIPTICAL_ARC: {
        float c1x = args[iArg++], c1y = args[iArg++];
        float rx = args[iArg++];
        float ry = args[iArg++];
        float angle = args[iArg++];
        bool largeArc = fabs(args[iArg++]) > 1e-6 ? true : false;
        bool sweep = fabs(args[iArg++]) > 1e-6 ? true : false;
        float x = args[iArg++];
        float y = args[iArg++];
        SrSVGDrawArc(&path, c1x, c1y, x, y, rx, ry, angle, largeArc, sweep);
        break;
      }
      case SPO_CLOSE:
        path.Close();
        break;
      default:
        break;
    }
  }
  return path.Detach();
}

std::unique_ptr<canvas::Path> SrPathFactorySkity::CreatePath(uint8_t ops[],
                                                             uint64_t n_ops,
                                                             float args[],
                                                             uint64_t n_args) {
  return std::make_unique<SrWinPath>(BuildPath(ops, n_ops, args));
}

void SrPathFactorySkity::UnionClipPath(canvas::Path* dst,
                                       std::unique_ptr<canvas::Path> child) {
  auto& group = *static_cast<SrWinPath*>(dst);
  auto& part = *static_cast<SrWinPath*>(child.get());
  if (part.path_.IsEmpty())
    return;
  if (group.path_.IsEmpty())
    group.path_ = std::move(part.path_);
  else
    group.clip_siblings_.push_back(std::move(part.path_));
  for (auto& sibling : part.clip_siblings_)
    group.clip_siblings_.push_back(std::move(sibling));
}

void SrPathFactorySkity::Op(canvas::Path* path1, canvas::Path* path2,
                            canvas::OP type) {
  auto path_q2d_1 = static_cast<SrWinPath*>(path1);
  auto path_q2d_2 = static_cast<SrWinPath*>(path2);
  if (!path_q2d_1 || !path_q2d_2) {
    return;
  }
  switch (type) {
    case canvas::DIFFERENCE:
      break;
    case canvas::INTERSECT:
      break;
    case canvas::UNION:
      path_q2d_1->AddPath(path_q2d_2);
      break;
    case canvas::XOR:
      break;
    case canvas::REVERSE_DIFFERENCE:
      break;
    default:
      break;
  }
}

std::unique_ptr<canvas::Path> SrPathFactorySkity::CreateStrokePath(
    const canvas::Path* path, float width, SrSVGStrokeCap cap,
    SrSVGStrokeJoin join, float miter_limit) {
  return CreateStrokePath(path, width, cap, join, miter_limit, 0.f, nullptr, 0);
}

std::unique_ptr<canvas::Path> SrPathFactorySkity::CreateStrokePath(
    const canvas::Path* path, float width, SrSVGStrokeCap cap,
    SrSVGStrokeJoin join, float miter_limit, float dash_offset,
    float* dash_array, size_t dash_array_length) {
  const auto* skity_path = static_cast<const SrWinPath*>(path);
  if (!skity_path || !FloatsLarger(width, 0.f)) {
    return nullptr;
  }

  ::skity::Paint paint;
  paint.SetStyle(::skity::Paint::kStroke_Style);
  paint.SetStrokeWidth(width);
  paint.SetStrokeCap(ConvertStrokeCap(cap));
  paint.SetStrokeJoin(ConvertStrokeJoin(join));
  paint.SetStrokeMiter(miter_limit);

  const ::skity::Path* stroke_source = skity_path->GetSkityPath();
  ::skity::Path dashed_path;
  if (dash_array && dash_array_length > 0) {
    auto path_effect = ::skity::PathEffect::MakeDashPathEffect(
        dash_array, static_cast<int>(dash_array_length), dash_offset);
    if (path_effect &&
        path_effect->FilterPath(&dashed_path, *stroke_source, true, paint)) {
      stroke_source = &dashed_path;
    }
  }

  ::skity::Stroke stroke(paint);
  ::skity::Path quad_path;
  ::skity::Path stroke_path;
  stroke.QuadPath(*stroke_source, &quad_path);
  stroke.StrokePath(quad_path, &stroke_path);
  SetSkityFillType(stroke_path, SR_SVG_FILL);
  return std::make_unique<SrWinPath>(std::move(stroke_path));
}

/// sr canvas

SrSkityCanvas::SrSkityCanvas(::skity::Canvas* canvas, ImageCallback callback)
    : canvas_(canvas),
      image_callback_(std::move(callback)),
      path_factory_(std::make_unique<SrPathFactorySkity>()) {}

SrSkityCanvas::~SrSkityCanvas() {}

canvas::PathFactory* SrSkityCanvas::PathFactory() {
  return path_factory_.get();
}

void SrSkityCanvas::DrawTextBlob(const std::shared_ptr<::skity::TextBlob>& blob,
                                 float x, float y,
                                 const ::skity::Paint& paint) {
  canvas_->DrawTextBlob(blob, x, y, paint);
}

void SrSkityCanvas::PushTransformState() {
  transform_stack_.push_back(current_transform_);
}

void SrSkityCanvas::PopTransformState() {
  if (!transform_stack_.empty()) {
    current_transform_ = transform_stack_.back();
    transform_stack_.pop_back();
  }
}

void SrSkityCanvas::Save() {
  canvas_->Save();
  PushTransformState();
}

void SrSkityCanvas::Restore() {
  canvas_->Restore();
  PopTransformState();
}

void SrSkityCanvas::SaveLayer(const SrSVGBox* bounds) {
  ::skity::Rect layer_bounds = canvas_->GetLocalClipBounds();
  if (bounds) {
    layer_bounds = ::skity::Rect::MakeXYWH(bounds->left, bounds->top,
                                           bounds->width, bounds->height);
  }
  canvas_->SaveLayer(layer_bounds, ::skity::Paint());
  PushTransformState();
  canvas_->DrawColor(0, ::skity::BlendMode::kSrc);
}

void SrSkityCanvas::RestoreLayer() {
  canvas_->Restore();
  PopTransformState();
}

void SrSkityCanvas::BeginOpacityLayer(const SrSVGBox* bounds, float opacity) {
  ::skity::Rect layer_bounds = canvas_->GetLocalClipBounds();
  if (bounds) {
    layer_bounds = ::skity::Rect::MakeXYWH(bounds->left, bounds->top,
                                           bounds->width, bounds->height);
  }
  ::skity::Paint paint;
  paint.SetAlpha(static_cast<uint8_t>(std::clamp(opacity, 0.f, 1.f) * 255.f));
  canvas_->SaveLayer(layer_bounds, paint);
  PushTransformState();
  canvas_->DrawColor(0, ::skity::BlendMode::kSrc);
}

void SrSkityCanvas::EndOpacityLayer() {
  RestoreLayer();
}

bool SrSkityCanvas::SupportsFilterModel(
    const canvas::SrFilterModel& filter) const {
  return canvas::SrSupportsLinearSourceGraphicFilterModel(filter);
}

void SrSkityCanvas::BeginFilterLayer(const SrSVGBox* bounds,
                                     const canvas::SrFilterModel& filter) {
  if (!TryBeginFilterLayer(bounds, filter))
    Save();
}

bool SrSkityCanvas::TryBeginFilterLayer(const SrSVGBox* bounds,
                                        const canvas::SrFilterModel& filter) {
  auto image_filter = BuildSkityImageFilter(filter);
  ::skity::Paint paint;
  if (!image_filter)
    return false;
  paint.SetImageFilter(image_filter);

  ::skity::Rect layer_bounds = canvas_->GetLocalClipBounds();
  if (bounds && bounds->width > 0.f && bounds->height > 0.f) {
    layer_bounds = ::skity::Rect::MakeXYWH(bounds->left, bounds->top,
                                           bounds->width, bounds->height);
  }
  canvas_->SaveLayer(layer_bounds, paint);
  PushTransformState();
  canvas_->DrawColor(0, ::skity::BlendMode::kSrc);
  return true;
}

void SrSkityCanvas::EndFilterLayer() {
  RestoreLayer();
}

void SrSkityCanvas::BeginMaskLayer(const SrSVGBox* bounds, bool is_luminance) {
  if (!TryBeginMaskLayer(bounds, is_luminance)) {
    ++mask_fallback_depth_;
    Save();
  }
}

bool SrSkityCanvas::TryBeginMaskLayer(const SrSVGBox* bounds,
                                      bool is_luminance) {
  if (mask_fallback_depth_ || mask_depth_ == masks_.size())
    return false;
  SaveLayer(bounds);
  masks_[mask_depth_++] = {is_luminance, false};
  return true;
}

void SrSkityCanvas::BeginMaskContentLayer() {
  TryBeginMaskContentLayer();
}

bool SrSkityCanvas::TryBeginMaskContentLayer() {
  if (mask_fallback_depth_ || !mask_depth_)
    return false;
  auto& mask = masks_[mask_depth_ - 1];
  if (mask.content_active)
    return false;
  ::skity::Paint paint;
  paint.SetBlendMode(::skity::BlendMode::kDstIn);
  if (mask.luminance) {
    static const float kLumaToAlpha[20] = {
        0.f,     0.f,     0.f,     0.f, 0.f,  //
        0.f,     0.f,     0.f,     0.f, 0.f,  //
        0.f,     0.f,     0.f,     0.f, 0.f,  //
        0.2126f, 0.7152f, 0.0722f, 0.f, 0.f,
    };
    paint.SetColorFilter(::skity::ColorFilters::Matrix(kLumaToAlpha));
  }
  canvas_->SaveLayer(canvas_->GetLocalClipBounds(), paint);
  PushTransformState();
  mask.content_active = true;
  return true;
}

void SrSkityCanvas::EndMaskContentLayer() {
  if (mask_fallback_depth_ || !mask_depth_)
    return;
  auto& mask = masks_[mask_depth_ - 1];
  if (mask.content_active) {
    RestoreLayer();
    mask.content_active = false;
  }
}

void SrSkityCanvas::EndMaskLayer() {
  if (mask_fallback_depth_) {
    --mask_fallback_depth_;
    Restore();
  } else if (mask_depth_) {
    EndMaskContentLayer();
    --mask_depth_;
    RestoreLayer();
  }
}

void SrSkityCanvas::RenderPatternTiles(
    const element::ResolvedPattern& resolved_pattern,
    const SrSVGBox& target_bounds) {

  SrSVGBox pattern_area = target_bounds;
  if (!element::IsIdentityTransform(resolved_pattern.pattern_transform)) {
    float inverse[6];
    if (!element::InvertAffineTransform(resolved_pattern.pattern_transform,
                                        inverse) ||
        !element::TryMapBounds(target_bounds, inverse, &pattern_area))
      return;
    Transform(resolved_pattern.pattern_transform);
  }

  float origin_x =
      resolved_pattern.x + std::floor((pattern_area.left - resolved_pattern.x) /
                                      resolved_pattern.width) *
                               resolved_pattern.width;
  float origin_y =
      resolved_pattern.y + std::floor((pattern_area.top - resolved_pattern.y) /
                                      resolved_pattern.height) *
                               resolved_pattern.height;
  float right = pattern_area.left + pattern_area.width;
  float bottom = pattern_area.top + pattern_area.height;
  element::PatternTileBudget budget(
      *current_render_context_, origin_x, origin_y, right, bottom,
      resolved_pattern.width, resolved_pattern.height);
  if (!budget.HasRemaining() ||
      !active_pattern_ids_.insert(resolved_pattern.id).second)
    return;
  const bool has_resolved_view_box =
      resolved_pattern.has_view_box &&
      FloatsLarger(resolved_pattern.view_box.width, 0.f) &&
      FloatsLarger(resolved_pattern.view_box.height, 0.f);
  const bool uses_object_bounding_box_content_units =
      resolved_pattern.pattern_content_units ==
      SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX;
  SrSVGRenderContext base_tile_context = *current_render_context_;
  // A pattern changes the content transform, but does not establish an SVG
  // viewport. Keep the caller's viewport/viewBox for percentage lengths.

  for (float step_y = origin_y; step_y < bottom && budget.HasRemaining();
       step_y += resolved_pattern.height) {
    for (float step_x = origin_x; step_x < right && budget.HasRemaining();
         step_x += resolved_pattern.width) {
      budget.Consume();
      Save();
      canvas_->ClipRect(::skity::Rect::MakeXYWH(
          step_x, step_y, resolved_pattern.width, resolved_pattern.height));

      SrSVGRenderContext tile_context = base_tile_context;
      if (has_resolved_view_box) {
        SrSVGBox tile_view_port{step_x, step_y, resolved_pattern.width,
                                resolved_pattern.height};
        float view_box_xform[6];
        calculate_view_box_transform(
            &tile_view_port, &resolved_pattern.view_box,
            resolved_pattern.preserve_aspect_ratio, view_box_xform);
        Transform(view_box_xform);
      } else {
        if (uses_object_bounding_box_content_units) {
          Translate(step_x, step_y);
          float scale_xform[6];
          xform_set_scale(scale_xform, target_bounds.width,
                          target_bounds.height);
          Transform(scale_xform);
        } else {
          Translate(step_x, step_y);
        }
      }

      auto* previous_render_context = current_render_context_;
      resolved_pattern.content_pattern->RenderContent(this, tile_context);
      current_render_context_ = previous_render_context;
      Restore();
    }
  }

  active_pattern_ids_.erase(resolved_pattern.id);
}

void SrSkityCanvas::RenderPatternFill(const ::skity::Path& path,
                                      const SrSVGRenderState& render_state,
                                      const char* iri) {
  ::skity::Rect path_bounds = path.GetBounds();
  SrSVGBox bounds{path_bounds.X(), path_bounds.Y(), path_bounds.Width(),
                  path_bounds.Height()};
  element::ResolvedPattern resolved_pattern;
  if (!element::ResolvePatternFromIri(iri, *current_render_context_, bounds,
                                      active_pattern_ids_, &resolved_pattern)) {
    return;
  }

  Save();
  SrWinPath clip_path(path);
  ClipPath(&clip_path, render_state.fill_rule);
  RenderPatternTiles(resolved_pattern, bounds);
  Restore();
}

void SrSkityCanvas::RenderPatternStroke(const ::skity::Path& path,
                                        const SrSVGRenderState& render_state,
                                        const char* iri) {
  if (!FloatsLarger(render_state.stroke_width, 0.f))
    return;
  ::skity::Rect path_bounds = path.GetBounds();
  SrSVGBox object_bounds{path_bounds.X(), path_bounds.Y(), path_bounds.Width(),
                         path_bounds.Height()};
  element::ResolvedPattern resolved_pattern;
  if (!element::ResolvePatternFromIri(iri, *current_render_context_,
                                      object_bounds, active_pattern_ids_,
                                      &resolved_pattern)) {
    return;
  }

  SrSVGStrokeCap stroke_line_cap = SR_SVG_STROKE_CAP_BUTT;
  SrSVGStrokeJoin stroke_line_join = SR_SVG_STROKE_JOIN_MITER;
  float stroke_miter_limit = element::SrSVGNode::s_stroke_miter_limit;
  float stroke_dash_offset = 0.f;
  float* dash_array = nullptr;
  size_t dash_array_length = 0;
  if (render_state.stroke_state) {
    stroke_line_cap = render_state.stroke_state->stroke_line_cap;
    stroke_line_join = render_state.stroke_state->stroke_line_join;
    stroke_miter_limit = render_state.stroke_state->stroke_miter_limit;
    stroke_dash_offset = render_state.stroke_state->stroke_dash_offset;
    dash_array = render_state.stroke_state->dash_array;
    dash_array_length = render_state.stroke_state->dash_array_length;
  }

  float current[6];
  float inverse[6];
  bool use_non_scaling_stroke = false;
  if (render_state.vector_effect == SR_SVG_VECTOR_EFFECT_NON_SCALING_STROKE) {
    CopyTransformArray(current_transform_, current);
    use_non_scaling_stroke = element::InvertAffineTransform(current, inverse);
  }

  ::skity::Path transformed_path;
  const ::skity::Path* stroke_source_path = &path;
  if (use_non_scaling_stroke) {
    transformed_path = path.CopyWithMatrix(CreateAffineMatrix(current));
    stroke_source_path = &transformed_path;
  }

  SrWinPath source_path(*stroke_source_path);
  auto stroke_clip_path = path_factory_->CreateStrokePath(
      &source_path, render_state.stroke_width, stroke_line_cap,
      stroke_line_join, stroke_miter_limit, stroke_dash_offset, dash_array,
      dash_array_length);
  if (!stroke_clip_path) {
    return;
  }

  SrSVGBox pattern_bounds = stroke_clip_path->GetBounds();
  if (use_non_scaling_stroke) {
    pattern_bounds = element::MapBounds(pattern_bounds, inverse);
  }

  Save();
  if (use_non_scaling_stroke) {
    Transform(inverse);
  }
  ClipPath(stroke_clip_path.get(), SR_SVG_FILL);
  if (use_non_scaling_stroke) {
    Transform(current);
  }
  RenderPatternTiles(resolved_pattern, pattern_bounds);
  Restore();
}

bool SrSkityCanvas::DrawNonScalingStroke(::skity::Path& path,
                                         const SrSVGRenderState& render_state) {
  if (render_state.vector_effect != SR_SVG_VECTOR_EFFECT_NON_SCALING_STROKE ||
      !render_state.stroke || !FloatsLarger(render_state.stroke_width, 0.f)) {
    return false;
  }

  float current[6];
  float inverse[6];
  CopyTransformArray(current_transform_, current);
  if (!element::InvertAffineTransform(current, inverse)) {
    return false;
  }

  ::skity::Path transformed_path =
      path.CopyWithMatrix(CreateAffineMatrix(current));
  SrSVGStrokeCap stroke_line_cap = SR_SVG_STROKE_CAP_BUTT;
  SrSVGStrokeJoin stroke_line_join = SR_SVG_STROKE_JOIN_MITER;
  float stroke_miter_limit = element::SrSVGNode::s_stroke_miter_limit;
  float stroke_dash_offset = 0.f;
  float* dash_array = nullptr;
  size_t dash_array_length = 0;
  if (render_state.stroke_state) {
    stroke_line_cap = render_state.stroke_state->stroke_line_cap;
    stroke_line_join = render_state.stroke_state->stroke_line_join;
    stroke_miter_limit = render_state.stroke_state->stroke_miter_limit;
    stroke_dash_offset = render_state.stroke_state->stroke_dash_offset;
    dash_array = render_state.stroke_state->dash_array;
    dash_array_length = render_state.stroke_state->dash_array_length;
  }

  SrWinPath source_path(transformed_path);
  auto stroke_path = path_factory_->CreateStrokePath(
      &source_path, render_state.stroke_width, stroke_line_cap,
      stroke_line_join, stroke_miter_limit, stroke_dash_offset, dash_array,
      dash_array_length);
  auto* skity_stroke_path =
      stroke_path ? static_cast<SrWinPath*>(stroke_path.get()) : nullptr;
  if (!skity_stroke_path) {
    return false;
  }

  Save();
  Transform(inverse);
  SrSVGRenderState stroke_fill_state = render_state;
  stroke_fill_state.fill = render_state.stroke;
  stroke_fill_state.fill_opacity = render_state.stroke_opacity;
  stroke_fill_state.stroke = nullptr;
  canvas_->DrawPath(
      *skity_stroke_path->GetSkityPath(),
      ConvertToPaint(stroke_fill_state, path.GetBounds(), false, current));
  Restore();
  return true;
}

void SrSkityCanvas::DrawPathWithRenderState(
    ::skity::Path& path, const SrSVGRenderState& input_render_state) {
  SrSVGRenderState render_state = input_render_state;
  SrSVGPaint default_fill{};
  default_fill.type = SERVAL_PAINT_COLOR;
  default_fill.content.color = {SERVAL_COLOR, NSVG_RGBA(0, 0, 0, 255)};
  // A missing computed fill means SVG's initial black paint, while an
  // explicit SERVAL_PAINT_NONE must continue to suppress filling.
  if (!render_state.fill) {
    render_state.fill = &default_fill;
  }
  SetSkityFillType(path, render_state.fill_rule);

  if (render_state.fill &&
      render_state.fill->type != SrSVGPaintType::SERVAL_PAINT_NONE) {
    const char* iri = render_state.fill->type == SERVAL_PAINT_IRI
                          ? render_state.fill->content.iri
                          : nullptr;
    // Resolve the current resource type before consulting the gradient cache.
    // A pattern with an empty tile still owns its ID.
    if (iri && current_render_context_ &&
        element::IsPatternIri(iri, *current_render_context_)) {
      RenderPatternFill(path, render_state, iri);
    } else if (render_state.fill->type != SERVAL_PAINT_IRI ||
               (iri && (lg_models_.count(iri) || rg_models_.count(iri)))) {
      ::skity::Path clipped_path;
      const auto& fill_path =
          !active_pattern_ids_.empty() &&
                  ClipOversizedPatternFill(canvas_, path, &clipped_path)
              ? clipped_path
              : path;
      canvas_->DrawPath(fill_path,
                        ConvertToPaint(render_state, path.GetBounds(), false));
    }
  }
  if (render_state.stroke &&
      render_state.stroke->type != SrSVGPaintType::SERVAL_PAINT_NONE) {
    const bool is_pattern_stroke =
        render_state.stroke->type == SrSVGPaintType::SERVAL_PAINT_IRI &&
        current_render_context_ && render_state.stroke->content.iri &&
        element::IsPatternIri(render_state.stroke->content.iri,
                              *current_render_context_);
    if (is_pattern_stroke) {
      RenderPatternStroke(path, render_state, render_state.stroke->content.iri);
      return;
    }
    if (DrawNonScalingStroke(path, render_state)) {
      return;
    }
    canvas_->DrawPath(path,
                      ConvertToPaint(render_state, path.GetBounds(), true));
  }
}

void SrSkityCanvas::DrawLine(const char*, float x1, float y1, float x2,
                             float y2, const SrSVGRenderState& render_state) {
  ::skity::PathBuilder builder;
  auto path = builder.MoveTo(x1, y1).LineTo(x2, y2).Detach();
  DrawPathWithRenderState(path, render_state);
}

void SrSkityCanvas::DrawRect(const char* id, float x, float y, float rx,
                             float ry, float width, float height,
                             const SrSVGRenderState& render_state) {
  ::skity::PathBuilder builder;
  auto path =
      builder.AddRoundRect({x, y, x + width, y + height}, rx, ry).Detach();
  DrawPathWithRenderState(path, render_state);
}

void SrSkityCanvas::DrawCircle(const char*, float cx, float cy, float r,
                               const SrSVGRenderState& render_state) {
  ::skity::PathBuilder builder;
  auto path = builder.AddCircle(cx, cy, r).Detach();
  DrawPathWithRenderState(path, render_state);
}

void SrSkityCanvas::DrawPolygon(const char*, float* points, uint32_t n_points,
                                const SrSVGRenderState& render_state) {
  if (!points || n_points < 2) {
    return;
  }
  auto path = BuildPolyline(points, n_points).Close().Detach();
  DrawPathWithRenderState(path, render_state);
}

void SrSkityCanvas::DrawPolyline(const char*, float* points, uint32_t n_points,
                                 const SrSVGRenderState& render_state) {
  if (!points || n_points < 2) {
    return;
  }
  auto path = BuildPolyline(points, n_points).Detach();
  DrawPathWithRenderState(path, render_state);
}

void SrSkityCanvas::DrawEllipse(const char*, float center_x, float center_y,
                                float radius_x, float radius_y,
                                const SrSVGRenderState& render_state) {
  auto path = ::skity::PathBuilder().AddCircle(0.f, 0.f, 1.f).Detach();
  path = path.CopyWithMatrix(::skity::Matrix{
      radius_x, 0.f, center_x, 0.f, radius_y, center_y, 0.f, 0.f, 1.f});
  DrawPathWithRenderState(path, render_state);
}

void SrSkityCanvas::DrawPath(const char*, uint8_t* ops, uint32_t n_ops,
                             float* args, uint32_t n_args,
                             const SrSVGRenderState& render_state) {
  canvas_->Save();
  auto path = BuildPath(ops, n_ops, args);
  DrawPathWithRenderState(path, render_state);
  canvas_->Restore();
}

void SrSkityCanvas::DrawUse(const char* href, float x, float y, float width,
                            float height) {}

void SrSkityCanvas::DrawImage(
    const char* url, float x, float y, float width, float height,
    const SrSVGPreserveAspectRatio& preserve_aspect_radio, float opacity) {
  if (url && *url) {
    const SrSVGBox view_port{x, y, width, height};
    if (image_callback_ && serval_svg_valid_box(&view_port)) {
      auto image = image_callback_(url);
      if (image) {
        const float image_width = static_cast<float>(image->Width());
        const float image_height = static_cast<float>(image->Height());
        float form[6];
        SrSVGBox view_box{0, 0, image_width, image_height};
        if (!resolve_serval_view_box_transform(&view_port, &view_box,
                                               preserve_aspect_radio, form)) {
          return;
        }
        canvas_->Save();
        canvas_->ClipRect(::skity::Rect::MakeXYWH(x, y, width, height));
        ::skity::Matrix box_transform{
            form[0], form[2], form[4], form[1], form[3], form[5], 0, 0, 1};
        canvas_->Concat(box_transform);
        ::skity::SamplingOptions options{};
        options.filter = ::skity::FilterMode::kLinear;
        ::skity::Paint paint;
        paint.SetAlpha(static_cast<uint8_t>(ClampUnitFloat(opacity) * 255.f));
        ::skity::Rect source = ::skity::Rect::MakeWH(image_width, image_height);
        if (source.Intersect(canvas_->GetLocalClipBounds())) {
          // The aspect-ratio transform already maps intrinsic image space to
          // its destination. Trim before software rasterization.
          canvas_->DrawImageRect(image, source, source, options, &paint);
        }
        canvas_->Restore();
      }
    }
  }
}

void SrSkityCanvas::SetViewBox(float x, float y, float width, float height) {
  canvas_->Save();
  canvas_->ResetMatrix();
  ::skity::Paint paint;
  paint.SetBlendMode(::skity::BlendMode::kSrc);
  paint.SetColor(0);
  auto rect = ::skity::Rect::MakeXYWH(x, y, width, height);
  canvas_->DrawRect(rect, paint);
  canvas_->Restore();
}

void SrSkityCanvas::UpdateLinearGradient(
    const char* id, const float (&gradient_transform)[6],
    const GradientSpread spread, float x1, float x2, float y1, float y2,
    const std::vector<SrStop>& stops,
    SrSVGObjectBoundingBoxUnitType bounding_box_type) {
  if (strlen(id)) {
    const auto key = std::string("#") + id;
    rg_models_.erase(key);
    lg_models_[key] = canvas::LinearGradientModel(
        spread, x1, x2, y1, y2, gradient_transform, stops, bounding_box_type);
  }
}

void SrSkityCanvas::UpdateRadialGradient(
    const char* id, const float (&gradient_transform)[6],
    const GradientSpread spread, float cx, float cy, float fr, float fx,
    float fy, const std::vector<SrStop>& stops,
    SrSVGObjectBoundingBoxUnitType bounding_box_type) {
  if (strlen(id)) {
    const auto key = std::string("#") + id;
    lg_models_.erase(key);
    rg_models_[key] = canvas::RadialGradientModel(spread, cx, cy, fr, fx, fy,
                                                  gradient_transform, stops,
                                                  bounding_box_type);
  }
}

void SrSkityCanvas::Translate(float x, float y) {
  float current[6];
  float out[6];
  CopyTransformArray(current_transform_, current);
  float translation[6];
  xform_set_translation(translation, x, y);
  if (!element::ComposeAffineTransform(current, translation, out))
    return;
  canvas_->Translate(x, y);
  current_transform_ = {out[0], out[1], out[2], out[3], out[4], out[5]};
}

void SrSkityCanvas::Transform(const float (&form)[6]) {
  float current[6];
  float out[6];
  CopyTransformArray(current_transform_, current);
  if (!element::ComposeAffineTransform(current, form, out))
    return;
  canvas_->Concat(CreateAffineMatrix(form));
  current_transform_ = {out[0], out[1], out[2], out[3], out[4], out[5]};
}

void SrSkityCanvas::ClipUnion(canvas::Path* path) {
  const auto& group = *static_cast<SrWinPath*>(path);
  if (group.clip_siblings_.empty()) {
    ClipPath(path, group.ClipFillRule());
    return;
  }
  // PathOp tessellates in its input coordinates. In objectBoundingBox units
  // even a large on-screen circle can have a radius smaller than one.
  const auto matrix = canvas_->GetTotalMatrix();
  const auto* intact = &group.path_;
  auto combined = intact->CopyWithMatrix(matrix);
  auto contains = [](const ::skity::Path& outer, const ::skity::Path& inner) {
    const auto r = inner.GetBounds();
    return outer.GetBounds().Contains(r) && outer.IsConvex() &&
           outer.Contains(r.Left(), r.Top()) &&
           outer.Contains(r.Right(), r.Top()) &&
           outer.Contains(r.Left(), r.Bottom()) &&
           outer.Contains(r.Right(), r.Bottom());
  };
  for (const auto& sibling : group.clip_siblings_) {
    auto part = sibling.CopyWithMatrix(matrix);
    // Nonempty contours can union to an empty silhouette (e.g. two lines).
    // Skity PathOp rejects an empty operand; restart with the next sibling.
    if (combined.IsEmpty()) {
      combined = std::move(part);
      intact = &sibling;
      continue;
    }
    if (intact) {
      // Preserve native curve rasterization when the union adds nothing, in
      // either order. A convex path contains the whole bounds if it contains
      // all four corners; checking just its bounds would also fill holes.
      if (contains(combined, part))
        continue;
      if (contains(part, combined)) {
        combined = std::move(part);
        intact = &sibling;
        continue;
      }
      intact = nullptr;
    }
    ::skity::Path result;
    if (::skity::PathOp::Execute(combined, part, ::skity::PathOp::Op::kUnion,
                                 &result))
      combined = std::move(result);
  }
  if (intact) {
    canvas_->ClipPath(*intact, ::skity::Canvas::ClipOp::kIntersect);
    return;
  }
  // Install a device-space clip, not a second transformation of the union.
  canvas_->ResetMatrix();
  canvas_->ClipPath(combined, ::skity::Canvas::ClipOp::kIntersect);
  canvas_->SetMatrix(matrix);
}

void SrSkityCanvas::ClipPath(canvas::Path* path, SrSVGFillRule clip_rule) {
  if (auto skity_path = static_cast<SrWinPath*>(path)) {
    skity_path->SetFillType(clip_rule);
    canvas_->ClipPath(*skity_path->GetSkityPath(),
                      ::skity::Canvas::ClipOp::kIntersect);
  }
}

std::shared_ptr<::skity::Shader> ConvertToLinearGradientShader(
    const canvas::LinearGradientModel& linear, ::skity::Rect bound) {
  float x1 = linear.x1_;
  float x2 = linear.x2_;
  float y1 = linear.y1_;
  float y2 = linear.y2_;
  if (linear.obb_type_ == SrSVGObjectBoundingBoxUnitType::
                              SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX) {
    x1 = bound.Left() + x1 * bound.Width();
    y1 = bound.Top() + y1 * bound.Height();
    x2 = bound.Left() + x2 * bound.Width();
    y2 = bound.Top() + y2 * bound.Height();
  }

  ::skity::Point pts[2];
  pts[0] = {x1, y1, 0.0, 1.0};
  pts[1] = {x2, y2, 0.0, 1.0};

  std::vector<::skity::Vec4> colors;
  std::vector<float> offsets;
  for (auto& stop : linear.stops_) {
    auto color = ::skity::Color4fFromColor(stop.stopColor.color);
    color.a *= stop.stopOpacity.value;
    colors.emplace_back(std::move(color));
    offsets.emplace_back(stop.offset.value);
  }
  if (colors.size() < 2) {
    return nullptr;
  }
  ::skity::TileMode mode = ::skity::TileMode::kClamp;
  if (linear.spread_mode_ == GradientSpread::reflect) {
    mode = ::skity::TileMode::kMirror;
  } else if (linear.spread_mode_ == GradientSpread::repeat) {
    mode = ::skity::TileMode::kRepeat;
  }
  auto lgs = ::skity::Shader::MakeLinear(pts, colors.data(), offsets.data(),
                                         linear.stop_size(), mode, 0);
  if (!lgs) {
    return nullptr;
  }
  float resolved_transform[6];
  if (linear.obb_type_ == SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX) {
    ResolveObjectBoundingBoxTransform(linear.gradient_transformer_,
                                      bound.Left(), bound.Top(), bound.Width(),
                                      bound.Height(), resolved_transform);
  } else {
    CopyTransformArray(linear.gradient_transformer_, resolved_transform);
  }
  lgs->SetLocalMatrix(CreateAffineMatrix(resolved_transform));
  return lgs;
}

std::shared_ptr<::skity::Shader> ConvertToRadialGradientShader(
    const canvas::RadialGradientModel& radial, ::skity::Rect bound) {
  ::skity::Point startCenter{radial.fx_, radial.fy_, 0.0f, 1.0f};
  ::skity::Point endCenter{radial.cx_, radial.cy_, 0.0f, 1.0f};
  float startRadius = 0.f;
  float endRadius = radial.r_;
  if (radial.obb_type_ == SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX) {
    auto max_size = std::max(bound.Width(), bound.Height());
    endRadius = radial.r_ * max_size;
    startCenter = {bound.Left() + radial.fx_ * max_size,
                   bound.Top() + radial.fy_ * max_size, 0.0f, 1.0f};
    endCenter = {bound.Left() + radial.cx_ * max_size,
                 bound.Top() + radial.cy_ * max_size, 0.0f, 1.0f};
  }

  std::vector<::skity::Vec4> colors;
  std::vector<float> offsets;
  for (auto& stop : radial.stops_) {
    auto color = ::skity::Color4fFromColor(stop.stopColor.color);
    color.a *= stop.stopOpacity.value;
    colors.emplace_back(std::move(color));
    offsets.emplace_back(stop.offset.value);
  }
  if (colors.size() < 2) {
    return nullptr;
  }
  ::skity::TileMode mode = ::skity::TileMode::kClamp;
  if (radial.spread_mode_ == GradientSpread::reflect) {
    mode = ::skity::TileMode::kMirror;
  } else if (radial.spread_mode_ == GradientSpread::repeat) {
    mode = ::skity::TileMode::kRepeat;
  }
  auto lgs = ::skity::Shader::MakeTwoPointConical(
      startCenter, startRadius, endCenter, endRadius, colors.data(),
      offsets.data(), radial.stop_size(), mode, 0);
  if (!lgs) {
    return nullptr;
  }
  float resolved_transform[6];
  if (radial.obb_type_ == SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX) {
    auto max_size = std::max(bound.Width(), bound.Height());
    ResolveObjectBoundingBoxTransform(radial.gradient_transformer_,
                                      bound.Left(), bound.Top(), max_size,
                                      max_size, resolved_transform);
    lgs->SetLocalMatrix(CreateRadialGradientAspectMatrix(bound) *
                        CreateAffineMatrix(resolved_transform));
  } else {
    CopyTransformArray(radial.gradient_transformer_, resolved_transform);
    lgs->SetLocalMatrix(CreateAffineMatrix(resolved_transform));
  }
  return lgs;
}

::skity::Paint SrSkityCanvas::ConvertToPaint(
    const SrSVGRenderState& render_state, ::skity::Rect bound, bool is_stroke,
    const float* shader_transform) {
  ::skity::Paint paint;
  paint.SetStyle(is_stroke ? ::skity::Paint::kStroke_Style
                           : ::skity::Paint::kFill_Style);
  float alpha =
      is_stroke ? render_state.stroke_opacity : render_state.fill_opacity;
  paint.SetAlpha(alpha * 255);
  if (is_stroke) {
    paint.SetStrokeWidth(render_state.stroke_width);
  }

  auto set_color = [&](uint32_t color, float opacity) {
    uint32_t a = static_cast<uint32_t>((color >> 24) * opacity);
    color = (color & 0x00FFFFFF) | (a << 24);
    if (is_stroke)
      paint.SetStrokeColor(color);
    else
      paint.SetFillColor(color);
  };
  const auto* source = is_stroke ? render_state.stroke : render_state.fill;
  if (source && source->type == SERVAL_PAINT_COLOR) {
    set_color(source->content.color.color, alpha);
  } else if (source && source->type == SERVAL_PAINT_IRI &&
             source->content.iri) {
    const char* iri = source->content.iri;
    const canvas::GradientModel* gradient = nullptr;
    std::shared_ptr<::skity::Shader> shader;
    if (auto it = lg_models_.find(iri); it != lg_models_.end()) {
      gradient = &it->second;
      if (gradient->stop_size() >= 2)
        shader = ConvertToLinearGradientShader(it->second, bound);
    } else if (auto it = rg_models_.find(iri); it != rg_models_.end()) {
      gradient = &it->second;
      if (gradient->stop_size() >= 2)
        shader = ConvertToRadialGradientShader(it->second, bound);
    }
    if (shader) {
      if (shader_transform)
        shader->SetLocalMatrix(CreateAffineMatrix(shader_transform) *
                               shader->GetLocalMatrix());
      paint.SetShader(shader);
    } else if (gradient && gradient->stop_size() == 1) {
      const auto& stop = gradient->stops_.front();
      set_color(stop.stopColor.color,
                alpha * ClampUnitFloat(stop.stopOpacity.value));
    } else {
      // A null shader otherwise leaves Skity's default black paint active.
      set_color(::skity::Color_TRANSPARENT, 0.f);
    }
  }

  if (is_stroke) {
    if (render_state.stroke_state) {
      paint.SetStrokeCap(
          ConvertStrokeCap(render_state.stroke_state->stroke_line_cap));
      paint.SetStrokeJoin(
          ConvertStrokeJoin(render_state.stroke_state->stroke_line_join));
      paint.SetStrokeMiter(render_state.stroke_state->stroke_miter_limit);
      if (render_state.stroke_state->dash_array &&
          render_state.stroke_state->dash_array_length > 0) {
        std::vector<float> pattern;
        for (size_t i = 0; i < render_state.stroke_state->dash_array_length;
             ++i) {
          pattern.emplace_back(render_state.stroke_state->dash_array[i]);
        }
        paint.SetPathEffect(::skity::PathEffect::MakeDashPathEffect(
            pattern.data(), pattern.size(),
            render_state.stroke_state->stroke_dash_offset));
      }
    }
  }

  if (blend_mode_override_) {
    paint.SetBlendMode(*blend_mode_override_);
  }

  return paint;
}

}  // namespace skity
}  // namespace svg
}  // namespace serval
