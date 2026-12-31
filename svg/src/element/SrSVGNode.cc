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
#include <cinttypes>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#include "utils/SrSVGInlineStyle.h"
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
#include "element/SrSVGSVG.h"
#include "element/SrSVGText.h"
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

// Keep the previous valid layer if composing two finite transforms overflows.
bool PrependTransform(float* transform, const float* before) {
  float result[6];
  std::copy_n(transform, 6, result);
  xform_pre_multiply(result, before);
  for (float component : result)
    if (!std::isfinite(component))
      return false;
  std::copy_n(result, 6, transform);
  return true;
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

constexpr uint64_t Tags(std::initializer_list<SrSVGTag> tags) {
  static_assert(static_cast<unsigned>(SrSVGTag::kUse) < 64);
  uint64_t result = 0;
  for (auto tag : tags)
    result |= uint64_t{1} << static_cast<unsigned>(tag);
  return result;
}

constexpr auto kPrimitives =
    Tags({SrSVGTag::kFeBlend, SrSVGTag::kFeColorMatrix, SrSVGTag::kFeComposite,
          SrSVGTag::kFeFlood, SrSVGTag::kFeGaussianBlur, SrSVGTag::kFeOffset});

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

constexpr float kBolder = -1, kLighter = -2;

// A paint server may be followed by a fallback color or "none". Keep the
// declaration intact so a live change of the referenced id can switch paints.
static const char* PaintServerSuffix(const char* value) {
  if (strncmp(value, "url(", 4))
    return nullptr;
  const char* iri = value + 4;
  SrSVGSkipSpaces(&iri);
  const char* end = strchr(iri, ')');
  if (!end || end == iri)
    return nullptr;
  ++end;
  SrSVGSkipSpaces(&end);
  return end;
}

// Only CSS keywords and colors are folded. A paint server's id is XML data.
std::string NormalizeCssPaint(std::string_view raw) {
  auto color = [](std::string_view token) {
    auto lower = LowerAscii(token);
    return lower == "currentcolor" ? std::string("currentColor") : lower;
  };
  if (LowerAscii(raw.substr(0, 4)) != "url(")
    return color(raw);
  std::string result("url(");
  result.append(raw.substr(4));
  if (auto* tail = PaintServerSuffix(result.c_str()); tail && *tail)
    result.replace(tail - result.c_str(), std::string::npos, color(tail));
  return result;
}

constexpr char kIdentityTransform[] = "matrix(1 0 0 1 0 0)";

// Several legacy XML setters deliberately fall back on unknown keywords.
// Check the domain before a live edit or track can replace a working value.
bool ValidDiscreteValue(std::string_view name, const char* value) {
  const std::string_view token(value);
  auto one_of = [token](std::initializer_list<std::string_view> choices) {
    return std::find(choices.begin(), choices.end(), token) != choices.end();
  };
  if (name == "vector-effect")
    return one_of({"none", "non-scaling-stroke"});
  if (name == "mask-type")
    return one_of({"alpha", "luminance"});
  if (name == "spreadMethod")
    return one_of({"pad", "reflect", "repeat"});
  if (name == "overflow")
    return one_of({"visible", "hidden", "scroll", "auto", "clip"});
  if (name == "type")
    return one_of({"matrix", "saturate", "hueRotate", "luminanceToAlpha"});
  if (name == "operator")
    return one_of(
        {"over", "in", "out", "atop", "xor", "arithmetic", "lighter"});
  if (name == "mode")
    return one_of({"normal", "multiply", "screen", "darken", "lighten",
                   "overlay", "color-dodge", "color-burn", "hard-light",
                   "soft-light", "difference", "exclusion", "hue", "saturation",
                   "color", "luminosity"});
  if (name == "filter" || name == "clip-path" || name == "mask") {
    const auto* suffix = PaintServerSuffix(value);
    return one_of({"none", "inherit"}) || (suffix && !*suffix);
  }
  if (name == "transform-origin") {
    const auto tokens = SplitCssTokens(value);
    if (tokens.empty() || tokens.size() > 2)
      return false;
    bool horizontal = false, vertical = false;
    for (const auto& part : tokens) {
      SrSVGLength length;
      if (IsHorizontalOriginKeyword(part)) {
        if (std::exchange(horizontal, true))
          return false;
      } else if (IsVerticalOriginKeyword(part)) {
        if (std::exchange(vertical, true))
          return false;
      } else if (part != "center" &&
                 !parse_serval_length(part.c_str(), &length)) {
        return false;
      }
    }
    return true;
  }
  return false;
}

enum class ValueKind {
  kString,
  kDiscrete,
  kPaint,
  kUnits,
  kLength,
  kNonNegativeLength,
  kFraction,
  kNumber,
  kFillRule,
  kTextAnchor,
  kAspectRatio,
  kDeviation,
  kColorMatrix,
  kMarker,
  kMarkerUnits,
  kMiterLimit,
  kPath,
  kPoints,
  kViewBox,
  kTransform,
  kDashArray,
  kPresentation
};
enum class FieldAction { kSave, kUnset };
// CSS membership and normalization are properties of the attribute rule.
// XML-only attributes must opt in explicitly; URL ids and font names keep case.
enum class CssValue { kXmlOnly, kRaw, kKeyword, kPaint };

}  // namespace

// The same field supplies the animated base, explicit inheritance and
// removal. Capture it only on the first contributing track in a frame.
struct SrSVGNode::AttributeRule {
  const char* initial = nullptr;
  bool inherited = false;
  void (*field)(SrSVGNode&, FieldAction) = nullptr;
  ValueKind kind = ValueKind::kString;
  SrSVGLengthType axis = SR_SVG_LENGTH_TYPE_NUMERIC;
  CssValue css = CssValue::kXmlOnly;

  template <auto Member>
  static void Optional(SrSVGNode& node, FieldAction action) {
    if (action == FieldAction::kSave)
      node.SaveField(node.*Member);
    else
      (node.*Member).reset();
  }

  template <SrSVGPaint* SrSVGNode::*Member>
  static void Paint(SrSVGNode& node, FieldAction action) {
    auto& paint = node.*Member;
    if (action == FieldAction::kSave)
      node.sampling_->original
          .emplace<SavedResource<SrSVGPaint, release_serval_paint>>(paint);
    else
      release_serval_paint(std::exchange(paint, nullptr));
  }

  static void Dashes(SrSVGNode& node, FieldAction action) {
    if (action == FieldAction::kSave) {
      node.sampling_->original =
          SavedDashes{&node, node.has_stroke_dash_array_,
                      std::move(node.stroke_dash_array_)};
    } else {
      node.stroke_dash_array_.clear();
      node.has_stroke_dash_array_ = false;
    }
  }
};

SrSVGNode::AttributeRule SrSVGNode::AttributeRuleFor(
    std::optional<SrSVGTag> target, std::string_view name) {
  using Tag = SrSVGTag;
  using Kind = ValueKind;
  using Css = CssValue;
  constexpr auto length = Kind::kLength;
  constexpr auto size = Kind::kNonNegativeLength;
  constexpr auto horizontal = SR_SVG_LENGTH_TYPE_HORIZONTAL;
  constexpr auto numeric = SR_SVG_LENGTH_TYPE_NUMERIC;
  constexpr auto vertical = SR_SVG_LENGTH_TYPE_VERTICAL;
  constexpr auto diagonal = SR_SVG_LENGTH_TYPE_OTHER;
  constexpr auto box = Tags({Tag::kRect, Tag::kImage, Tag::kUse});
  constexpr auto center = Tags({Tag::kCircle, Tag::kEllipse});
  constexpr auto shapes =
      center | Tags({Tag::kRect, Tag::kLine, Tag::kImage, Tag::kPath,
                     Tag::kPolygon, Tag::kPolyline});
  constexpr auto gradients = Tags({Tag::kLinearGradient, Tag::kRadialGradient});
  constexpr auto region = Tags({Tag::kMask, Tag::kFilter});
  constexpr auto tile = Tags({Tag::kPattern});
  constexpr auto references = Tags({Tag::kUse, Tag::kImage, Tag::kPattern});
  constexpr auto stop = Tags({Tag::kStop});
  constexpr auto marker = Tags({Tag::kMarker});

  // Keep applicability, initial value, CSS admission and validation together.
  // An absent target means the host is still assembling the declarations.
  // An empty initial value represents a property with no local default.
  static constexpr struct {
    std::string_view name;
    uint64_t targets;
    const char* initial;
    ValueKind kind = Kind::kString;
    SrSVGLengthType axis = SR_SVG_LENGTH_TYPE_NUMERIC;
    CssValue css = Css::kXmlOnly;
  } properties[] = {
      {"x", box | Tags({Tag::kText}) | tile | kPrimitives, "0", length,
       horizontal, Css::kRaw},
      {"y", box | Tags({Tag::kText}) | tile | kPrimitives, "0", length,
       vertical, Css::kRaw},
      {"width", box | Tags({Tag::kSvg}) | tile | kPrimitives, "0", size,
       horizontal, Css::kRaw},
      {"height", box | Tags({Tag::kSvg}) | tile | kPrimitives, "0", size,
       vertical, Css::kRaw},
      {"cx", center, "0", length, horizontal, Css::kRaw},
      {"cy", center, "0", length, vertical, Css::kRaw},
      {"r", Tags({Tag::kCircle}), "0", size, diagonal, Css::kRaw},
      {"rx", Tags({Tag::kEllipse, Tag::kRect}), "0", size, horizontal,
       Css::kRaw},
      {"ry", Tags({Tag::kEllipse, Tag::kRect}), "0", size, vertical, Css::kRaw},
      {"x1", Tags({Tag::kLine}), "0", length, horizontal},
      {"x2", Tags({Tag::kLine}), "0", length, horizontal},
      {"y1", Tags({Tag::kLine}), "0", length, vertical},
      {"y2", Tags({Tag::kLine}), "0", length, vertical},
      {"d", Tags({Tag::kPath}), "", Kind::kPath},
      {"points", Tags({Tag::kPolygon, Tag::kPolyline}), "", Kind::kPoints},
      {"fill-rule", shapes, "nonzero", Kind::kFillRule, numeric, Css::kKeyword},
      {"text-anchor", Tags({Tag::kText}), "start", Kind::kTextAnchor, numeric,
       Css::kKeyword},
      {"href", references, ""},
      {kXlinkHref, references, ""},
      {"viewBox", marker | Tags({Tag::kSvg, Tag::kPattern}), "",
       Kind::kViewBox},
      {"preserveAspectRatio",
       marker | Tags({Tag::kSvg, Tag::kImage, Tag::kPattern}), "xMidYMid meet",
       Kind::kAspectRatio},
      {"x", region, "-10%", length, horizontal, Css::kRaw},
      {"y", region, "-10%", length, vertical, Css::kRaw},
      {"width", region, "120%", size, horizontal, Css::kRaw},
      {"height", region, "120%", size, vertical, Css::kRaw},
      {"maskUnits", Tags({Tag::kMask}), "objectBoundingBox", Kind::kUnits},
      {"maskContentUnits", Tags({Tag::kMask}), "userSpaceOnUse", Kind::kUnits},
      {"mask-type", Tags({Tag::kMask}), "luminance", Kind::kDiscrete, numeric,
       Css::kKeyword},
      {"filterUnits", Tags({Tag::kFilter}), "objectBoundingBox", Kind::kUnits},
      {"primitiveUnits", Tags({Tag::kFilter}), "userSpaceOnUse", Kind::kUnits},
      {"gradientUnits", gradients, "objectBoundingBox", Kind::kUnits},
      {"spreadMethod", gradients, "pad", Kind::kDiscrete},
      {"gradientTransform", gradients, kIdentityTransform, Kind::kTransform},
      {"x1", Tags({Tag::kLinearGradient}), "0", length, horizontal},
      {"y1", Tags({Tag::kLinearGradient}), "0", length, vertical},
      {"x2", Tags({Tag::kLinearGradient}), "100%", length, horizontal},
      {"y2", Tags({Tag::kLinearGradient}), "0", length, vertical},
      {"cx", Tags({Tag::kRadialGradient}), "50%", length, horizontal,
       Css::kRaw},
      {"cy", Tags({Tag::kRadialGradient}), "50%", length, vertical, Css::kRaw},
      {"r", Tags({Tag::kRadialGradient}), "50%", size, diagonal, Css::kRaw},
      {"fx", Tags({Tag::kRadialGradient}), "", length, horizontal},
      {"fy", Tags({Tag::kRadialGradient}), "", length, vertical},
      {"offset", stop, "0", Kind::kFraction},
      {"stop-opacity", stop, "1", Kind::kFraction, numeric, Css::kRaw},
      {"stop-color", stop | gradients, "black", Kind::kPaint, numeric,
       Css::kPaint},
      {"color", stop, "black", Kind::kPaint, numeric, Css::kPaint},
      {"clipPathUnits", Tags({Tag::kClipPath}), "userSpaceOnUse", Kind::kUnits},
      {"refX", marker, "0", Kind::kMarker, horizontal},
      {"refY", marker, "0", Kind::kMarker, vertical},
      {"orient", marker, "0", Kind::kMarker},
      {"markerWidth", marker, "3", length, horizontal},
      {"markerHeight", marker, "3", length, vertical},
      {"markerUnits", marker, "strokeWidth", Kind::kMarkerUnits},
      {"overflow", marker, "hidden", Kind::kDiscrete, numeric, Css::kKeyword},
      {"patternUnits", Tags({Tag::kPattern}), "objectBoundingBox",
       Kind::kUnits},
      {"patternContentUnits", Tags({Tag::kPattern}), "userSpaceOnUse",
       Kind::kUnits},
      {"patternTransform", Tags({Tag::kPattern}), kIdentityTransform,
       Kind::kTransform},
      {"in", kPrimitives, ""},
      {"result", kPrimitives, ""},
      {"in2", Tags({Tag::kFeBlend, Tag::kFeComposite}), ""},
      {"dx", Tags({Tag::kFeOffset}), "0", Kind::kNumber},
      {"dy", Tags({Tag::kFeOffset}), "0", Kind::kNumber},
      {"stdDeviation", Tags({Tag::kFeGaussianBlur}), "0", Kind::kDeviation},
      {"type", Tags({Tag::kFeColorMatrix}), "matrix", Kind::kDiscrete},
      {"values", Tags({Tag::kFeColorMatrix}), "", Kind::kColorMatrix},
      {"operator", Tags({Tag::kFeComposite}), "over", Kind::kDiscrete},
      {"k1", Tags({Tag::kFeComposite}), "0", Kind::kNumber},
      {"k2", Tags({Tag::kFeComposite}), "0", Kind::kNumber},
      {"k3", Tags({Tag::kFeComposite}), "0", Kind::kNumber},
      {"k4", Tags({Tag::kFeComposite}), "0", Kind::kNumber},
      {"mode", Tags({Tag::kFeBlend}), "normal", Kind::kDiscrete},
      {"flood-color", Tags({Tag::kFeFlood}), "black", Kind::kPaint, numeric,
       Css::kPaint},
      {"flood-opacity", Tags({Tag::kFeFlood}), "1", Kind::kFraction, numeric,
       Css::kRaw},
  };
  const auto owners = target ? Tags({*target}) : ~uint64_t{0};
  using Node = SrSVGNode;
  static constexpr struct {
    std::string_view name;
    AttributeRule rule;
  } rules[] = {
      {"clip-rule",
       {"nonzero", true, AttributeRule::Optional<&Node::clip_rule_>,
        Kind::kFillRule, numeric, Css::kKeyword}},
      {"fill",
       {"black", true, AttributeRule::Paint<&Node::fill_>, Kind::kPaint,
        numeric, Css::kPaint}},
      {"stroke",
       {"none", true, AttributeRule::Paint<&Node::stroke_>, Kind::kPaint,
        numeric, Css::kPaint}},
      {"color",
       {"black", true, AttributeRule::Optional<&Node::color_>, Kind::kPaint,
        numeric, Css::kPaint}},
      {"font-weight",
       {"400", true, AttributeRule::Optional<&Node::font_weight_>,
        Kind::kPresentation, numeric, Css::kRaw}},
      {"font-style",
       {"normal", true, AttributeRule::Optional<&Node::font_italic_>,
        Kind::kPresentation, numeric, Css::kRaw}},
      {"font-family",
       {"sans-serif", true, AttributeRule::Optional<&Node::font_families_>,
        Kind::kPresentation, numeric, Css::kRaw}},
      {"stroke-width",
       {"1", true, AttributeRule::Optional<&Node::stroke_width_>,
        Kind::kNonNegativeLength, diagonal, Css::kRaw}},
      {"fill-opacity",
       {"1", true, AttributeRule::Optional<&Node::fill_opacity_>,
        Kind::kFraction, numeric, Css::kRaw}},
      {"stroke-opacity",
       {"1", true, AttributeRule::Optional<&Node::stroke_opacity_>,
        Kind::kFraction, numeric, Css::kRaw}},
      {"opacity",
       {"1", false, AttributeRule::Optional<&Node::opacity_>, Kind::kFraction,
        numeric, Css::kRaw}},
      {"stroke-dashoffset",
       {"0", true, AttributeRule::Optional<&Node::stroke_dash_offset_>,
        Kind::kLength, diagonal, Css::kRaw}},
      {"stroke-dasharray",
       {"none", true, AttributeRule::Dashes, Kind::kDashArray, numeric,
        Css::kRaw}},
      {"stroke-linecap",
       {"butt", true, AttributeRule::Optional<&Node::stroke_cap_>,
        Kind::kPresentation, numeric, Css::kKeyword}},
      {"stroke-linejoin",
       {"miter", true, AttributeRule::Optional<&Node::stroke_join_>,
        Kind::kPresentation, numeric, Css::kKeyword}},
      {"stroke-miterlimit",
       {"4", true, AttributeRule::Optional<&Node::stroke_miter_limit_>,
        Kind::kMiterLimit, numeric, Css::kRaw}},
      {"vector-effect",
       {"none", false, nullptr, Kind::kDiscrete, numeric, Css::kKeyword}},
      {"clip-path",
       {"none", false, AttributeRule::Paint<&Node::clip_path_>, Kind::kDiscrete,
        numeric, Css::kRaw}},
      {"mask",
       {"none", false, AttributeRule::Paint<&Node::mask_>, Kind::kDiscrete,
        numeric, Css::kRaw}},
      {"filter",
       {"none", false, AttributeRule::Paint<&Node::filter_>, Kind::kDiscrete,
        numeric, Css::kRaw}},
      {"xml:space",
       {"default", true, AttributeRule::Optional<&Node::preserve_xml_space_>,
        Kind::kPresentation}},
      {"transform",
       {kIdentityTransform, false, nullptr, Kind::kTransform, numeric,
        Css::kRaw}},
      {"transform-box",
       {"view-box", false, nullptr, Kind::kPresentation, numeric,
        Css::kKeyword}},
  };
  if (target != Tag::kStop) {
    if (name == "font-size" && (owners & Tags({Tag::kText, Tag::kTSpan})))
      return {"100%", true, nullptr, size, SR_SVG_LENGTH_TYPE_FONT, Css::kRaw};
    if (name == "transform-origin")
      return {target == Tag::kSvg ? "50% 50%" : "0 0",
              false,
              nullptr,
              Kind::kDiscrete,
              numeric,
              Css::kRaw};
    if (IsMarkerProperty(name))
      return {"inherit",           false,   nullptr,
              Kind::kPresentation, numeric, Css::kRaw};
    for (const auto& entry : rules)
      if (entry.name == name)
        return entry.rule;
  }
  for (const auto& property : properties)
    if ((property.targets & owners) && property.name == name)
      return {property.initial, false,         nullptr,
              property.kind,    property.axis, property.css};
  return {};
}

bool SrSVGNode::IsInstanceProperty(SrSVGTag tag, std::string_view name) {
  const auto rule = AttributeRuleFor(tag, name);
  // A mixed-unit length may have been sampled in a different viewport,
  // for example before entering a marker's viewBox.
  return (rule.inherited && rule.field && name != "xml:space") ||
         ((rule.kind == ValueKind::kLength ||
           rule.kind == ValueKind::kNonNegativeLength) &&
          rule.axis != SR_SVG_LENGTH_TYPE_NUMERIC);
}

bool SrSVGNodeBase::ParseNumberAttribute(const char* value, float* out,
                                         bool allow_percent) {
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

bool SrSVGNodeBase::ParseCoordinateUnits(
    const char* value, SrSVGObjectBoundingBoxUnitType& units) {
  if (!strcmp(value, "objectBoundingBox"))
    units = SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX;
  else if (!strcmp(value, "userSpaceOnUse"))
    units = SR_SVG_OBB_UNIT_TYPE_USER_SPACE_ON_USE;
  else
    return false;
  return true;
}

bool SrSVGNodeBase::ParseFillRule(const char* value, SrSVGFillRule& out) {
  if (!strcmp(value, "evenodd"))
    out = SR_SVG_EO_FILL;
  else if (!strcmp(value, "nonzero"))
    out = SR_SVG_FILL;
  else
    return false;
  return true;
}

bool SrSVGNode::ParseOpacityAttribute(const char* value,
                                      std::optional<float>& out) {
  float opacity;
  if (!ParseNumberAttribute(value, &opacity, true))
    return false;
  out = std::clamp(opacity, 0.f, 1.f);
  return true;
}

// Referenced definitions can be painted without rendering their ancestors.
// Read the live color on the definition side, including this frame's samples.
uint32_t SrSVGNodeBase::DefinitionColor(const SrSVGNodeBase* node,
                                        uint32_t fallback) {
  for (; node; node = node->authored_parent_) {
    if (node->color_)
      return node->color_->color;
  }
  return fallback;
}

SrSVGRenderContext SrSVGNode::DefinitionContext(
    const SrSVGRenderContext& context) const {
  // User-space percentages belong to the nearest authored SVG viewport.
  // Reading its current box follows moves and animated viewBox changes
  // while leaving the consumer's drawing transform intact.
  auto lengths = context;
  for (auto* parent = authored_parent_; parent;
       parent = parent->authored_parent_) {
    if (parent->Tag() != SrSVGTag::kSvg)
      continue;
    lengths.view_box =
        static_cast<const SrSVGSVG*>(parent)->DefinitionViewBox(context);
    break;
  }
  return lengths;
}

SrSVGNode::StrokeStyle SrSVGNode::ResolveStrokeStyle() const {
  // Each render scope carries the parent's resolved style, even when the
  // shape has no stroke paint. Only definitions entered outside their
  // normal traversal need to look up their authored ancestors.
  StrokeStyle result;
  if (render_inheritance_)
    result = render_inheritance_->parent_stroke_;
  else if (const auto* parent = InheritanceParent())
    result = parent->ResolveStrokeStyle();
  result.cap = stroke_cap_.value_or(result.cap);
  result.join = stroke_join_.value_or(result.join);
  result.miter_limit = stroke_miter_limit_.value_or(result.miter_limit);
  result.offset = stroke_dash_offset_.value_or(result.offset);
  if (has_stroke_dash_array_)
    result.dashes = &stroke_dash_array_;
  return result;
}

void SrSVGNode::ApplyFontProperties(float& weight, bool& italic,
                                    std::vector<std::string>& families) const {
  if (font_weight_ == kBolder) {
    weight = weight < 350 ? 400 : weight < 550 ? 700 : std::max(900.f, weight);
  } else if (font_weight_ == kLighter) {
    weight = weight < 550 ? std::min(100.f, weight) : weight < 750 ? 400 : 700;
  } else if (font_weight_) {
    weight = *font_weight_;
  }
  if (font_italic_)
    italic = *font_italic_;
  if (font_families_)
    families = *font_families_;
}

void SrSVGNode::InheritFontProperties(
    const ScopedRenderInheritance* scope, float& weight, bool& italic,
    std::vector<std::string>& families) const {
  const auto* parent = scope ? &scope->parent_ : InheritanceParent();
  if (parent) {
    parent->InheritFontProperties(scope ? scope->parent_scope_ : nullptr,
                                  weight, italic, families);
    parent->ApplyFontProperties(weight, italic, families);
  }
}

SrSVGNode::ScopedInstanceResampling::ScopedInstanceResampling(
    SrSVGNode& node, const SrSVGRenderContext& context)
    : node_(node) {
  const auto* traversal =
      static_cast<const parser::SrSVGTraversalState*>(context.traversal_state);
  // Authored nested viewports were already sampled parent-first. Only a
  // use instance or a marker establishes a different sampling context.
  if (node.animation_frame_ && !node.animations_.empty() && traversal &&
      traversal->animation_time &&
      (traversal->use_depth || !traversal->active_markers.empty())) {
    // The definition may have no usable inherited paint while the instance
    // does, or vice versa. Start each dependent property from its parsed
    // base and retain the displaced presentation for enclosing renders.
    for (const auto* track : node.animations_) {
      if (!track->PrepareSource().instance_dependent)
        continue;
      const auto name = track->TargetAttributeName();
      auto [it, inserted] =
          node.animation_frame_->attributes.try_emplace(name, std::monostate{});
      auto* value = std::get_if<AnimatedAttributeState>(&it->second);
      if (!inserted && !value)
        continue;  // Already selected.
      samples_.push_back({name, std::nullopt});
      if (value) {
        value->Swap();
        samples_.back().value.emplace(std::move(*value));
        it->second = std::monostate{};
      }
    }
    if (!samples_.empty())
      node.ApplyAnimationTracks(
          *traversal->animation_time,
          static_cast<const IDMapper*>(context.id_mapper),
          SamplePhase::kInstance,
          context.has_default_color
              ? std::optional<uint32_t>(context.default_color)
              : std::nullopt,
          &context);
  }
}

SrSVGNode::ScopedInstanceResampling::~ScopedInstanceResampling() {
  for (auto& sample : samples_) {
    auto& current = node_.animation_frame_->attributes.at(sample.name);
    if (auto* value = std::get_if<AnimatedAttributeState>(&current))
      value->Swap();
    if (sample.value) {
      sample.value->Swap();
      current = std::move(*sample.value);
    } else {
      node_.animation_frame_->attributes.erase(sample.name);
    }
  }
}

SrSVGNode::ScopedRenderInheritance::ScopedRenderInheritance(
    SrSVGNode& node, const SrSVGNode& parent, const SrSVGRenderContext& context)
    : node_(node),
      parent_stroke_(parent.ResolveStrokeStyle()),
      parent_(parent),
      parent_scope_(parent.render_inheritance_),
      parent_clip_(parent.EffectPaint(&SrSVGNode::clip_path_)),
      parent_mask_(parent.EffectPaint(&SrSVGNode::mask_)),
      state_{node.inherit_fill_paint_,     node.inherit_stroke_paint_,
             node.inherit_stroke_width_,   node.inherit_fill_opacity_,
             node.inherit_stroke_opacity_, node.inherit_color_,
             node.inherit_markers_,        node.render_inheritance_},
      resampling_(node, context) {
  node.render_inheritance_ = this;
  node.inherit_fill_paint_ =
      parent.ResolvePaint(&SrSVGNode::fill_, &SrSVGNode::inherit_fill_paint_);
  node.inherit_stroke_paint_ = parent.ResolvePaint(
      &SrSVGNode::stroke_, &SrSVGNode::inherit_stroke_paint_);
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

SrSVGNode::ScopedRenderInheritance::~ScopedRenderInheritance() {
  node_.inherit_fill_paint_ = state_.fill_paint;
  node_.inherit_stroke_paint_ = state_.stroke_paint;
  node_.inherit_stroke_width_ = state_.stroke_width;
  node_.inherit_fill_opacity_ = state_.fill_opacity;
  node_.inherit_stroke_opacity_ = state_.stroke_opacity;
  node_.inherit_color_ = state_.color;
  node_.inherit_markers_ = std::move(state_.markers);
  node_.render_inheritance_ = state_.scope;
}

void SrSVGNodeBase::Render(canvas::SrCanvas* const canvas,
                           SrSVGRenderContext& context) {
  RenderWithContent(
      canvas, context,
      [](SrSVGNodeBase& node, canvas::SrCanvas* c, SrSVGRenderContext& ctx,
         void*) { node.OnRender(c, ctx); },
      nullptr);
}

void SrSVGNodeBase::RenderWithContent(canvas::SrCanvas* canvas,
                                      SrSVGRenderContext& context,
                                      PaintContent paint, void* data) {
  parser::SrSVGRenderScope render_scope(&context, this);
  if (!render_scope)
    return;
  parser::SrSVGViewBoxScope view_box_scope(context);
  canvas->Save();
  canvas->SetRenderContext(&context);
  if (!OnPrepareToRender(canvas, context)) {
    canvas->Restore();
    return;
  }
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
    const auto* filter = svg_node->filter_;
    if (filter && filter->type == SERVAL_PAINT_IRI &&
        filter->content.iri[0] == '#') {
      SrSVGBox bounds{0.f, 0.f, 0.f, 0.f};
      bool has_bounds = false;
      if (auto path =
              svg_node->AsPath(canvas->PathFactory(), &context, false)) {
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
        std::string id(filter->content.iri + 1);
        auto it = nodes->find(id);
        if (it != nodes->end()) {
          if (it->second && it->second->Tag() == SrSVGTag::kFilter) {
            filter_node = static_cast<SrSVGFilter*>(it->second);
          }
        }
      }

      if (filter_node) {
        if (filter_node->BuildFilterModel(
                bounds, has_bounds, filter_node->DefinitionContext(context),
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
    // The enclosing group already composites its children through its mask.
    const auto* local_mask = svg_node->EffectPaint(&SrSVGNode::mask_);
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
            if (auto path =
                    svg_node->AsPath(canvas->PathFactory(), &context, false)) {
              bounds = path->GetBounds();
              has_bounds = serval_svg_valid_box(&bounds);
            }

            const auto mask_lengths = mask_node->DefinitionContext(context);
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
                  mask_node->ResolveMaskRegion(object_bounds, mask_lengths);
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
                paint(*this, canvas, context, data);
                canvas->Restore();
              } else {
                paint(*this, canvas, context, data);
              }
              mask_scope.EnterContent();
              if (canvas->TryBeginMaskContentLayer()) {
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
                {
                  parser::SrSVGViewBoxScope mask_box(context);
                  context.view_box = mask_lengths.view_box;
                  mask_node->Render(canvas, context);
                }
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
    paint(*this, canvas, context, data);
  }
  if (filter_layer_active) {
    canvas->Restore();
    canvas->EndFilterLayer();
  }
  canvas->Restore();
}

void SrSVGNode::SavedDashes::Swap() {
  std::swap(node->has_stroke_dash_array_, present);
  node->stroke_dash_array_.swap(base);
}

void SrSVGNode::SavedTransform::Swap() {
  std::swap_ranges(base.begin(), base.end(), field);
}

bool SrSVGNode::AnimatedAttributeState::Swap() {
  return std::visit(
      [](auto& saved) {
        if constexpr (std::is_same_v<std::decay_t<decltype(saved)>,
                                     std::monostate>) {
          return false;
        } else {
          saved.Swap();
          return true;
        }
      },
      original);
}

void SrSVGNode::SavePath(SrPathData*& path) {
  if (sampling_)
    sampling_->original.emplace<SavedResource<SrPathData, release_serval_path>>(
        path);
}

bool SrSVGNode::ParseAndSetAttribute(const char* name, const char* value) {
  const bool inherit = !strcmp(value, "inherit");
  if (sampling_ || inherit) {
    const auto rule = AttributeRuleFor(Tag(), name);
    if (sampling_ && rule.field)
      rule.field(*this, FieldAction::kSave);
    if (inherit && rule.inherited && rule.field) {
      rule.field(*this, FieldAction::kUnset);
      return true;
    }
  }
  if (strcmp(name, "id") == 0) {
    id_ = value;
  } else if (!strcmp(name, "clip-rule")) {
    SrSVGFillRule rule;
    if (!ParseFillRule(value, rule))
      return false;
    clip_rule_ = rule;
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
    if (sampling_) {
      SavedTransform saved{transform_, {}};
      std::copy_n(transform_, 6, saved.base.begin());
      sampling_->original = saved;
    }
    return TryParseTransform(value, transform_);
  } else if (strcmp(name, "transform-origin") == 0) {
    ParseTransformOrigin(value);
  } else if (strcmp(name, "transform-box") == 0) {
    return ParseTransformBox(value);
  } else if (!strcmp(name, "stop-color") &&
             (Tag() == SrSVGTag::kLinearGradient ||
              Tag() == SrSVGTag::kRadialGradient)) {
    // Only stops with explicit inherit consult the gradient's declaration.
    return IsValidPaintDeclaration(name, value);
  } else if (strcmp(name, "color") == 0) {
    // currentColor on color also takes the rendering parent's value.
    if (!strcmp(value, "currentColor")) {
      color_.reset();
    } else {
      color_ = make_serval_color(value);
    }
  } else if (!strcmp(name, "font-weight") || !strcmp(name, "font-style") ||
             !strcmp(name, "font-family")) {
    const std::string token = LowerAscii(css::Trim(value));
    if (token == "inherit" || token == "unset") {
      AttributeRuleFor(Tag(), name).field(*this, FieldAction::kUnset);
    } else if (!strcmp(name, "font-style")) {
      if (token == "normal" || token == "initial")
        font_italic_ = false;
      else if (token == "italic" || token == "oblique")
        font_italic_ = true;
      else
        return false;
    } else if (!strcmp(name, "font-weight")) {
      if (token == "normal" || token == "initial")
        font_weight_ = 400;
      else if (token == "bold")
        font_weight_ = 700;
      else if (token == "bolder")
        font_weight_ = kBolder;
      else if (token == "lighter")
        font_weight_ = kLighter;
      else {
        const char* p = token.c_str();
        float number;
        if (!SrSVGParseFloat(&p, &number) || *p || number < 1 || number > 1000)
          return false;
        font_weight_ = number;
      }
    } else {
      std::vector<std::string> families;
      if (token != "initial" && !css::ParseFontFamilies(value, families))
        return false;
      font_families_ = std::move(families);
    }
  } else if (strcmp(name, "xml:space") == 0) {
    if (strcmp(value, "preserve") == 0) {
      preserve_xml_space_ = true;
    } else if (strcmp(value, "default") == 0) {
      preserve_xml_space_ = false;
    } else {
      return false;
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
    animation->BindTarget(this);
    animations_.push_back(animation);
  }
}

void SrSVGNode::ApplyMarkerAnimation(const SrSVGAnimation& animation,
                                     std::string_view attribute, double seconds,
                                     const IDMapper* id_mapper,
                                     const SrSVGAnimationContext& sample) {
  for (size_t i = 0; i < markers_.size(); ++i) {
    if (attribute != kMarkerShorthand && attribute != kMarkerLonghands[i]) {
      continue;
    }
    // Each longhand keeps its parsed base when the shorthand animates.
    const std::string underlying = MarkerAnimationBase(markers_[i]);
    SrSVGAnimation::Effect effect;
    std::optional<std::string> reference;
    if (animation.Evaluate(seconds, id_mapper, underlying, &effect, sample) &&
        effect.value != underlying &&
        SrSVGMarker::ParseReference(effect.value.c_str(), &reference)) {
      animation_frame_->attributes.try_emplace("marker", markers_);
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
  if (animation_frame_) {
    auto sampled = animation_frame_->attributes.find(name);
    if (sampled != animation_frame_->attributes.end()) {
      if (auto* value = std::get_if<AnimatedAttributeState>(&sampled->second))
        return &value->text;
    }
  }
  auto base = base_attributes_.find(name);
  return base == base_attributes_.end() ? nullptr : &base->second;
}

std::string SrSVGNode::AnimationBaseValue(
    const std::string& name, const IDMapper* ids,
    std::optional<uint32_t> default_color,
    const parser::SrSVGTraversalState* instance, bool inherited) const {
  // A local declaration (including a computed host color) wins outright.
  // Only missing SVG properties consult the live document ancestry.
  const auto* value = inherited ? nullptr : PresentationValue(name);
  if (value && *value != "currentColor" && *value != "inherit")
    return *value;
  if (!value && name == "href")
    value = PresentationValue(kXlinkHref);
  if (!value && Tag() == SrSVGTag::kSvg && authored_parent_ &&
      (name == "width" || name == "height"))
    return "100%";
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
  // The font axis already uses the parent's computed size. Its 100% default
  // preserves that size without applying the parent's declaration twice.
  if (rule.inherited && rule.axis != SR_SVG_LENGTH_TYPE_FONT) {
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
    if (name != "color" && rule.kind == ValueKind::kPaint &&
        *value == "currentColor")
      return AnimationBaseValue("color", ids, default_color, instance);
    return *value;
  }
  if (name == "color" && default_color)
    return CssColorValue(*default_color);
  return rule.initial ? rule.initial : "";
}

AnimationValueType SrSVGNode::AnimationTypeFor(std::string_view name) {
  using Type = AnimationValueType;
  switch (AttributeRuleFor(std::nullopt, name).kind) {
    case ValueKind::kPath:
      return Type::kPath;
    case ValueKind::kPaint:
      return Type::kColor;
    case ValueKind::kFraction:
      return Type::kFraction;
    case ValueKind::kNumber:
    case ValueKind::kMarker:
    case ValueKind::kMiterLimit:
    case ValueKind::kLength:
    case ValueKind::kNonNegativeLength:
      return Type::kScalar;
    case ValueKind::kDeviation:
    case ValueKind::kColorMatrix:
      // Preserve scalar interpolation and discrete multi-parameter samples.
      return Type::kFilterParameters;
    case ValueKind::kPoints:
    case ValueKind::kDashArray:
    case ValueKind::kViewBox:
      return Type::kNumberList;
    default:
      return Type::kDiscrete;
  }
}

bool SrSVGNode::ValidAnimationValue(const std::string& name, const char* value,
                                    bool delta, SrSVGParseError* error) {
  // Attribute names can arrive before the target. Only validate the value
  // domain here. The bound element owns the final typed setter.
  const auto rule = AttributeRuleFor(std::nullopt, name);
  if (!strcmp(value, "inherit") && rule.inherited && rule.field)
    return !delta;
  using Kind = ValueKind;
  switch (rule.kind) {
    case Kind::kUnits: {
      SrSVGObjectBoundingBoxUnitType units;
      return ParseCoordinateUnits(value, units);
    }
    case Kind::kPaint: {
      uint32_t argb;
      return delta ? parse_svg_color(value, &argb)
                   : IsValidPaintDeclaration(name, value);
    }
    case Kind::kFraction:
    case Kind::kNumber: {
      float number;
      return ParseNumberAttribute(value, &number, rule.kind == Kind::kFraction);
    }
    case Kind::kLength:
    case Kind::kNonNegativeLength: {
      SrSVGLength length;
      return SrSVGNodeBase::ParseLengthAttribute(
          value, length,
          !delta && rule.kind == Kind::kNonNegativeLength
              ? LengthRange::kNonNegative
              : LengthRange::kAny);
    }
    case Kind::kFillRule: {
      SrSVGFillRule fill;
      return ParseFillRule(value, fill);
    }
    case Kind::kTextAnchor: {
      SrTextAnchor anchor;
      return SrSVGText::ParseTextAnchor(value, anchor);
    }
    case Kind::kAspectRatio: {
      SrSVGPreserveAspectRatio aspect;
      return parse_serval_preserve_aspect_ratio(value, &aspect);
    }
    case Kind::kDeviation: {
      float x, y;
      return SrSVGFeGaussianBlur::ParseDeviation(value, x, y);
    }
    case Kind::kColorMatrix:
      return SrSVGFeColorMatrix::ParseValues(value, nullptr);
    case Kind::kMarkerUnits:
    case Kind::kMarker:
      return SrSVGMarker::IsValidMarkerAttribute(name.c_str(), value);
    case Kind::kPath: {
      SrPathData* path = nullptr;
      const bool valid = SrSVGParsePath(value, strlen(value), &path, error);
      release_serval_path(path);
      return valid;
    }
    case Kind::kPoints: {
      SrPolygon* points = nullptr;
      const bool valid =
          SrSVGParsePolygon(value, strlen(value), &points, error);
      release_serval_polygon_path(points);
      return valid;
    }
    case Kind::kViewBox: {
      SrSVGBox box;
      return parse_serval_view_box(value, &box);
    }
    case Kind::kTransform: {
      float transform[6];
      return TryParseTransform(value, transform);
    }
    case Kind::kDashArray:
      return serval_svg_valid_dash_array(value);
    case Kind::kMiterLimit:
    case Kind::kPresentation: {
      // Reuse the enum, range and IRI parsers of direct declarations.
      SrSVGNode scratch(SrSVGTag::kG);
      return scratch.ParseAndSetAttribute(name.c_str(), value);
    }
    case Kind::kDiscrete:
      return ValidDiscreteValue(name, value);
    case Kind::kString:
      return true;
  }
  return false;
}

const char* SrSVGNodeBase::InitialValue(SrSVGTag tag, std::string_view name) {
  return SrSVGNode::AttributeRuleFor(tag, name).initial;
}

bool SrSVGNode::IsKnownAnimationAttribute(std::string_view name,
                                          std::optional<SrSVGTag> target) {
  return AttributeRuleFor(target, name).initial != nullptr;
}

bool SrSVGNode::ApplyAnimatedValue(const std::string& name, std::string value,
                                   const SrPathData* path) {
  auto [it, inserted] = animation_frame_->attributes.try_emplace(name);
  // An instance temporarily hides the outer presentation with monostate.
  const bool first =
      inserted || std::holds_alternative<std::monostate>(it->second);
  if (first)
    it->second.emplace<AnimatedAttributeState>();
  auto& current = std::get<AnimatedAttributeState>(it->second);
  sampling_ = first ? &current : nullptr;
  const bool applied = path ? SetAnimatedPathData(path)
                            : ParseAndSetAttribute(name.c_str(), value.c_str());
  sampling_ = nullptr;
  if (applied) {
    current.text = std::move(value);
  } else if (first) {
    current.Swap();
    if (inserted)
      animation_frame_->attributes.erase(it);
    else
      it->second = std::monostate{};
  }
  return applied;
}

// Both mixed-unit sampling and paint resolution use the live coordinate
// system. A percentage of an object bounding box is a normalized fraction.
SrSVGLengthType SrSVGNode::LengthAxis(SrSVGLengthType axis,
                                      const IDMapper* ids) const {
  if ((axis == SR_SVG_LENGTH_TYPE_HORIZONTAL ||
       axis == SR_SVG_LENGTH_TYPE_VERTICAL ||
       (axis == SR_SVG_LENGTH_TYPE_OTHER &&
        Tag() == SrSVGTag::kRadialGradient)) &&
      UsesBoundingBoxUnits(ids))
    return SR_SVG_LENGTH_TYPE_NUMERIC;
  return axis;
}

bool SrSVGNode::UsesBoundingBoxUnits(const IDMapper* ids) const {
  constexpr auto bbox = SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX;
  switch (Tag()) {
    case SrSVGTag::kLinearGradient:
      return static_cast<const SrSVGLinearGradient*>(this)->gradient_units() ==
             bbox;
    case SrSVGTag::kRadialGradient:
      return static_cast<const SrSVGRadialGradient*>(this)->gradient_units() ==
             bbox;
    case SrSVGTag::kMask:
      return static_cast<const SrSVGMask*>(this)->mask_units() == bbox;
    case SrSVGTag::kFilter:
      return static_cast<const SrSVGFilter*>(this)->filter_units() == bbox;
    case SrSVGTag::kPattern:
      return AnimationBaseValue("patternUnits", ids, std::nullopt, nullptr) ==
             "objectBoundingBox";
    default:
      return (Tags({Tag()}) & kPrimitives) && authored_parent_ &&
             authored_parent_->Tag() == SrSVGTag::kFilter &&
             static_cast<const SrSVGFilter*>(authored_parent_)
                     ->primitive_units() == bbox;
  }
}

void SrSVGNode::ApplyAnimationTracks(double seconds, const IDMapper* id_mapper,
                                     SamplePhase phase,
                                     std::optional<uint32_t> default_color,
                                     const SrSVGRenderContext* context) {
  if (animations_.empty())
    return;
  if (!animation_frame_)
    animation_frame_ = std::make_unique<AnimationFrameState>();
  const auto* instance = context
                             ? static_cast<const parser::SrSVGTraversalState*>(
                                   context->traversal_state)
                             : nullptr;
  const SrPathData* sampled_path = nullptr;
  std::string current_color;
  auto select = [&](const SrSVGAnimation* animation) {
    const auto target_attribute = animation->TargetAttributeName();
    if (phase == SamplePhase::kInstance) {
      if (!animation->PrepareSource().instance_dependent ||
          !animation_frame_->attributes.count(target_attribute))
        return -1;
    } else if ((Tag() == SrSVGTag::kPath && target_attribute == "d") !=
                   (phase == SamplePhase::kPath) ||
               (Tag() == SrSVGTag::kPattern &&
                IsPatternValue(target_attribute)) !=
                   (phase == SamplePhase::kPattern)) {
      return -1;
    }
    // Motion has its own priority stack, independent of transform tracks.
    if (animation->Tag() == SrSVGTag::kAnimateMotion)
      return 3;
    // Resolve units, font size and color before dependent properties.
    if (target_attribute == "color" || target_attribute == "font-size" ||
        target_attribute == "gradientUnits" ||
        target_attribute == "patternUnits" || target_attribute == "maskUnits" ||
        target_attribute == "filterUnits")
      return 0;
    if ((Tag() == SrSVGTag::kRadialGradient && target_attribute != "cx" &&
         target_attribute != "cy") ||
        (Tag() == SrSVGTag::kMarker &&
         (target_attribute == "refX" || target_attribute == "refY")))
      return 2;
    return 1;
  };
  auto apply = [&](const SrSVGAnimationSample& timing) {
    const auto* animation = timing.track;
    const auto target_attribute = animation->TargetAttributeName();
    SrSVGAnimationContext sample{sampled_path};
    sample.timing = &timing;
    SrSVGAnimation::Effect effect;
    if (animation->Tag() == SrSVGTag::kAnimateMotion) {
      std::array<float, 6> matrix;
      if (!animation->Evaluate(seconds, id_mapper, {}, &effect, sample) ||
          !TryParseTransform(effect.value.c_str(), matrix.data()))
        return;
      auto& motion = animation_frame_->motion;
      if (!effect.additive || !motion ||
          PrependTransform(matrix.data(), motion->data()))
        motion = matrix;
      return;
    }
    if (IsMarkerProperty(target_attribute)) {
      ApplyMarkerAnimation(*animation, target_attribute, seconds, id_mapper,
                           sample);
      return;
    }
    const auto source = animation->PrepareSource();
    const auto rule = AttributeRuleFor(Tag(), target_attribute);
    sample.lengths = context;
    sample.axis = LengthAxis(rule.axis, id_mapper);
    SrSVGRenderContext local;
    if (rule.axis == SR_SVG_LENGTH_TYPE_FONT ||
        (Tag() == SrSVGTag::kText &&
         (target_attribute == "x" || target_attribute == "y"))) {
      local = context ? *context : SrSVGRenderContext{};
      // font-size depends on the parent. Coordinates depend on this
      // element's already sampled font-size.
      const auto* owner =
          rule.axis == SR_SVG_LENGTH_TYPE_FONT ? authored_parent_ : this;
      if (!SrSVGTextContainer::ResolveComputedFontSize(owner, local))
        return;
      sample.lengths = &local;
    } else if (context && Tag() == SrSVGTag::kMarker &&
               (target_attribute == "refX" || target_attribute == "refY")) {
      local = *context;
      if (!static_cast<const SrSVGMarker*>(this)->ResolveViewport(local))
        return;
      sample.lengths = &local;
      sample.percentage_origin =
          target_attribute == "refX" ? local.view_box.left : local.view_box.top;
    }
    std::string inherited;
    const bool parent_color = source.needs_color && target_attribute == "color";
    if (rule.inherited && (source.needs_inherited || parent_color)) {
      inherited = AnimationBaseValue(target_attribute, id_mapper, default_color,
                                     instance, true);
      sample.inherited = &inherited;
    }
    if (parent_color) {
      sample.current_color = &inherited;
    } else if (source.needs_color && rule.kind == ValueKind::kPaint) {
      if (current_color.empty())
        current_color =
            AnimationBaseValue("color", id_mapper, default_color, instance);
      sample.current_color = &current_color;
    }
    const auto presentation = AnimationBaseValue(target_attribute, id_mapper,
                                                 default_color, instance);
    if (!animation->Evaluate(seconds, id_mapper, presentation, &effect,
                             sample) ||
        effect.attribute != target_attribute)
      return;
    effect.Compose(presentation, sample);
    if (ApplyAnimatedValue(effect.attribute, std::move(effect.value),
                           effect.path_data) &&
        phase == SamplePhase::kPath) {
      sampled_path = effect.path_data;
    }
  };
  SrSVGAnimation::ForEachSample(animations_, seconds, id_mapper, select, apply);
}

void SrSVGNode::RestoreAnimatedAttributes() {
  if (!animation_frame_)
    return;
  animation_frame_->motion.reset();
  sampling_ = nullptr;
  for (auto& [name, saved] : animation_frame_->attributes) {
    if (auto* markers = std::get_if<MarkerReferences>(&saved)) {
      markers_ = std::move(*markers);
    } else {
      if (auto* value = std::get_if<AnimatedAttributeState>(&saved);
          value && value->Swap())
        continue;
      // Compound element-specific setters still use their authored declaration.
      auto base = base_attributes_.find(name);
      if (name == "href" || base == base_attributes_.end() ||
          !ParseAndSetAttribute(name.c_str(), base->second.c_str()))
        ClearAnimatedAttribute(name);
    }
  }
  animation_frame_->attributes.clear();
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
    if (rule.field)
      rule.field(*this, FieldAction::kUnset);
    else if (rule.initial)
      ParseAndSetAttribute(name.c_str(), rule.initial);
  }
}

SrSVGFillRule SrSVGNode::clip_rule() const {
  for (auto* node = this; node; node = node->InheritanceParent())
    if (node->clip_rule_)
      return *node->clip_rule_;
  return SR_SVG_FILL;
}

std::unique_ptr<canvas::Path> SrSVGNode::ChildPath(
    SrSVGNodeBase* child, canvas::PathFactory* factory,
    SrSVGRenderContext* context, std::optional<SrSVGFillRule> clip_rule) const {
  if (!child || !child->IsSVGNode())
    return nullptr;
  auto* node = static_cast<SrSVGNode*>(child);
  auto geometry = [&] {
    return clip_rule ? node->AsClipPath(factory, context, *clip_rule)
                     : node->AsPath(factory, context);
  };
  auto* state =
      static_cast<parser::SrSVGTraversalState*>(context->traversal_state);
  if (!state || !state->animation_time || !node->HasAnimations())
    return geometry();
  // Path queries bypass RenderChild. A use instance changes the parent.
  if (state->use_depth) {
    ScopedRenderInheritance instance(*node, *this, *context);
    return geometry();
  }
  ScopedInstanceResampling resampling(*node, *context);
  return geometry();
}

std::unique_ptr<canvas::Path> SrSVGNode::AsClipPath(
    canvas::PathFactory* factory, SrSVGRenderContext* context,
    SrSVGFillRule rule) const {
  auto path = AsPath(factory, context);
  if (path)
    path->SetFillType(InheritClipRule(rule));
  return path;
}

SrSVGPaint* SrSVGNode::ResolvePaint(SrSVGPaint* SrSVGNode::*local,
                                    SrSVGPaint* SrSVGNode::*inherited) const {
  for (auto* node = this; node; node = node->InheritanceParent()) {
    if (auto* paint = node->*local)
      return paint;
    // ScopedRenderInheritance already resolved the rendering parent.
    // Even a null result is final at a <use> instance boundary.
    if (node->render_inheritance_ || node->*inherited)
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

SrSVGNode* SrSVGNode::ResolvePaintServer(const SrSVGPaint* paint,
                                         const SrSVGRenderContext& context) {
  if (!paint || paint->type != SERVAL_PAINT_IRI || !paint->content.iri ||
      paint->content.iri[0] != '#' || !context.id_mapper)
    return nullptr;
  const auto* nodes = static_cast<const IDMapper*>(context.id_mapper);
  auto it = nodes->find(paint->content.iri + 1);
  if (it == nodes->end() || !it->second || !it->second->IsSVGNode())
    return nullptr;
  auto* node = static_cast<SrSVGNode*>(it->second);
  switch (node->Tag()) {
    case SrSVGTag::kLinearGradient:
    case SrSVGTag::kRadialGradient:
    case SrSVGTag::kPattern:
      return node;
    default:
      return nullptr;
  }
}

// The canvas already carries the group's clip and mask. Only an explicit
// inherit requests a second application in the child's coordinate system.
const SrSVGPaint* SrSVGNode::EffectPaint(SrSVGPaint* SrSVGNode::*field) const {
  for (auto* node = this; node; node = node->InheritanceParent()) {
    if (node->*field)
      return node->*field;
    const auto* scope = node->render_inheritance_;
    const bool mask = field == &SrSVGNode::mask_;
    const auto* parent =
        scope ? (mask ? scope->parent_mask_ : scope->parent_clip_) : nullptr;
    if (scope && !parent)
      return nullptr;
    const auto* value = node->PresentationValue(mask ? "mask" : "clip-path");
    if (!value || *value != "inherit")
      return nullptr;
    if (scope)
      return parent;
  }
  return nullptr;
}

void SrSVGNode::ApplyClip(canvas::SrCanvas* canvas,
                          SrSVGRenderContext& context) const {
  const auto* local_clip_path = EffectPaint(&SrSVGNode::clip_path_);
  if (local_clip_path && local_clip_path->type == SERVAL_PAINT_IRI &&
      local_clip_path->content.iri && local_clip_path->content.iri[0] == '#') {
    auto* nodes = static_cast<IDMapper*>(context.id_mapper);
    if (nodes) {
      auto it = nodes->find(local_clip_path->content.iri + 1);
      if (it != nodes->end() && it->second &&
          it->second->Tag() == SrSVGTag::kClipPath) {
        auto* clip = static_cast<SrSVGClipPath*>(it->second);
        auto lengths = clip->DefinitionContext(context);
        auto path = clip->AsPath(canvas->PathFactory(), &lengths);
        if (path && clip->clip_path_units() ==
                        SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX) {
          if (auto node_path = AsPath(canvas->PathFactory(), &context, false)) {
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
          canvas->ClipUnion(path.get());
      }
    }
  }
}

void SrSVGNode::PreparePaintServers(canvas::SrCanvas* canvas,
                                    SrSVGRenderContext& context) const {
  for (auto* paint :
       {ResolvePaint(&SrSVGNode::fill_, &SrSVGNode::inherit_fill_paint_),
        ResolvePaint(&SrSVGNode::stroke_, &SrSVGNode::inherit_stroke_paint_)}) {
    if (auto* server = ResolvePaintServer(paint, context)) {
      parser::SrSVGViewBoxScope server_box(context);
      context.view_box = server->DefinitionContext(context).view_box;
      server->Render(canvas, context);
    }
  }
}

bool SrSVGNode::ApplyTransform(canvas::SrCanvas* canvas,
                               SrSVGRenderContext& context) const {
  float xform[6];
  ResolvedTransform(xform, context, canvas->PathFactory());
  canvas->Transform(xform);
  return true;
}

bool SrSVGNode::OnPrepareToRender(canvas::SrCanvas* canvas,
                                  SrSVGRenderContext& context) const {
  // All effects and the drawing operation use the same local coordinates.
  if (!ApplyTransform(canvas, context))
    return false;
  ApplyClip(canvas, context);
  if (Tag() != SrSVGTag::kSvg)
    PreparePaintServers(canvas, context);
  return true;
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
  const auto tokens = SplitCssTokens(value);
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

bool SrSVGNode::ParseTransformBox(const char* value) {
  const auto token = TrimAscii(value, " \t\r\n\f\v");
  SrSVGTransformBox box;
  if (token == "fill-box" || token == "content-box") {
    box = SrSVGTransformBox::kFillBox;
  } else if (token == "stroke-box" || token == "border-box") {
    box = SrSVGTransformBox::kStrokeBox;
  } else if (token == "view-box") {
    box = SrSVGTransformBox::kViewBox;
  } else {
    return false;
  }
  SaveField(transform_box_);
  transform_box_ = box;
  return true;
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
  if (ResolveTransformOrigin(&origin_x, &origin_y, context, path_factory)) {
    float centered[6];
    xform_identity(centered);
    xform_pre_translate(centered, origin_x, origin_y);
    xform_multiply(centered, xform);
    xform_pre_translate(centered, -origin_x, -origin_y);
    if (std::all_of(std::begin(centered), std::end(centered),
                    [](float value) { return std::isfinite(value); }))
      std::memcpy(xform, centered, sizeof(centered));
  }
  // Motion acts on the transformed element, in the parent's user space.
  if (animation_frame_ && animation_frame_->motion)
    PrependTransform(xform, animation_frame_->motion->data());
}

// The legacy XML parser substitutes gray on failure. Validate before
// replacing a CSS declaration, live attribute or animation keyframe.
bool SrSVGNodeBase::IsValidPaintDeclaration(std::string_view name,
                                            const char* value) {
  if (name == "fill" || name == "stroke") {
    if (const char* fallback = PaintServerSuffix(value)) {
      if (!*fallback || !strcmp(fallback, "none"))
        return true;
      uint32_t argb;
      return !strcmp(fallback, "currentColor") ||
             parse_svg_color(fallback, &argb);
    } else if (!strcmp(value, "none") || !strcmp(value, "context-fill") ||
               !strcmp(value, "context-stroke")) {
      return true;
    }
  } else if (name != "color" && name != "stop-color" && name != "flood-color") {
    return true;
  }
  uint32_t color;
  return !strcmp(value, "inherit") || !strcmp(value, "currentColor") ||
         parse_svg_color(value, &color);
}

SrSVGPaint SrSVGNode::PaintFallback(const char* name,
                                    const SrSVGRenderContext& context) const {
  // Only resolve the authored or sampled fallback for a missing server.
  const auto declaration = AnimationBaseValue(
      name, static_cast<const IDMapper*>(context.id_mapper), std::nullopt,
      static_cast<const parser::SrSVGTraversalState*>(context.traversal_state));
  SrSVGPaint paint{};
  const char* value = PaintServerSuffix(declaration.c_str());
  uint32_t argb;
  if (value && !strcmp(value, "currentColor")) {
    paint.type = SERVAL_PAINT_COLOR;
    paint.content.color = make_serval_color(value);
  } else if (value && parse_svg_color(value, &argb)) {
    paint.type = SERVAL_PAINT_COLOR;
    paint.content.color = {SERVAL_COLOR, argb};
  }
  return paint;
}

bool SrSVGNodeBase::SetBaseAttribute(const char* name, const char* value,
                                     AttributeSource source) {
  const std::string_view key(name);
  const auto rule = source == AttributeSource::kXml
                        ? SrSVGNode::AttributeRule{}
                        : SrSVGNode::AttributeRuleFor(Tag(), key);
  std::string normalized;
  if (source == AttributeSource::kInlineStyle) {
    switch (rule.css) {
      case CssValue::kXmlOnly:
        // Historical compatibility for resources; not a CSS support claim.
        if (Tag() != SrSVGTag::kPattern || key != "patternUnits")
          return false;
        break;
      case CssValue::kRaw:
        break;
      case CssValue::kKeyword:
        normalized = LowerAscii(value);
        value = normalized.c_str();
        break;
      case CssValue::kPaint:
        normalized = NormalizeCssPaint(value);
        value = normalized.c_str();
        break;
    }
  }
  // Identity and whole style declarations belong to the XML parser.
  if (key == "style" && source != AttributeSource::kXml)
    return false;
  if (source != AttributeSource::kXml && key == "id")
    return false;
  // CSS Transforms defines transform-origin as an SVG presentation attribute.
  // transform-box only comes from CSS, including individual host style edits.
  if (source == AttributeSource::kXml && key == "transform-box")
    return false;
  if (source != AttributeSource::kXml && !IsValidPaintDeclaration(key, value))
    return false;
  if (source != AttributeSource::kXml && rule.kind == ValueKind::kDiscrete &&
      !ValidDiscreteValue(key, value))
    return false;
  if (!ParseAndSetAttribute(name, value)) {
    // Legacy content treats unknown non-filter units as explicit declarations.
    // Store their effective value so restoration can use the strict setter.
    if (source == AttributeSource::kDynamic || Tag() == SrSVGTag::kFilter)
      return false;
    const auto fallback = source == AttributeSource::kXml
                              ? SrSVGNode::AttributeRuleFor(Tag(), key)
                              : rule;
    if (fallback.kind != ValueKind::kUnits)
      return false;
    value = key == "maskUnits" ? "userSpaceOnUse" : fallback.initial;
    if (!ParseAndSetAttribute(name, value))
      return false;
  }
  // The root applies its CSS transform separately from its SVG transform.
  if (key != "id" && key != "style" &&
      !(source == AttributeSource::kInlineStyle && Tag() == SrSVGTag::kSvg &&
        key == "transform"))
    StoreAttribute(name, value);
  return true;
}

void SrSVGNodeBase::ParseStyle(const char* str) {
  css::ForEachDeclaration(
      str, [&](std::string_view property, std::string_view raw) {
        auto name = property == "patternUnits" ? std::string(property)
                                               : LowerAscii(property);
        SetBaseAttribute(name.c_str(), std::string(raw).c_str(),
                         AttributeSource::kInlineStyle);
      });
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
