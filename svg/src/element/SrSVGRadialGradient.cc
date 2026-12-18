// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGRadialGradient.h"

#include <vector>

#include "element/SrSVGStop.h"
#include "element/SrSVGTypes.h"

namespace serval {
namespace svg {
namespace element {

bool SrSVGRadialGradient::ParseAndSetAttribute(const char* name,
                                               const char* value) {
  if (strcmp(name, "gradientTransform") == 0) {
    return TryParseTransform(value, gradient_transform_);
  } else if (strcmp(name, "gradientUnits") == 0) {
    return ParseCoordinateUnits(value, gradient_units_);
  } else if (strcmp(name, "spreadMethod") == 0) {
    spread_method_ = make_serval_spread_method(value);
    return true;
  } else if (strcmp(name, "cx") == 0) {
    return ParseLengthAttribute(value, cx_);
  } else if (strcmp(name, "cy") == 0) {
    return ParseLengthAttribute(value, cy_);
  } else if (strcmp(name, "r") == 0) {
    return ParseLengthAttribute(value, r_, LengthRange::kNonNegative);
  } else if (strcmp(name, "fx") == 0) {
    return ParseLengthAttribute(value, fx_);
  } else if (strcmp(name, "fy") == 0) {
    return ParseLengthAttribute(value, fy_);
  }
  return SrSVGNode::ParseAndSetAttribute(name, value);
}

void SrSVGRadialGradient::ClearAnimatedAttribute(const std::string& name) {
  // An omitted focus follows the center, including subsequent cx/cy edits.
  if (name == "fx")
    fx_ = {0.f, SR_SVG_UNITS_UNKNOWN};
  else if (name == "fy")
    fy_ = {0.f, SR_SVG_UNITS_UNKNOWN};
  else
    SrSVGContainer::ClearAnimatedAttribute(name);
}

void SrSVGRadialGradient::OnRender(canvas::SrCanvas* canvas,
                                   SrSVGRenderContext& context) {
  std::vector<SrStop> stops;
  stops.reserve(children_.size());
  for (const auto* child : children_) {
    if (child && child->Tag() == SrSVGTag::kStop)
      stops.push_back(static_cast<const SrSVGStop*>(child)->Resolve(context));
  }
  const SrSVGLength& fx_length = fx_.unit == SR_SVG_UNITS_UNKNOWN ? cx_ : fx_;
  const SrSVGLength& fy_length = fy_.unit == SR_SVG_UNITS_UNKNOWN ? cy_ : fy_;
  float cx, cy, r, fx, fy;
  const auto horizontal = LengthAxis(SR_SVG_LENGTH_TYPE_HORIZONTAL);
  const auto vertical = LengthAxis(SR_SVG_LENGTH_TYPE_VERTICAL);
  const auto diagonal = LengthAxis(SR_SVG_LENGTH_TYPE_OTHER);
  if (!resolve_serval_length(&cx_, &context, horizontal, &cx) ||
      !resolve_serval_length(&cy_, &context, vertical, &cy) ||
      !resolve_serval_length(&r_, &context, diagonal, &r) ||
      !resolve_serval_length(&fx_length, &context, horizontal, &fx) ||
      !resolve_serval_length(&fy_length, &context, vertical, &fy))
    return;
  canvas->UpdateRadialGradient(id_.c_str(), gradient_transform_, spread_method_,
                               cx, cy, r, fx, fy, stops, gradient_units_);
}

}  // namespace element
}  // namespace svg
}  // namespace serval
