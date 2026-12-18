// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGNode.h"

#include "parser/SrSVGTraversalState.h"
#if defined(_WIN32) || defined(_WIN64)
#define _USE_MATH_DEFINES
#endif
#include <math.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cinttypes>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "utils/SrSVGNumber.h"

#include "canvas/SrCanvas.h"
#include "element/SrSVGAnimation.h"
#include "element/SrSVGClipPath.h"
#include "element/SrSVGContainer.h"
#include "element/SrSVGFilter.h"
#include "element/SrSVGFilterPrimitives.h"
#include "element/SrSVGLinearGradient.h"
#include "element/SrSVGMarker.h"
#include "element/SrSVGMask.h"
#include "element/SrSVGPattern.h"
#include "element/SrSVGRadialGradient.h"
#include "element/SrSVGTypes.h"
#include "element/SrSVGUse.h"
#include "parser/SrSVGParseLimits.h"
#include "utils/SrFloatComparison.h"

namespace serval {
namespace svg {
namespace element {

const float SrSVGNode::s_stroke_miter_limit = 4.f;

float SrSVGNode::ClampOpacity(float opacity) {
  return ClampUnitFloat(opacity);
}

namespace {

constexpr char kXlinkHref[] = "xlink:href";
constexpr std::string_view kMarkerShorthand = "marker";
constexpr std::array<std::string_view, 3> kMarkerLonghands{
    "marker-start", "marker-mid", "marker-end"};

bool IsInstanceProperty(std::string_view name) {
  return name == "fill" || name == "stroke" || name == "color" ||
         name == "stroke-width" || name == "fill-opacity" ||
         name == "stroke-opacity" || name == "stroke-linecap" ||
         name == "stroke-linejoin" || name == "stroke-miterlimit" ||
         name == "stroke-dasharray" || name == "stroke-dashoffset";
}

bool IsPatternValue(std::string_view name) {
  return name == "x" || name == "y" || name == "width" || name == "height" ||
         name == "patternUnits" || name == "patternContentUnits" ||
         name == "patternTransform" || name == "viewBox" ||
         name == "preserveAspectRatio";
}

bool IsMarkerProperty(std::string_view name) {
  return name == kMarkerShorthand ||
         std::find(kMarkerLonghands.begin(), kMarkerLonghands.end(), name) !=
             kMarkerLonghands.end();
}

std::string MarkerAnimationBase(const std::optional<std::string>& reference) {
  if (!reference) {
    // Resolve inherited values at draw time, including a use instance's style.
    return "inherit";
  }
  if (reference->empty()) {
    return "none";
  }
  return "url(#" + *reference + ")";
}

template <typename T>
void InheritProperty(T& inherited, const T& local, const T& parent_local,
                     const T& parent_inherited) {
  if (local) {
    inherited = local;
  } else if (parent_local) {
    inherited = parent_local;
  } else {
    // An empty parent value also replaces any inheritance cached at mount.
    inherited = parent_inherited;
  }
}

SrSVGLength MakePercentage(float value) {
  return SrSVGLength{value, SR_SVG_UNITS_PERCENTAGE};
}

std::string Trim(const std::string& value) {
  const auto start = std::find_if_not(value.begin(), value.end(), [](char c) {
    return std::isspace(static_cast<unsigned char>(c));
  });
  const auto end = std::find_if_not(value.rbegin(), value.rend(), [](char c) {
                     return std::isspace(static_cast<unsigned char>(c));
                   }).base();
  if (start >= end) {
    return "";
  }
  return std::string(start, end);
}

std::vector<std::string> SplitCssTokens(const std::string& value) {
  std::vector<std::string> tokens;
  std::stringstream stream(value);
  std::string token;
  while (stream >> token) {
    tokens.push_back(token);
  }
  return tokens;
}

bool IsHorizontalOriginKeyword(const std::string& token) {
  return token == "left" || token == "right";
}

bool IsVerticalOriginKeyword(const std::string& token) {
  return token == "top" || token == "bottom";
}

SrSVGLength OriginKeywordToLength(const std::string& token) {
  if (token == "right" || token == "bottom") {
    return MakePercentage(100.f);
  }
  if (token == "center") {
    return MakePercentage(50.f);
  }
  return MakePercentage(0.f);
}

SrSVGLength OriginTokenToLength(const std::string& token) {
  if (token == "left" || token == "right" || token == "top" ||
      token == "bottom" || token == "center") {
    return OriginKeywordToLength(token);
  }
  return make_serval_length(token.c_str());
}

float ResolveOriginLength(const SrSVGLength& length,
                          const SrSVGRenderContext& context,
                          const SrSVGBox& reference_box,
                          SrSVGLengthType length_type) {
  if (length.unit == SR_SVG_UNITS_PERCENTAGE) {
    const float size = length_type == SR_SVG_LENGTH_TYPE_VERTICAL
                           ? reference_box.height
                           : reference_box.width;
    return length.value / 100.f * size;
  }
  SrSVGRenderContext mutable_context = context;
  return convert_serval_length_to_float(&length, &mutable_context, length_type);
}

// Resource coordinates (e.g. gradient fractions and filter regions) use
// their own reference boxes, not the document's geometry axes.
SrSVGLengthType GeometryAxis(SrSVGTag tag, std::string_view name) {
  if (name == "stroke-width" || name == "stroke-dashoffset")
    return SR_SVG_LENGTH_TYPE_OTHER;
  switch (tag) {
    case SrSVGTag::kCircle:
    case SrSVGTag::kEllipse:
    case SrSVGTag::kImage:
    case SrSVGTag::kLine:
    case SrSVGTag::kRect:
    case SrSVGTag::kText:
    case SrSVGTag::kUse:
      if (name == "x" || name == "x1" || name == "x2" || name == "cx" ||
          name == "rx" || name == "width")
        return SR_SVG_LENGTH_TYPE_HORIZONTAL;
      if (name == "y" || name == "y1" || name == "y2" || name == "cy" ||
          name == "ry" || name == "height")
        return SR_SVG_LENGTH_TYPE_VERTICAL;
      if (name == "r")
        return SR_SVG_LENGTH_TYPE_OTHER;
      break;
    default:
      break;
  }
  return SR_SVG_LENGTH_TYPE_NUMERIC;
}

void ReplacePaint(SrSVGPaint*& paint, const char* value) {
  if (!strcmp(value, "inherit")) {
    release_serval_paint(std::exchange(paint, nullptr));
    return;
  }
  auto* replacement = make_serval_paint(value);
  if (replacement) {
    release_serval_paint(paint);
    paint = replacement;
  }
}

constexpr char kIdentityTransform[] = "matrix(1 0 0 1 0 0)";

// Element-specific initial values take precedence over common geometry.
const char* ResourceDefault(SrSVGTag tag, std::string_view name) {
  if (name == "preserveAspectRatio" &&
      (tag == SrSVGTag::kSvg || tag == SrSVGTag::kImage ||
       tag == SrSVGTag::kMarker || tag == SrSVGTag::kPattern))
    return "xMidYMid meet";
  if (tag == SrSVGTag::kMask || tag == SrSVGTag::kFilter) {
    if (name == "maskUnits" || name == "filterUnits")
      return "objectBoundingBox";
    if (name == "maskContentUnits" || name == "primitiveUnits")
      return "userSpaceOnUse";
    if (name == "mask-type")
      return "luminance";
    if (name == "x" || name == "y")
      return "-10%";
    if (name == "width" || name == "height")
      return "120%";
  } else if (tag == SrSVGTag::kLinearGradient ||
             tag == SrSVGTag::kRadialGradient) {
    if (name == "gradientUnits")
      return "objectBoundingBox";
    if (name == "spreadMethod")
      return "pad";
    if (name == "gradientTransform")
      return kIdentityTransform;
    if (tag == SrSVGTag::kLinearGradient) {
      if (name == "x2")
        return "1";
      if (name == "x1" || name == "y1" || name == "y2")
        return "0";
    } else if (name == "cx" || name == "cy" || name == "r") {
      return "0.5";
    }
  } else if (tag == SrSVGTag::kClipPath) {
    if (name == "clip-rule")
      return "nonzero";
    if (name == "clipPathUnits")
      return "userSpaceOnUse";
  } else if (tag == SrSVGTag::kMarker) {
    if (name == "refX" || name == "refY" || name == "orient")
      return "0";
    if (name == "markerWidth" || name == "markerHeight")
      return "3";
    if (name == "markerUnits")
      return "strokeWidth";
    if (name == "overflow")
      return "hidden";
    if (name == "viewBox")
      return "";
  } else if (tag == SrSVGTag::kPattern) {
    if (name == "patternUnits")
      return "objectBoundingBox";
    if (name == "patternContentUnits")
      return "userSpaceOnUse";
    if (name == "patternTransform")
      return kIdentityTransform;
  } else if (tag == SrSVGTag::kFeColorMatrix) {
    if (name == "type")
      return "matrix";
    if (name == "values")
      return "";
  } else if ((tag == SrSVGTag::kFeComposite || tag == SrSVGTag::kFeBlend) &&
             name == "in2") {
    return "";
  } else if (tag == SrSVGTag::kFeComposite) {
    if (name == "operator")
      return "over";
    if (name == "k1" || name == "k2" || name == "k3" || name == "k4")
      return "0";
  } else if (tag == SrSVGTag::kFeBlend && name == "mode") {
    return "normal";
  } else if (tag == SrSVGTag::kFeFlood) {
    if (name == "flood-opacity")
      return "1";
    if (name == "flood-color")
      return "black";
  }
  return nullptr;
}

// A missing declaration can have a concrete animation base while still
// needing to stay unset for inheritance or instance-specific rendering.
struct AttributeRule {
  const char* initial = nullptr;
  bool inherited = false;
  void (*unset)(SrSVGNode&) = nullptr;
};

template <auto Member>
void UnsetOptional(SrSVGNode& node) {
  (node.*Member).reset();
}

template <SrSVGPaint* SrSVGNode::*Member>
void UnsetPaint(SrSVGNode& node) {
  release_serval_paint(node.*Member);
  node.*Member = nullptr;
}

AttributeRule AttributeRuleFor(SrSVGTag tag, std::string_view name) {
  if (const char* initial = ResourceDefault(tag, name))
    return {initial};
  if (name == "transform-origin")
    return {tag == SrSVGTag::kSvg ? "50% 50%" : "0 0"};
  if (name == "x" || name == "y" || name == "x1" || name == "y1" ||
      name == "x2" || name == "y2" || name == "cx" || name == "cy" ||
      name == "r" || name == "rx" || name == "ry" || name == "width" ||
      name == "height" || name == "dx" || name == "dy" ||
      name == "stdDeviation")
    return {"0"};

  using Node = SrSVGNode;
  static constexpr struct {
    std::string_view name;
    AttributeRule rule;
  } rules[] = {
      {"fill", {"black", true, UnsetPaint<&Node::fill_>}},
      {"stroke", {"none", true, UnsetPaint<&Node::stroke_>}},
      {"color", {"black", true, UnsetOptional<&Node::color_>}},
      {"stroke-width", {"1", true, UnsetOptional<&Node::stroke_width_>}},
      {"fill-opacity", {"1", true, UnsetOptional<&Node::fill_opacity_>}},
      {"stroke-opacity", {"1", true, UnsetOptional<&Node::stroke_opacity_>}},
      {"opacity", {"1", false, UnsetOptional<&Node::opacity_>}},
      {"stroke-dashoffset",
       {"0", true, UnsetOptional<&Node::stroke_dash_offset_>}},
      {"stroke-dasharray",
       {"none", true,
        [](Node& node) {
          node.stroke_dash_array_.clear();
          node.has_stroke_dash_array_ = false;
        }}},
      {"stroke-linecap", {"butt", true, UnsetOptional<&Node::stroke_cap_>}},
      {"stroke-linejoin", {"miter", true, UnsetOptional<&Node::stroke_join_>}},
      {"stroke-miterlimit",
       {"4", true, UnsetOptional<&Node::stroke_miter_limit_>}},
      {"fill-rule", {"nonzero"}},
      {"vector-effect", {"none"}},
      {"clip-path", {"none", true, UnsetPaint<&Node::clip_path_>}},
      {"mask", {"none", true, UnsetPaint<&Node::mask_>}},
      {"filter", {"none", false, UnsetPaint<&Node::filter_>}},
      // Keep visibility late-bound for each <use> instance.
      {"visibility", {"inherit", false, UnsetOptional<&Node::visible_>}},
      {"display", {"inline"}},
      {"xml:space",
       {"default", true, UnsetOptional<&Node::preserve_xml_space_>}},
      {"text-anchor", {"start"}},
      {"font-size", {"14", true}},
      {"transform", {kIdentityTransform}},
      {"transform-box", {"view-box"}},
      {"d", {""}},
      {"points", {""}},
  };
  for (const auto& entry : rules)
    if (entry.name == name)
      return entry.rule;
  return {};
}

bool ParseNumberAttribute(const char* value, float* out,
                          bool allow_percent = false) {
  SrSVGLength length;
  if (!parse_serval_length(value, &length))
    return false;
  if (allow_percent && length.unit == SR_SVG_UNITS_PERCENTAGE) {
    *out = length.value / 100.f;
  } else if (length.unit == SR_SVG_UNITS_NUMBER) {
    *out = length.value;
  } else {
    return false;
  }
  return true;
}

bool ParseOpacityAttribute(const char* value, std::optional<float>& out) {
  float opacity;
  if (!ParseNumberAttribute(value, &opacity, true))
    return false;
  out = std::clamp(opacity, 0.f, 1.f);
  return true;
}

}  // namespace
SrSVGNode::StrokeStyle SrSVGNode::ResolveStrokeStyle() const {
  // The normal paint traversal already resolved the parent. A referenced
  // resource can enter here without visiting its authored ancestors.
  StrokeStyle result;
  if (inherited_stroke_)
    result = *inherited_stroke_;
  else if (auto* parent = InheritanceParent())
    result = parent->ResolveStrokeStyle();
  result.cap = stroke_cap_.value_or(result.cap);
  result.join = stroke_join_.value_or(result.join);
  result.miter_limit = stroke_miter_limit_.value_or(result.miter_limit);
  result.offset = stroke_dash_offset_.value_or(result.offset);
  if (has_stroke_dash_array_)
    result.dashes = &stroke_dash_array_;
  return result;
}

SrSVGNode::ScopedInheritance::ScopedInheritance(
    SrSVGNode& node, const SrSVGNode& parent, const SrSVGRenderContext& context)
    : node_(node),
      state_{node.inherit_fill_paint_,     node.inherit_stroke_paint_,
             node.inherit_clip_path_,      node.inherit_mask_,
             node.inherit_stroke_width_,   node.inherit_fill_opacity_,
             node.inherit_stroke_opacity_, node.inherit_color_,
             node.inherit_markers_,        node.inherit_visible_,
             node.scoped_paints_,          node.inherited_stroke_},
      stroke_(parent.ResolveStrokeStyle()) {
  const auto* traversal =
      static_cast<const parser::SrSVGTraversalState*>(context.traversal_state);
  if (traversal && traversal->use_depth && traversal->animation_time &&
      !node.animated_attributes_.empty()) {
    // A definition can be painted directly and by multiple uses in one frame.
    // Retain the original paint objects, including any pointers still borrowed
    // by an enclosing render. Hide this node's sampled strings while looking
    // up the starting declarations for the current instance.
    for (auto& [name, sampled] : node.animated_attributes_) {
      auto* value = std::get_if<std::string>(&sampled);
      if (!value || !IsInstanceProperty(name))
        continue;
      SrSVGPaint* paint = nullptr;
      if (name == "fill")
        paint = std::exchange(node.fill_, nullptr);
      else if (name == "stroke")
        paint = std::exchange(node.stroke_, nullptr);
      samples_.push_back({name, std::move(*value), paint});
      sampled = std::monostate{};
    }
    if (!samples_.empty())
      node.ApplyAnimationTracks(
          *traversal->animation_time,
          static_cast<const IDMapper*>(context.id_mapper),
          SamplePhase::kInstance,
          context.has_default_color
              ? std::optional<uint32_t>(context.default_color)
              : std::nullopt,
          traversal, &context);
  }
  node.inherited_stroke_ = &stroke_;
  node.scoped_paints_ = true;
  node.inherit_visible_ = parent.IsVisible();
  node.inherit_fill_paint_ =
      parent.ResolvePaint(&SrSVGNode::fill_, &SrSVGNode::inherit_fill_paint_);
  node.inherit_stroke_paint_ = parent.ResolvePaint(
      &SrSVGNode::stroke_, &SrSVGNode::inherit_stroke_paint_);
  node.inherit_clip_path_ = parent.ResolvePaint(&SrSVGNode::clip_path_,
                                                &SrSVGNode::inherit_clip_path_);
  node.inherit_mask_ =
      parent.ResolvePaint(&SrSVGNode::mask_, &SrSVGNode::inherit_mask_);
  // A referenced definition bypasses the normal traversal of its ancestors.
  // Read their sampled declarations, not the inheritance cached at mount.
  if (parent.Tag() == SrSVGTag::kMarker || parent.Tag() == SrSVGTag::kMask ||
      parent.Tag() == SrSVGTag::kPattern) {
    node.inherit_color_.reset();
    node.inherit_stroke_width_.reset();
    node.inherit_fill_opacity_.reset();
    node.inherit_stroke_opacity_.reset();
    node.inherit_markers_ = {};
    for (auto* ancestor = &parent; ancestor;
         ancestor = ancestor->InheritanceParent()) {
      if (!node.inherit_color_)
        node.inherit_color_ = ancestor->color_;
      if (!node.inherit_stroke_width_)
        node.inherit_stroke_width_ = ancestor->stroke_width_;
      if (!node.inherit_fill_opacity_)
        node.inherit_fill_opacity_ = ancestor->fill_opacity_;
      if (!node.inherit_stroke_opacity_)
        node.inherit_stroke_opacity_ = ancestor->stroke_opacity_;
      for (size_t i = 0; i < node.markers_.size(); ++i)
        if (!node.inherit_markers_[i])
          node.inherit_markers_[i] = ancestor->markers_[i];
    }
    return;
  }
  InheritProperty(node.inherit_stroke_width_, node.stroke_width_,
                  parent.stroke_width_, parent.inherit_stroke_width_);
  InheritProperty(node.inherit_fill_opacity_, node.fill_opacity_,
                  parent.fill_opacity_, parent.inherit_fill_opacity_);
  InheritProperty(node.inherit_stroke_opacity_, node.stroke_opacity_,
                  parent.stroke_opacity_, parent.inherit_stroke_opacity_);
  InheritProperty(node.inherit_color_, node.color_, parent.color_,
                  parent.inherit_color_);
  // Marker declarations on the child remain local. The inherited value comes
  // entirely from this parent, including an unset or explicit none value.
  for (size_t i = 0; i < node.markers_.size(); ++i) {
    node.inherit_markers_[i] =
        parent.markers_[i] ? parent.markers_[i] : parent.inherit_markers_[i];
  }
}

SrSVGNode::ScopedInheritance::~ScopedInheritance() {
  for (auto& sample : samples_) {
    if (sample.name == "fill" || sample.name == "stroke") {
      auto& paint = sample.name == "fill" ? node_.fill_ : node_.stroke_;
      release_serval_paint(std::exchange(paint, sample.paint));
    } else {
      node_.ParseAndSetAttribute(sample.name.c_str(), sample.value.c_str());
    }
    node_.animated_attributes_.at(sample.name) = std::move(sample.value);
  }
  node_.inherit_fill_paint_ = state_.fill_paint;
  node_.inherit_stroke_paint_ = state_.stroke_paint;
  node_.inherit_clip_path_ = state_.clip_path;
  node_.inherit_mask_ = state_.mask;
  node_.inherit_stroke_width_ = state_.stroke_width;
  node_.inherit_fill_opacity_ = state_.fill_opacity;
  node_.inherit_stroke_opacity_ = state_.stroke_opacity;
  node_.inherit_color_ = state_.color;
  node_.inherit_markers_ = std::move(state_.markers);
  node_.inherit_visible_ = state_.visible;
  node_.scoped_paints_ = state_.scoped_paints;
  node_.inherited_stroke_ = state_.stroke;
}

void SrSVGNodeBase::Render(canvas::SrCanvas* const canvas,
                           SrSVGRenderContext& context) {
  RenderInternal(canvas, context, nullptr, 0);
}

bool SrSVGNodeBase::RenderInternal(canvas::SrCanvas* canvas,
                                   SrSVGRenderContext& context,
                                   const size_t* path, size_t count,
                                   RenderMode mode) {
  // A referenced mask or marker still contributes its contents when the
  // definition has display="none". Children enter through normal Render().
  if (mode == RenderMode::kNormal && IsSVGNode() &&
      static_cast<SrSVGNode*>(this)->display_none_)
    return false;
  parser::SrSVGRenderScope render_scope(&context, this);
  if (!render_scope)
    return false;
  bool rendered = false;
  auto render_source = [&] {
    if (!path) {
      OnRender(canvas, context);
      rendered = true;
    } else if (auto* container = AsContainer()) {
      rendered = container->RenderChildren(canvas, context, path, count);
    }
  };
  parser::SrSVGViewBoxScope view_box_scope(context);
  canvas->Save();
  canvas->SetRenderContext(&context);
  OnPrepareToRender(canvas, context);
  parser::SrSVGOffscreenScope filter_budget(context);
  bool filter_layer_active = false;
  canvas::SrFilterModel filter_model;
  bool filter_output_empty = false;
  auto clip_to_box = [&canvas](const SrSVGBox& box) {
    auto clip_path = canvas->PathFactory()->CreateRect(
        box.left, box.top, 0.f, 0.f, box.width, box.height);
    if (clip_path) {
      canvas->ClipPath(clip_path.get(), SR_SVG_FILL);
    }
  };
  if (canvas->SupportsFilters() && IsSVGNode() && Tag() != SrSVGTag::kMask &&
      Tag() != SrSVGTag::kFilter) {
    auto* svg_node = static_cast<SrSVGNode*>(this);
    if (svg_node->filter_ && svg_node->filter_->type == SERVAL_PAINT_IRI &&
        svg_node->filter_->content.iri[0] == '#') {
      SrSVGBox bounds{0.f, 0.f, 0.f, 0.f};
      bool has_bounds = false;
      if (auto path = svg_node->AsPath(canvas->PathFactory(), &context)) {
        bounds = path->GetBounds();
        has_bounds = serval_svg_valid_box(&bounds);

        // Expand bounds by stroke width
        float stroke_w = 0.f;
        if (svg_node->stroke_width_.has_value()) {
          stroke_w = convert_serval_length_to_float(
              &*svg_node->stroke_width_, &context, SR_SVG_LENGTH_TYPE_OTHER);
        } else if (svg_node->inherit_stroke_width_.has_value()) {
          stroke_w = convert_serval_length_to_float(
              &*svg_node->inherit_stroke_width_, &context,
              SR_SVG_LENGTH_TYPE_OTHER);
        }

        // Check if stroke is actually drawn
        const auto* stroke = svg_node->ResolvePaint(
            &SrSVGNode::stroke_, &SrSVGNode::inherit_stroke_paint_);
        const bool has_stroke = stroke && stroke->type != SERVAL_PAINT_NONE;

        if (has_stroke) {
          // Default stroke width is 1.0 if not specified but stroke is present?
          // Logic in Render usually handles defaults. Here we just want to be safe.
          if (stroke_w <= 0.f &&
              (!svg_node->stroke_width_.has_value() &&
               !svg_node->inherit_stroke_width_.has_value())) {
            stroke_w = 1.f;
          }

          if (stroke_w > 0.f) {
            float half_w = stroke_w * 0.5f;
            bounds.left -= half_w;
            bounds.top -= half_w;
            bounds.width += stroke_w;
            bounds.height += stroke_w;
            has_bounds = serval_svg_valid_box(&bounds);
          }
        }
      }

      SrSVGFilter* filter_node = nullptr;
      if (context.id_mapper) {
        IDMapper* nodes = static_cast<IDMapper*>(context.id_mapper);
        std::string id(svg_node->filter_->content.iri + 1);
        auto it = nodes->find(id);
        if (it != nodes->end()) {
          if (it->second && it->second->Tag() == SrSVGTag::kFilter) {
            filter_node = static_cast<SrSVGFilter*>(it->second);
          }
        }
      }

      if (filter_node) {
        if (filter_node->BuildFilterModel(bounds, has_bounds, context,
                                          &filter_model)) {
          if (filter_model.region.width <= 0.f ||
              filter_model.region.height <= 0.f) {
            filter_output_empty = true;
          } else if (serval_svg_valid_box(&filter_model.region) &&
                     canvas->SupportsFilterModel(filter_model) &&
                     filter_budget.Reserve(
                         *canvas, 5, 1 + 5 * filter_model.primitives.size()) &&
                     canvas->TryBeginFilterLayer(&filter_model.region,
                                                 filter_model)) {
            filter_layer_active = true;
            canvas->Save();
            clip_to_box(filter_model.region);
          }
          // Unsupported filter graphs fall back to rendering the source
          // element without the filter. Only an explicitly empty filter region
          // should suppress the source output.
        }
      }
    }
  }

  // Mask rendering via explicit source and mask-content phases. Backends can
  // map these phases to their own off-screen layer and DstIn primitives.
  bool masked = false;
  if (!filter_output_empty && IsSVGNode() && Tag() != SrSVGTag::kMask) {
    auto* svg_node = static_cast<SrSVGNode*>(this);
    SrSVGPaint* local_mask =
        svg_node->ResolvePaint(&SrSVGNode::mask_, &SrSVGNode::inherit_mask_);
    if (local_mask && local_mask->type == SERVAL_PAINT_IRI &&
        canvas->PathFactory()) {
      IDMapper* nodes = static_cast<IDMapper*>(context.id_mapper);
      if (nodes && local_mask->content.iri[0] == '#') {
        std::string id(local_mask->content.iri + 1);
        auto it = nodes->find(id);
        if (it != nodes->end() && it->second &&
            it->second->Tag() == SrSVGTag::kMask) {
          auto* mask_node = static_cast<SrSVGMask*>(it->second);
          parser::SrSVGMaskScope mask_scope(
              static_cast<parser::SrSVGTraversalState*>(
                  context.traversal_state),
              mask_node);
          if (mask_scope) {
            SrSVGBox bounds{0.f, 0.f, 0.f, 0.f};
            bool has_bounds = false;
            if (auto path = svg_node->AsPath(canvas->PathFactory(), &context)) {
              bounds = path->GetBounds();
              has_bounds = serval_svg_valid_box(&bounds);
            }

            SrSVGBox mask_region{0.f, 0.f, 0.f, 0.f};
            bool has_mask_region = false;
            bool has_empty_mask_region = false;
            const bool can_resolve_mask_region =
                has_bounds || mask_node->mask_units() ==
                                  SR_SVG_OBB_UNIT_TYPE_USER_SPACE_ON_USE;
            if (can_resolve_mask_region) {
              const SrSVGBox object_bounds =
                  has_bounds ? bounds : context.view_port;
              mask_region =
                  mask_node->ResolveMaskRegion(object_bounds, context);
              has_mask_region = serval_svg_valid_box(&mask_region);
              if (!has_mask_region) {
                has_empty_mask_region = true;
                const bool finite = std::isfinite(mask_region.left) &&
                                    std::isfinite(mask_region.top) &&
                                    std::isfinite(mask_region.width) &&
                                    std::isfinite(mask_region.height);
                masked = finite &&
                         (mask_region.width <= 0 || mask_region.height <= 0);
              }
            }

            parser::SrSVGOffscreenScope mask_budget(context);
            if (!has_empty_mask_region && mask_budget.Reserve(*canvas, 2) &&
                canvas->TryBeginMaskLayer(
                    has_mask_region ? &mask_region : nullptr,
                    mask_node->mask_is_luminance())) {
              if (has_mask_region) {
                canvas->Save();
                clip_to_box(mask_region);
                render_source();
                canvas->Restore();
              } else {
                render_source();
              }
              mask_scope.EnterContent();
              if (rendered && canvas->TryBeginMaskContentLayer()) {
                canvas->Save();
                if (has_mask_region) {
                  clip_to_box(mask_region);
                }
                if (has_bounds &&
                    mask_node->mask_content_units() ==
                        SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX) {
                  float xform[6] = {bounds.width,  0.f,         0.f,
                                    bounds.height, bounds.left, bounds.top};
                  canvas->Transform(xform);
                }
                // The marker opacity applies to the source, not the mask.
                const float* marker_opacity = context.marker_fallback_opacity;
                context.marker_fallback_opacity = nullptr;
                mask_node->RenderInternal(canvas, context, nullptr, 0,
                                          RenderMode::kReferencedMaskOrMarker);
                context.marker_fallback_opacity = marker_opacity;
                canvas->Restore();
                canvas->EndMaskContentLayer();
              }
              canvas->EndMaskLayer();
              masked = true;
            }
          }
        }
      }
    }
  }
  if (!masked && !filter_output_empty) {
    render_source();
  }
  if (filter_layer_active) {
    canvas->Restore();
    canvas->EndFilterLayer();
  }
  canvas->Restore();
  return rendered;
}

bool SrSVGNode::ParseAndSetAttribute(const char* name, const char* value) {
  if (!strcmp(value, "inherit") && IsInstanceProperty(name)) {
    const auto rule = AttributeRuleFor(Tag(), name);
    if (rule.inherited && rule.unset) {
      rule.unset(*this);
      return true;
    }
  }
  if (strcmp(name, "id") == 0) {
    id_ = value;
  } else if (strcmp(name, "visibility") == 0) {
    if (strcmp(value, "inherit") == 0)
      visible_.reset();
    else if (strcmp(value, "visible") == 0)
      visible_ = true;
    else if (strcmp(value, "hidden") == 0 || strcmp(value, "collapse") == 0)
      visible_ = false;
    else
      return false;
  } else if (strcmp(name, "display") == 0) {
    display_none_ = strcmp(value, "none") == 0;
  } else if (strcmp(name, "fill") == 0) {
    ReplacePaint(fill_, value);
  } else if (strcmp(name, "stroke") == 0) {
    ReplacePaint(stroke_, value);
  } else if (strcmp(name, "opacity") == 0) {
    return ParseOpacityAttribute(value, opacity_);
  } else if (strcmp(name, "stroke-width") == 0) {
    return ParseLengthAttribute(value, stroke_width_,
                                LengthRange::kNonNegative);
  } else if (strcmp(name, "stroke-dasharray") == 0) {
    return ParseStrokeDashArray(value);
  } else if (strcmp(name, "stroke-dashoffset") == 0) {
    return ParseLengthAttribute(value, stroke_dash_offset_);
  } else if (strcmp(name, "stroke-linecap") == 0) {
    if (strcmp(value, "butt") && strcmp(value, "round") &&
        strcmp(value, "square"))
      return false;
    stroke_cap_ = resolve_stroke_line_cap(value);
  } else if (strcmp(name, "stroke-linejoin") == 0) {
    if (strcmp(value, "miter") && strcmp(value, "round") &&
        strcmp(value, "bevel"))
      return false;
    stroke_join_ = resolve_stroke_line_join(value);
  } else if (strcmp(name, "stroke-miterlimit") == 0) {
    float limit;
    if (!ParseNumberAttribute(value, &limit) || limit < 1.f)
      return false;
    stroke_miter_limit_ = limit;
  } else if (strcmp(name, "fill-opacity") == 0) {
    return ParseOpacityAttribute(value, fill_opacity_);
  } else if (strcmp(name, "stroke-opacity") == 0) {
    return ParseOpacityAttribute(value, stroke_opacity_);
  } else if (strcmp(name, "vector-effect") == 0) {
    if (strcmp(value, "non-scaling-stroke") == 0) {
      vector_effect_ = SR_SVG_VECTOR_EFFECT_NON_SCALING_STROKE;
    } else {
      vector_effect_ = SR_SVG_VECTOR_EFFECT_NONE;
    }
  } else if (strcmp(name, "clip-path") == 0) {
    ReplacePaint(clip_path_, value);
  } else if (strcmp(name, "mask") == 0) {
    ReplacePaint(mask_, value);
  } else if (IsMarkerProperty(name)) {
    std::optional<std::string> reference;
    if (!SrSVGMarker::ParseReference(value, &reference)) {
      return false;
    }
    const std::string_view attribute = name;
    for (size_t i = 0; i < markers_.size(); ++i) {
      if (attribute == kMarkerShorthand || attribute == kMarkerLonghands[i]) {
        markers_[i] = reference;
      }
    }
  } else if (strcmp(name, "filter") == 0) {
    ReplacePaint(filter_, value);
  } else if (strcmp(name, "transform") == 0) {
    return TryParseTransform(value, transform_);
  } else if (strcmp(name, "transform-origin") == 0) {
    ParseTransformOrigin(value);
  } else if (strcmp(name, "transform-box") == 0) {
    ParseTransformBox(value);
  } else if (strcmp(name, "color") == 0) {
    // currentColor on color also takes the rendering parent's value.
    if (!strcmp(value, "currentColor")) {
      color_.reset();
    } else {
      color_ = make_serval_color(value);
    }
  } else if (strcmp(name, "xml:space") == 0) {
    if (strcmp(value, "preserve") == 0) {
      preserve_xml_space_ = true;
    } else if (strcmp(value, "default") == 0) {
      preserve_xml_space_ = false;
    }
  } else if (strcmp(name, "style") == 0) {
    ParseStyle(value);
  } else {
    return false;
  }
  return true;
}

void SrSVGNode::StoreAttribute(const char* name, const char* value) {
  if (name && value) {
    base_attributes_[name] = value;
    // A legacy reference is a fallback even when it was authored last.
    if (!strcmp(name, kXlinkHref)) {
      auto href = base_attributes_.find("href");
      if (href != base_attributes_.end())
        ParseAndSetAttribute("href", href->second.c_str());
    }
  }
}

void SrSVGNode::AddAnimation(SrSVGAnimation* animation) {
  if (animation && std::find(animations_.begin(), animations_.end(),
                             animation) == animations_.end()) {
    animations_.push_back(animation);
  }
}

void SrSVGNode::ApplyMarkerAnimation(const SrSVGAnimation& animation,
                                     std::string_view attribute, double seconds,
                                     const IDMapper* id_mapper) {
  for (size_t i = 0; i < markers_.size(); ++i) {
    if (attribute != kMarkerShorthand && attribute != kMarkerLonghands[i]) {
      continue;
    }
    // Each longhand keeps its parsed base when the shorthand animates.
    const std::string underlying = MarkerAnimationBase(markers_[i]);
    SrSVGAnimation::Effect effect;
    std::optional<std::string> reference;
    if (animation.Evaluate(seconds, id_mapper, underlying, &effect) &&
        effect.value != underlying &&
        SrSVGMarker::ParseReference(effect.value.c_str(), &reference)) {
      animated_attributes_.try_emplace("marker", markers_);
      markers_[i] = std::move(reference);
    }
  }
}

void SrSVGNode::ApplyAnimations(double seconds, const IDMapper* id_mapper) {
  if (Tag() == SrSVGTag::kPath)
    ApplyAnimationTracks(seconds, id_mapper, SamplePhase::kPath);
  ApplyAnimationTracks(seconds, id_mapper, SamplePhase::kProperties);
  if (Tag() == SrSVGTag::kPattern)
    ApplyAnimationTracks(seconds, id_mapper, SamplePhase::kPattern);
}

std::string SrSVGNode::CssColorValue(uint32_t argb) {
  char css[10];
  const uint32_t rgba = (argb << 8) | (argb >> 24);
  std::snprintf(css, sizeof(css), "#%08" PRIx32, rgba);
  return css;
}

const std::string* SrSVGNode::PresentationValue(const std::string& name) const {
  auto sampled = animated_attributes_.find(name);
  if (sampled != animated_attributes_.end()) {
    if (auto* text = std::get_if<std::string>(&sampled->second))
      return text;
  }
  auto base = base_attributes_.find(name);
  return base == base_attributes_.end() ? nullptr : &base->second;
}

std::string SrSVGNode::AnimationBaseValue(
    const std::string& name, const IDMapper* ids,
    std::optional<uint32_t> default_color,
    const parser::SrSVGTraversalState* instance) const {
  // A local declaration (including a computed host color) wins outright.
  // Only missing SVG properties consult the live document ancestry.
  const auto* value = PresentationValue(name);
  if (value && *value != "currentColor" && *value != "inherit")
    return *value;
  if (!value && name == "href")
    value = PresentationValue(kXlinkHref);
  if (!value && Tag() == SrSVGTag::kRadialGradient &&
      (name == "fx" || name == "fy"))
    return AnimationBaseValue(name == "fx" ? "cx" : "cy", ids, default_color,
                              instance);

  if (!value && ids && Tag() == SrSVGTag::kPattern && IsPatternValue(name)) {
    auto* pattern = static_cast<const SrSVGPattern*>(this);
    for (int depth = 1; pattern->has_href() && depth < parser::kSVGMaxDepth;
         ++depth) {
      auto target = ids->find(pattern->href());
      if (target == ids->end() || !target->second ||
          target->second->Tag() != SrSVGTag::kPattern)
        break;
      pattern = static_cast<const SrSVGPattern*>(target->second);
      value = pattern->PresentationValue(name);
      if (value)
        break;
    }
  }

  const auto rule = AttributeRuleFor(Tag(), name);
  if (rule.inherited) {
    size_t depth = instance ? instance->use_depth : 0;
    for (auto* node = this; node;) {
      if (node != this)
        value = node->PresentationValue(name);
      if (value && *value != "inherit" &&
          !(name == "color" && *value == "currentColor"))
        break;
      value = nullptr;
      // Cross the matching instance boundary once, even in nested uses.
      if (depth && ids &&
          node->Id() == instance->active_uses[depth - 1]->href()) {
        auto target = ids->find(node->Id());
        if (target != ids->end() && target->second == node) {
          node = instance->active_uses[--depth];
          continue;
        }
      }
      node = node->InheritanceParent();
    }
  }
  if (value) {
    if ((name == "fill" || name == "stroke") && *value == "currentColor")
      return AnimationBaseValue("color", ids, default_color, instance);
    return *value;
  }
  if (name == "color" && default_color)
    return CssColorValue(*default_color);
  return rule.initial ? rule.initial : "";
}

bool SrSVGNode::NeedsLengthContext(const std::string& name) const {
  if (Tag() == SrSVGTag::kRect && (name == "rx" || name == "ry"))
    return !base_attributes_.count(name) &&
           base_attributes_.count(name == "rx" ? "ry" : "rx");
  if ((Tag() == SrSVGTag::kText || Tag() == SrSVGTag::kTSpan) &&
      name == "font-size")
    return true;
  switch (Tag()) {
    case SrSVGTag::kFeBlend:
    case SrSVGTag::kFeColorMatrix:
    case SrSVGTag::kFeComposite:
    case SrSVGTag::kFeFlood:
    case SrSVGTag::kFeGaussianBlur:
    case SrSVGTag::kFeOffset:
      return (name == "x" || name == "y" || name == "width" ||
              name == "height") &&
             !base_attributes_.count(name);
    default:
      return false;
  }
}

float SrSVGNode::SampleLength(const std::string& name, float initial,
                              const SrSVGRenderContext& context,
                              SrSVGLengthType axis) const {
  if (animated_attributes_.empty())
    return initial;
  auto it = animated_attributes_.find(name);
  if (it == animated_attributes_.end())
    return initial;
  auto* deferred = std::get_if<DeferredLength>(&it->second);
  if (!deferred)
    return initial;
  const auto* ids = static_cast<const IDMapper*>(context.id_mapper);
  const SrSVGAnimationContext sample{nullptr, &context, axis};
  const bool signed_length = name == "x" || name == "y";
  float value = initial;
  for (auto* track : animations_) {
    if (track->TargetAttributeName() != name)
      continue;
    SrSVGAnimation::Effect effect;
    if (!track->Evaluate(deferred->seconds, ids, std::to_string(value), &effect,
                         sample))
      continue;
    SrSVGLength length;
    float resolved;
    if (!parse_serval_length(effect.value.c_str(), &length) ||
        !resolve_serval_length(&length, &context, axis, &resolved))
      continue;
    if (effect.additive)
      resolved += value;
    if (std::isfinite(resolved) && (signed_length || resolved >= 0.f))
      value = resolved;
  }
  return value;
}

void SrSVGNode::ApplyAnimationTracks(
    double seconds, const IDMapper* id_mapper, SamplePhase phase,
    std::optional<uint32_t> default_color,
    const parser::SrSVGTraversalState* instance,
    const SrSVGRenderContext* lengths) {
  std::unordered_map<std::string, std::string> presentation_values;
  SrSVGAnimationContext sample;
  auto apply = [&](SrSVGAnimation* animation,
                   const std::string& target_attribute) {
    if (target_attribute.empty())
      return;
    if (phase == SamplePhase::kInstance) {
      if (!IsInstanceProperty(target_attribute) ||
          !animated_attributes_.count(target_attribute))
        return;
    } else if ((Tag() == SrSVGTag::kPath && target_attribute == "d") !=
                   (phase == SamplePhase::kPath) ||
               (Tag() == SrSVGTag::kPattern &&
                IsPatternValue(target_attribute)) !=
                   (phase == SamplePhase::kPattern)) {
      return;
    }
    // A legacy reference can only animate the fallback when no href wins.
    if (target_attribute == kXlinkHref &&
        (base_attributes_.count("href") || animated_attributes_.count("href")))
      return;
    if (IsMarkerProperty(target_attribute)) {
      ApplyMarkerAnimation(*animation, target_attribute, seconds, id_mapper);
      return;
    }
    if (NeedsLengthContext(target_attribute)) {
      animated_attributes_[target_attribute] = DeferredLength{seconds};
      return;
    }
    sample.axis = GeometryAxis(Tag(), target_attribute);
    sample.lengths =
        sample.axis == SR_SVG_LENGTH_TYPE_NUMERIC ? nullptr : lengths;
    if (Tag() == SrSVGTag::kLinearGradient) {
      sample.fraction =
          (target_attribute == "x1" || target_attribute == "x2" ||
           target_attribute == "y1" || target_attribute == "y2") &&
          static_cast<const SrSVGLinearGradient*>(this)->gradient_units() ==
              SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX;
    } else if (Tag() == SrSVGTag::kRadialGradient) {
      sample.fraction =
          (target_attribute == "cx" || target_attribute == "cy" ||
           target_attribute == "fx" || target_attribute == "fy" ||
           target_attribute == "r") &&
          static_cast<const SrSVGRadialGradient*>(this)->gradient_units() ==
              SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX;
    }
    auto presentation_it = presentation_values.find(target_attribute);
    if (presentation_it == presentation_values.end()) {
      presentation_it =
          presentation_values
              .emplace(target_attribute,
                       AnimationBaseValue(target_attribute, id_mapper,
                                          default_color, instance))
              .first;
    }

    auto& presentation = presentation_it->second;
    SrSVGAnimation::Effect effect;
    if (!animation->Evaluate(seconds, id_mapper, presentation, &effect,
                             sample) ||
        effect.attribute != target_attribute)
      return;
    std::string value = std::move(effect.value);
    if (effect.additive && !presentation.empty()) {
      if (effect.transform) {
        value = presentation + " " + value;
      } else {
        auto added = sample.AddScalars(presentation, value);
        if (!added.empty())
          value = std::move(added);
      }
    }
    if ((effect.path_data && effect.attribute == "d" &&
         SetAnimatedPathData(effect.path_data)) ||
        ParseAndSetAttribute(effect.attribute.c_str(), value.c_str())) {
      if (phase == SamplePhase::kPath)
        sample.path = effect.path_data;
      presentation = value;
      // The authored map stays intact. Keep the sampled value available for
      // descendants until this frame is restored.
      animated_attributes_[effect.attribute] = std::move(value);
    }
  };
  // Keep competing tracks in document order. Only radial gradients need
  // three passes, since units affect the center and the center sets the focus.
  const bool radial = Tag() == SrSVGTag::kRadialGradient;
  auto order = [radial](std::string_view name) {
    if (name == "color" || name == "gradientUnits")
      return 0;
    if (radial && (name == "cx" || name == "cy"))
      return 1;
    return radial ? 2 : 1;
  };
  const bool ordered = animations_.size() > 1 && phase != SamplePhase::kPath;
  const int last = ordered ? (radial ? 2 : 1) : 0;
  for (int pass = 0; pass <= last; ++pass) {
    for (auto* track : animations_) {
      const auto name = track->TargetAttributeName();
      if (!ordered || order(name) == pass)
        apply(track, name);
    }
  }
}

void SrSVGNode::RestoreAnimatedAttributes() {
  for (auto& [name, saved] : animated_attributes_) {
    if (std::holds_alternative<DeferredLength>(saved))
      continue;
    if (auto* markers = std::get_if<MarkerReferences>(&saved)) {
      markers_ = std::move(*markers);
    } else {
      auto base = base_attributes_.find(name);
      if (name == kXlinkHref || name == "href" ||
          base == base_attributes_.end() ||
          !ParseAndSetAttribute(name.c_str(), base->second.c_str()))
        ClearAnimatedAttribute(name);
    }
  }
  animated_attributes_.clear();
}

void SrSVGNode::ClearAnimatedAttribute(const std::string& name) {
  if (name == "href" || name == kXlinkHref) {
    // Both names write the same field. Ignore any still-sampled reference.
    auto href = base_attributes_.find("href");
    if (href == base_attributes_.end())
      href = base_attributes_.find(kXlinkHref);
    ParseAndSetAttribute(
        "href", href == base_attributes_.end() ? "" : href->second.c_str());
  } else if (IsMarkerProperty(name)) {
    // Removing a shorthand leaves independently authored longhands in force.
    for (size_t i = 0; i < markers_.size(); ++i) {
      if (name != kMarkerShorthand && name != kMarkerLonghands[i])
        continue;
      markers_[i].reset();
      auto fallback = base_attributes_.find(
          name == kMarkerShorthand ? kMarkerLonghands[i].data() : "marker");
      if (fallback != base_attributes_.end())
        SrSVGMarker::ParseReference(fallback->second.c_str(), &markers_[i]);
    }
  } else if (name == "transform-origin") {
    has_transform_origin_ = false;
    transform_origin_x_length_ = SrSVGLength{0.f, SR_SVG_UNITS_NUMBER};
    transform_origin_y_length_ = SrSVGLength{0.f, SR_SVG_UNITS_NUMBER};
    transform_origin_x_ = 0.f;
    transform_origin_y_ = 0.f;
  } else {
    const auto rule = AttributeRuleFor(Tag(), name);
    if (rule.unset)
      rule.unset(*this);
    else if (rule.initial)
      ParseAndSetAttribute(name.c_str(), rule.initial);
  }
}

bool SrSVGNode::IsVisible() const {
  for (auto* node = this; node; node = node->InheritanceParent()) {
    if (node->visible_)
      return *node->visible_;
    if (node->inherit_visible_)
      return *node->inherit_visible_;
  }
  return true;
}

std::unique_ptr<canvas::Path> SrSVGNode::ChildPath(
    SrSVGNodeBase* child, canvas::PathFactory* factory,
    SrSVGRenderContext* context) const {
  if (!child || !child->IsSVGNode())
    return nullptr;
  auto* node = static_cast<SrSVGNode*>(child);
  if (node->display_none_)
    return nullptr;
  auto* state =
      static_cast<parser::SrSVGTraversalState*>(context->traversal_state);
  if (Tag() != SrSVGTag::kClipPath &&
      (!state || !state->clip_visibility.has_value()))
    return child->AsPath(factory, context);

  // A hidden group or use instance can still have visible descendants.
  const bool inherited =
      Tag() == SrSVGTag::kClipPath ? IsVisible() : *state->clip_visibility;
  const bool visible = node->visible_.value_or(inherited);
  if (!visible && !node->AsContainer() && node->Tag() != SrSVGTag::kUse)
    return nullptr;
  if (!state)
    return child->AsPath(factory, context);
  const auto previous = state->clip_visibility;
  state->clip_visibility = visible;
  auto path = child->AsPath(factory, context);
  state->clip_visibility = previous;
  return path;
}

SrSVGPaint* SrSVGNode::ResolvePaint(SrSVGPaint* SrSVGNode::*local,
                                    SrSVGPaint* SrSVGNode::*inherited) const {
  for (auto* node = this; node; node = node->InheritanceParent()) {
    if (auto* paint = node->*local)
      return paint;
    // ScopedInheritance already resolved the rendering parent. Even a null
    // result is final, especially at a <use> instance boundary.
    if (node->scoped_paints_ || node->*inherited)
      return node->*inherited;
  }
  return nullptr;
}

SrSVGNode::~SrSVGNode() {
  release_serval_paint(fill_);
  release_serval_paint(stroke_);
  release_serval_paint(clip_path_);
  release_serval_paint(mask_);
  release_serval_paint(filter_);
}

SrSVGNodeBase* SrSVGNode::ResolvePaintServer(
    const SrSVGPaint* paint, const SrSVGRenderContext& context) {
  if (!paint || paint->type != SERVAL_PAINT_IRI || !paint->content.iri ||
      paint->content.iri[0] != '#' || !context.id_mapper)
    return nullptr;
  const auto* nodes = static_cast<const IDMapper*>(context.id_mapper);
  auto it = nodes->find(paint->content.iri + 1);
  if (it == nodes->end() || !it->second || !it->second->IsSVGNode())
    return nullptr;
  auto* node = static_cast<SrSVGNode*>(it->second);
  if (node->display_none_)
    return nullptr;
  switch (node->Tag()) {
    case SrSVGTag::kLinearGradient:
    case SrSVGTag::kRadialGradient:
    case SrSVGTag::kPattern:
      return node;
    default:
      return nullptr;
  }
}

bool SrSVGNode::OnPrepareToRender(canvas::SrCanvas* canvas,
                                  SrSVGRenderContext& context) const {
  SrSVGPaint* local_clip_path =
      ResolvePaint(&SrSVGNode::clip_path_, &SrSVGNode::inherit_clip_path_);
  if (local_clip_path && local_clip_path->type == SERVAL_PAINT_IRI &&
      local_clip_path->content.iri && local_clip_path->content.iri[0] == '#') {
    auto* nodes = static_cast<IDMapper*>(context.id_mapper);
    if (nodes) {
      auto it = nodes->find(local_clip_path->content.iri + 1);
      if (it != nodes->end() && it->second &&
          it->second->Tag() == SrSVGTag::kClipPath) {
        auto* clip = static_cast<SrSVGClipPath*>(it->second);
        auto path = clip->AsPath(canvas->PathFactory(), &context);
        if (path && clip->clip_path_units() ==
                        SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX) {
          if (auto node_path = AsPath(canvas->PathFactory(), &context)) {
            const SrSVGBox box = node_path->GetBounds();
            if (std::isfinite(box.left) && std::isfinite(box.top) &&
                std::isfinite(box.width) && std::isfinite(box.height)) {
              const float xform[6] = {box.width,  0.f,      0.f,
                                      box.height, box.left, box.top};
              path = path->CreateTransformCopy(xform);
            }
          }
        }
        if (path)
          canvas->ClipPath(path.get(), clip->clip_rule());
      }
    }
  }

  for (auto* paint :
       {ResolvePaint(&SrSVGNode::fill_, &SrSVGNode::inherit_fill_paint_),
        ResolvePaint(&SrSVGNode::stroke_, &SrSVGNode::inherit_stroke_paint_)}) {
    if (auto* server = ResolvePaintServer(paint, context))
      server->Render(canvas, context);
  }
  return false;
}

bool SrSVGNode::TryParseTransform(const char* str, float* xform) {
  return str && SrSVGParseTransform(str, strlen(str), xform, nullptr);
}

void SrSVGNode::ParseTransform(const char* str, float* xform) {
  if (!TryParseTransform(str, xform))
    xform_identity(xform);
}

namespace {
int ParseTransformFunction(float* out, const char* str, const char* name) {
  if (!str || !out || strncmp(str, name, strlen(name)))
    return 0;
  SrSVGParseCursor cursor = SrSVGCursor(str, strlen(str));
  float result[6];
  if (!SrSVGParseTransformFunction(&cursor, result, nullptr) ||
      cursor.pos - str >= INT_MAX)
    return 0;
  memcpy(out, result, sizeof(result));
  return (int)(cursor.pos - str);
}
}  // namespace

int SrSVGNode::ParseMatrix(float* out, const char* str) {
  return ParseTransformFunction(out, str, "matrix");
}

int SrSVGNode::ParseTranslate(float* out, const char* str) {
  return ParseTransformFunction(out, str, "translate");
}

int SrSVGNode::ParseScale(float* out, const char* str) {
  return ParseTransformFunction(out, str, "scale");
}

int SrSVGNode::ParseRotate(float* out, const char* str) {
  return ParseTransformFunction(out, str, "rotate");
}

int SrSVGNode::ParseSkewX(float* out, const char* str) {
  return ParseTransformFunction(out, str, "skewX");
}

int SrSVGNode::ParseSkewY(float* out, const char* str) {
  return ParseTransformFunction(out, str, "skewY");
}

int SrSVGNode::ParseTransformArgs(const char* str, float* args,
                                  int max_args_number, int* arg_index) {
  if (!str || !arg_index || max_args_number < 0)
    return 0;
  SrSVGParseCursor cursor = SrSVGCursor(str, strlen(str));
  size_t count = 0;
  *arg_index = 0;
  if (!SrSVGParseTransformArgs(&cursor, args, (size_t)max_args_number, &count,
                               nullptr) ||
      cursor.pos - str >= INT_MAX)
    return 0;
  *arg_index = (int)count;
  return (int)(cursor.pos - str);
}

bool SrSVGNode::ParseStrokeDashArray(const char* value) {
  if (!serval_svg_valid_dash_array(value))
    return false;
  std::vector<float> dashes;
  auto cursor = SrSVGCursor(value, strlen(value));
  SrSVGCursorSpaces(&cursor);
  if (!SrSVGCursorMatch(&cursor, "none")) {
    while (!SrSVGCursorEnd(&cursor)) {
      float entry;
      if (!SrSVGParseCoordinate(&cursor, &entry, nullptr))
        return false;
      dashes.push_back(entry);
      SrSVGCursorSeparator(&cursor);
    }
  }
  stroke_dash_array_ = std::move(dashes);
  has_stroke_dash_array_ = true;
  return true;
}

void SrSVGNode::ParseTransformOrigin(const char* value) {
  if (!value) {
    return;
  }
  const auto tokens = SplitCssTokens(Trim(value));
  if (tokens.empty()) {
    return;
  }

  SrSVGLength x = MakePercentage(50.f);
  SrSVGLength y = MakePercentage(50.f);
  if (tokens.size() == 1) {
    const std::string& token = tokens[0];
    if (IsVerticalOriginKeyword(token)) {
      y = OriginKeywordToLength(token);
    } else if (token == "center") {
      x = MakePercentage(50.f);
      y = MakePercentage(50.f);
    } else {
      x = OriginTokenToLength(token);
    }
  } else {
    const std::string& first = tokens[0];
    const std::string& second = tokens[1];
    if (IsHorizontalOriginKeyword(first)) {
      x = OriginKeywordToLength(first);
      y = OriginTokenToLength(second);
    } else if (IsVerticalOriginKeyword(first)) {
      x = OriginTokenToLength(second);
      y = OriginKeywordToLength(first);
    } else if (IsHorizontalOriginKeyword(second)) {
      x = OriginKeywordToLength(second);
      y = OriginTokenToLength(first);
    } else if (IsVerticalOriginKeyword(second)) {
      x = OriginTokenToLength(first);
      y = OriginKeywordToLength(second);
    } else {
      x = OriginTokenToLength(first);
      y = OriginTokenToLength(second);
    }
  }
  transform_origin_x_length_ = x;
  transform_origin_y_length_ = y;
  transform_origin_x_ = x.value;
  transform_origin_y_ = y.value;
  has_transform_origin_ = true;
}

void SrSVGNode::ParseTransformBox(const char* value) {
  if (!value) {
    return;
  }
  const std::string token = Trim(value);
  if (token == "fill-box" || token == "content-box") {
    transform_box_ = SrSVGTransformBox::kFillBox;
  } else if (token == "stroke-box" || token == "border-box") {
    transform_box_ = SrSVGTransformBox::kStrokeBox;
  } else if (token == "view-box") {
    transform_box_ = SrSVGTransformBox::kViewBox;
  }
}

bool SrSVGNode::ResolveTransformOrigin(
    float* x, float* y, const SrSVGRenderContext& context,
    canvas::PathFactory* path_factory) const {
  if (!has_transform_origin_ || !x || !y) {
    return false;
  }

  SrSVGBox reference_box = context.view_box;
  if (reference_box.width == 0.f || reference_box.height == 0.f) {
    reference_box = context.view_port;
  }

  if (path_factory && transform_box_ != SrSVGTransformBox::kViewBox) {
    SrSVGRenderContext mutable_context = context;
    auto path = AsPath(path_factory, &mutable_context, false);
    if (path) {
      if (transform_box_ == SrSVGTransformBox::kStrokeBox) {
        float stroke_width = 0.f;
        if (stroke_width_) {
          stroke_width = convert_serval_length_to_float(
              &(*stroke_width_), &mutable_context, SR_SVG_LENGTH_TYPE_OTHER);
        } else if (inherit_stroke_width_) {
          stroke_width = convert_serval_length_to_float(
              &(*inherit_stroke_width_), &mutable_context,
              SR_SVG_LENGTH_TYPE_OTHER);
        }
        if (stroke_width > 0.f) {
          const auto stroke = ResolveStrokeStyle();
          auto stroke_path = path_factory->CreateStrokePath(
              path.get(), stroke_width, stroke.cap, stroke.join,
              stroke.miter_limit);
          if (stroke_path) {
            path = std::move(stroke_path);
          }
        }
      }
      const SrSVGBox bounds = path->GetBounds();
      if (bounds.width > 0.f || bounds.height > 0.f) {
        reference_box = bounds;
      }
    }
  }

  *x = reference_box.left + ResolveOriginLength(transform_origin_x_length_,
                                                context, reference_box,
                                                SR_SVG_LENGTH_TYPE_HORIZONTAL);
  *y = reference_box.top + ResolveOriginLength(transform_origin_y_length_,
                                               context, reference_box,
                                               SR_SVG_LENGTH_TYPE_VERTICAL);
  return true;
}

void SrSVGNode::ResolvedTransform(float (&xform)[6],
                                  const SrSVGRenderContext& context,
                                  canvas::PathFactory* path_factory) const {
  std::memcpy(xform, transform_, sizeof(float) * 6);
  float origin_x = 0.f;
  float origin_y = 0.f;
  if (!ResolveTransformOrigin(&origin_x, &origin_y, context, path_factory)) {
    return;
  }

  float centered[6];
  xform_identity(centered);
  xform_pre_translate(centered, origin_x, origin_y);
  xform_multiply(centered, xform);
  xform_pre_translate(centered, -origin_x, -origin_y);
  if (std::all_of(std::begin(centered), std::end(centered),
                  [](float value) { return std::isfinite(value); }))
    std::memcpy(xform, centered, sizeof(centered));
}

static int IsSpace(char c) {
  if (c == 0)
    return 0;
  return strchr(" \t\n\v\f\r", c) != 0;
}

// The legacy color parser substitutes gray on failure. Invalid CSS and live
// keyframes must instead leave the preceding declaration and SMIL base intact.
bool SrSVGNodeBase::IsValidPaintDeclaration(std::string_view name,
                                            const std::string& value) {
  if (name == "fill" || name == "stroke") {
    if (value == "none" || value == "context-fill" || value == "context-stroke")
      return true;
    if (value.rfind("url(", 0) == 0)
      return value.back() == ')' &&
             value.find_first_not_of(" \t\r\n", 4) < value.size() - 1;
  } else if (name != "color" && name != "stop-color" && name != "flood-color") {
    return true;
  }
  uint32_t color;
  return value == "inherit" || value == "currentColor" ||
         parse_svg_color(value.c_str(), &color);
}

bool SrSVGNodeBase::ParseNameValue(const char* start, const char* end) {
  const auto* colon = std::find(start, end, ':');
  if (colon == end)
    return false;
  auto* name_end = colon;
  while (name_end > start && IsSpace(name_end[-1]))
    --name_end;
  auto* val = colon + 1;
  while (val < end && IsSpace(*val))
    ++val;
  if (name_end == start || val == end)
    return false;
  std::string name(start, name_end);
  std::string value(val, end);
  if (!IsValidPaintDeclaration(name, value))
    return false;
  // Inline declarations cannot change identity or invoke this parser again.
  if (name == "style" || name == "id" ||
      !ParseAndSetAttribute(name.c_str(), value.c_str()))
    return false;
  // The root applies its CSS transform separately from its SVG transform.
  if (Tag() != SrSVGTag::kSvg || name != "transform")
    StoreAttribute(name.c_str(), value.c_str());
  return true;
}

void SrSVGNodeBase::ParseStyle(const char* str) {
  const char* start;
  const char* end;
  while (*str) {
    // Left Trim
    while (*str && IsSpace(*str))
      ++str;
    start = str;
    int parenthesis_depth = 0;
    int quote_status = 0;  // 0: no quote, 1: single quote, 2: double quote
    while (*str) {
      if (*str == ';' && parenthesis_depth == 0 && quote_status == 0) {
        break;
      }
      if (*str == '(') {
        parenthesis_depth++;
      } else if (*str == ')') {
        if (parenthesis_depth > 0)
          parenthesis_depth--;
      } else if (*str == '\'') {
        if (quote_status == 0)
          quote_status = 1;
        else if (quote_status == 1)
          quote_status = 0;
      } else if (*str == '"') {
        if (quote_status == 0)
          quote_status = 2;
        else if (quote_status == 2)
          quote_status = 0;
      }
      ++str;
    }
    end = str;

    // Right Trim
    while (end > start && IsSpace(end[-1]))
      --end;
    if (start != end)
      ParseNameValue(start, end);
    if (*str)
      ++str;
  }
}

const char* SrSVGNode::ParseNumber(const char* s, char* token, const int size) {
  if (!s || !token || size <= 0)
    return s;
  token[0] = '\0';
  SrSVGParseCursor cursor = {s, s, nullptr};
  float value;
  if (!SrSVGParseCoordinate(&cursor, &value, nullptr) || cursor.pos - s >= size)
    return s;
  const size_t length = (size_t)(cursor.pos - s);
  memcpy(token, s, length);
  token[length] = '\0';
  return cursor.pos;
}

double SrSVGNode::Atof(const char* s) {
  if (!s)
    return 0.0;
  SrSVGSkipSpaces(&s);
  double value;
  if (!SrSVGParseNumber(&s, &value) || fabs(value) > FLT_MAX)
    return 0.0;
  SrSVGSkipSpaces(&s);
  return *s ? 0.0 : value;
}

}  // namespace element
}  // namespace svg
}  // namespace serval
