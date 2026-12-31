// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGPattern.h"

#include <cstring>
#include <limits>

namespace serval {
namespace svg {
namespace element {

bool SrSVGPattern::ParseAndSetAttribute(const char* name, const char* value) {
  if (strcmp(name, "x") == 0) {
    return ParseLengthAttribute(value, x_);
  } else if (strcmp(name, "y") == 0) {
    return ParseLengthAttribute(value, y_);
  } else if (strcmp(name, "width") == 0) {
    return ParseLengthAttribute(value, width_, LengthRange::kNonNegative);
  } else if (strcmp(name, "height") == 0) {
    return ParseLengthAttribute(value, height_, LengthRange::kNonNegative);
  } else if (strcmp(name, "patternUnits") == 0) {
    if (!ParseCoordinateUnits(value, pattern_units_))
      return false;
    has_pattern_units_ = true;
    return true;
  } else if (strcmp(name, "patternContentUnits") == 0) {
    if (!ParseCoordinateUnits(value, pattern_content_units_))
      return false;
    has_pattern_content_units_ = true;
    return true;
  } else if (strcmp(name, "patternTransform") == 0) {
    if (!TryParseTransform(value, pattern_transform_))
      return false;
    has_pattern_transform_ = true;
    return true;
  } else if (strcmp(name, "viewBox") == 0) {
    if (!parse_serval_view_box(value, &view_box_))
      return false;
    has_view_box_ = true;
    return true;
  } else if (strcmp(name, "preserveAspectRatio") == 0) {
    if (!parse_serval_preserve_aspect_ratio(value, &preserve_aspect_ratio_))
      return false;
    has_preserve_aspect_ratio_ = true;
    return true;
  } else if (strcmp(name, "xlink:href") == 0 || strcmp(name, "href") == 0) {
    if (value[0] == '#') {
      href_ = std::string(value + 1);
    } else {
      href_.clear();
    }
    return true;
  }
  return SrSVGContainer::ParseAndSetAttribute(name, value);
}

void SrSVGPattern::ClearAnimatedAttribute(const std::string& name) {
  // Missing declarations fall back to the referenced pattern.
  if (name == "x")
    x_.reset();
  else if (name == "y")
    y_.reset();
  else if (name == "width")
    width_.reset();
  else if (name == "height")
    height_.reset();
  else if (name == "patternUnits")
    has_pattern_units_ = false;
  else if (name == "patternContentUnits")
    has_pattern_content_units_ = false;
  else if (name == "patternTransform")
    has_pattern_transform_ = false;
  else if (name == "viewBox")
    has_view_box_ = false;
  else if (name == "preserveAspectRatio")
    has_preserve_aspect_ratio_ = false;
  else
    SrSVGContainer::ClearAnimatedAttribute(name);
}

void SrSVGPattern::OnRender(canvas::SrCanvas* canvas,
                            SrSVGRenderContext& context) {
  // Pattern is a non-rendering paint server. It stays in IDMapper and should
  // be resolved lazily when a shape references url(#pattern-id).
  (void)canvas;
  (void)context;
}

void SrSVGPattern::RenderContent(canvas::SrCanvas* canvas,
                                 SrSVGRenderContext& context) const {
  // Tile rendering bypasses the paint server's normal Render entry point.
  ApplyTransform(canvas, context);
  const_cast<SrSVGPattern*>(this)->SrSVGContainer::OnRender(canvas, context);
}

}  // namespace element
}  // namespace svg
}  // namespace serval
