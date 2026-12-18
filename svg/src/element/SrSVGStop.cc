// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGStop.h"

#include <algorithm>
#include <cstring>

#include "element/SrSVGAnimation.h"

namespace serval {
namespace svg {
namespace element {

namespace {

bool ParseStopFraction(const char* value, SrSVGLength& out) {
  SrSVGLength parsed;
  if (!parse_serval_length(value, &parsed) ||
      (parsed.unit != SR_SVG_UNITS_NUMBER &&
       parsed.unit != SR_SVG_UNITS_PERCENTAGE))
    return false;
  out = parsed;
  return true;
}

}  // namespace

bool SrSVGStop::ParseAndSetAttribute(const char* name, const char* value) {
  if (strcmp(name, "id") == 0) {
    id_ = value;
    return true;
  } else if (strcmp(name, "offset") == 0) {
    return ParseStopFraction(value, stop_.offset);
  } else if (strcmp(name, "stop-color") == 0) {
    inherit_stop_color_ = !strcmp(value, "inherit");
    if (!inherit_stop_color_)
      stop_.stopColor = make_serval_color(value);
    return true;
  } else if (!strcmp(name, "color")) {
    if (!strcmp(value, "inherit") || !strcmp(value, "currentColor"))
      color_.reset();
    else
      color_ = make_serval_color(value);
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
    animation->BindTarget(this);
    animations_.push_back(animation);
  }
}

uint32_t SrSVGStop::ResolveStopColor(bool inherited,
                                     uint32_t default_color) const {
  auto color = stop_.stopColor;
  if (inherited || inherit_stop_color_) {
    const auto* gradient = authored_parent_ && authored_parent_->IsSVGNode()
                               ? static_cast<const SrSVGNode*>(authored_parent_)
                               : nullptr;
    const auto* value =
        gradient ? gradient->PresentationValue("stop-color") : nullptr;
    if (!value || *value == "inherit")
      return NSVG_RGB(0, 0, 0);
    color = make_serval_color(value->c_str());
  }
  // Inherited currentColor still refers to this stop's own color.
  return color.type == SERVAL_CURRENT_COLOR
             ? DefinitionColor(this, default_color)
             : color.color;
}

SrStop SrSVGStop::Resolve(SrSVGRenderContext& context) const {
  SrStop result = stop_;
  result.offset = {offset(context), SR_SVG_UNITS_NUMBER};
  result.stopOpacity = {opacity(context), SR_SVG_UNITS_NUMBER};
  const auto fallback =
      context.has_default_color ? context.default_color : NSVG_RGB(0, 0, 0);
  result.stopColor = {SERVAL_COLOR, ResolveStopColor(false, fallback)};
  return result;
}

void SrSVGStop::ApplyAnimations(double seconds, const IDMapper* id_mapper) {
  ApplyAnimationTracks(seconds, id_mapper, NSVG_RGB(0, 0, 0));
}

void SrSVGStop::ApplyAnimationTracks(double seconds, const IDMapper* id_mapper,
                                     uint32_t default_color) {
  std::unordered_map<std::string, std::string> presentation;
  auto apply = [&](const SrSVGAnimationSample& timing) {
    const auto* animation = timing.track;
    const auto name = animation->TargetAttributeName();
    const auto source = animation->PrepareSource();
    SrSVGAnimationContext context;
    context.timing = &timing;
    std::string underlying, inherited, current;
    if (name == "color" || name == "stop-color") {
      const bool color = name == "color";
      underlying = SrSVGNode::CssColorValue(
          color ? DefinitionColor(this, default_color)
                : ResolveStopColor(false, default_color));
      if (source.needs_inherited || (color && source.needs_color)) {
        inherited = SrSVGNode::CssColorValue(
            color ? DefinitionColor(authored_parent_, default_color)
                  : ResolveStopColor(true, default_color));
        context.inherited = &inherited;
      }
      if (source.needs_color) {
        current = color ? inherited
                        : SrSVGNode::CssColorValue(
                              DefinitionColor(this, default_color));
        context.current_color = &current;
      }
    } else if (auto it = presentation.find(name); it != presentation.end()) {
      underlying = it->second;
    } else if (auto it = base_attributes_.find(name);
               it != base_attributes_.end()) {
      underlying = it->second;
    } else if (const auto* initial = InitialValue(Tag(), name)) {
      underlying = initial;
    }
    SrSVGAnimation::Effect effect;
    if (!animation->Evaluate(seconds, id_mapper, underlying, &effect,
                             context) ||
        effect.attribute != name)
      return;
    effect.Compose(underlying);
    if (!saved_stop_)
      saved_stop_ = SavedStop{stop_, inherit_stop_color_, color_};
    if (ParseAndSetAttribute(name.c_str(), effect.value.c_str()) &&
        !effect.color)
      presentation[name] = std::move(effect.value);
  };
  // Sample color before any stop-color endpoints that depend on it.
  auto select = [](const SrSVGAnimation* track) {
    return track->TargetAttributeName() == "color" ? 0 : 1;
  };
  SrSVGAnimation::ForEachSample(animations_, seconds, id_mapper, select, apply);
}

void SrSVGStop::RestoreAnimatedAttributes() {
  if (saved_stop_) {
    stop_ = saved_stop_->stop;
    inherit_stop_color_ = saved_stop_->inherit_stop_color;
    color_ = saved_stop_->color;
    saved_stop_.reset();
  }
}

void SrSVGStop::ClearAnimatedAttribute(const std::string& name) {
  if (name == "color")
    color_.reset();
  else if (const auto* initial = InitialValue(SrSVGTag::kStop, name))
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
