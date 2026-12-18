// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGStop.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <sstream>

#include "element/SrSVGAnimation.h"
#include "utils/SrSVGNumber.h"

namespace serval {
namespace svg {
namespace element {

namespace {

const char* StopInitialValue(std::string_view name) {
  if (name == "offset")
    return "0";
  if (name == "stop-opacity")
    return "1";
  if (name == "stop-color")
    return "black";
  return nullptr;
}

bool ParseStopFraction(const char* value, SrSVGLength& out) {
  SrSVGLength parsed;
  if (!parse_serval_length(value, &parsed) ||
      (parsed.unit != SR_SVG_UNITS_NUMBER &&
       parsed.unit != SR_SVG_UNITS_PERCENTAGE))
    return false;
  out = parsed;
  return true;
}

std::string AddAnimatedScalarValue(const std::string& base,
                                   const std::string& addition) {
  double base_number = 0.0;
  double addition_number = 0.0;
  const char* base_suffix;
  const char* addition_suffix;
  if (!SrSVGParseNumberWithSuffix(base.c_str(), &base_number, &base_suffix) ||
      !SrSVGParseNumberWithSuffix(addition.c_str(), &addition_number,
                                  &addition_suffix) ||
      strcmp(base_suffix, addition_suffix) != 0) {
    return "";
  }
  const double result = base_number + addition_number;
  if (!isfinite(result) || fabs(result) > FLT_MAX)
    return "";
  std::ostringstream stream;
  stream << result << base_suffix;
  return stream.str();
}

}  // namespace

bool SrSVGStop::ParseAndSetAttribute(const char* name, const char* value) {
  if (strcmp(name, "id") == 0) {
    id_ = value;
    return true;
  } else if (strcmp(name, "offset") == 0) {
    return ParseStopFraction(value, stop_.offset);
  } else if (strcmp(name, "stop-color") == 0) {
    stop_.stopColor = make_serval_color(value);
    return true;
  } else if (strcmp(name, "stop-opacity") == 0) {
    return ParseStopFraction(value, stop_.stopOpacity);
  } else if (strcmp(name, "style") == 0) {
    ParseStyle(value);
    return true;
  }
  return false;
}

void SrSVGStop::StoreAttribute(const char* name, const char* value) {
  if (name && value) {
    base_attributes_[name] = value;
  }
}

void SrSVGStop::AddAnimation(SrSVGAnimation* animation) {
  if (animation && std::find(animations_.begin(), animations_.end(),
                             animation) == animations_.end()) {
    animations_.push_back(animation);
  }
}

void SrSVGStop::ApplyAnimations(double seconds, const IDMapper* id_mapper) {
  auto base_value = [this](const std::string& name) -> std::string {
    auto base = base_attributes_.find(name);
    if (base != base_attributes_.end())
      return base->second;
    const auto* initial = StopInitialValue(name);
    return initial ? initial : "";
  };
  for (auto* animation : animations_) {
    if (!animation) {
      continue;
    }
    const std::string target_attribute = animation->TargetAttributeName();
    if (target_attribute.empty()) {
      continue;
    }
    auto it = animated_attributes_.find(target_attribute);
    const auto& underlying = it == animated_attributes_.end()
                                 ? base_value(target_attribute)
                                 : it->second;
    SrSVGAnimation::Effect effect;
    if (!animation->Evaluate(seconds, id_mapper, underlying, &effect) ||
        effect.attribute != target_attribute)
      continue;
    std::string value = effect.value;
    if (effect.additive && !underlying.empty()) {
      const std::string added = AddAnimatedScalarValue(underlying, value);
      if (!added.empty())
        value = added;
    }
    if (ParseAndSetAttribute(effect.attribute.c_str(), value.c_str()))
      animated_attributes_[effect.attribute] = std::move(value);
  }
}

void SrSVGStop::RestoreAnimatedAttributes() {
  for (const auto& [name, value] : animated_attributes_) {
    auto it = base_attributes_.find(name);
    if (it != base_attributes_.end())
      ParseAndSetAttribute(name.c_str(), it->second.c_str());
    else
      ClearAnimatedAttribute(name);
  }
  animated_attributes_.clear();
}

void SrSVGStop::ClearAnimatedAttribute(const std::string& name) {
  if (const auto* initial = StopInitialValue(name))
    ParseAndSetAttribute(name.c_str(), initial);
}

float SrSVGStop::offset(SrSVGRenderContext& context) const {
  if (stop_.offset.unit == SR_SVG_UNITS_PERCENTAGE) {
    return convert_serval_length_to_float(&(stop_.offset), &context,
                                          SR_SVG_LENGTH_TYPE_NUMERIC);
  } else if (stop_.offset.unit == SR_SVG_UNITS_NUMBER) {
    return stop_.offset.value;
  }
  return 0.f;
}

float SrSVGStop::opacity(SrSVGRenderContext& context) const {
  if (stop_.stopOpacity.unit == SR_SVG_UNITS_PERCENTAGE) {
    return convert_serval_length_to_float(&(stop_.stopOpacity), &context,
                                          SR_SVG_LENGTH_TYPE_NUMERIC);
  } else if (stop_.stopOpacity.unit == SR_SVG_UNITS_NUMBER) {
    return stop_.stopOpacity.value;
  }
  return 1.f;
}

}  // namespace element
}  // namespace svg
}  // namespace serval
