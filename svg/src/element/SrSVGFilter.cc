// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGFilter.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

#include "element/SrSVGFilterPrimitives.h"
#include "element/SrSVGTypes.h"
#include "parser/SrSVGTraversalState.h"

namespace serval {
namespace svg {
namespace element {

namespace {

float ResolveUnitLength(const SrSVGLength& length,
                        const SrSVGRenderContext& context,
                        SrSVGLengthType length_type,
                        SrSVGObjectBoundingBoxUnitType unit_type) {
  SrSVGRenderContext mutable_context = context;
  if (unit_type == SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX) {
    mutable_context.view_port = SrSVGBox{0.f, 0.f, 1.f, 1.f};
    mutable_context.view_box = mutable_context.view_port;
  }
  float resolved;
  if (!resolve_serval_length(&length, &mutable_context, length_type, &resolved))
    return std::numeric_limits<float>::quiet_NaN();
  return resolved;
}

SrSVGBox UnionBox(const SrSVGBox& a, const SrSVGBox& b) {
  const float left = std::min(a.left, b.left);
  const float top = std::min(a.top, b.top);
  const float right = std::max(a.left + a.width, b.left + b.width);
  const float bottom = std::max(a.top + a.height, b.top + b.height);
  return SrSVGBox{left, top, right - left, bottom - top};
}

bool IsStandardFilterInput(const std::string& input) {
  return input == "SourceGraphic" || input == "SourceAlpha" ||
         input == "BackgroundImage" || input == "BackgroundAlpha" ||
         input == "FillPaint" || input == "StrokePaint";
}

const SrSVGBox* FindResultRegion(const canvas::SrFilterModel& model,
                                 const std::string& name) {
  // A later primitive can reuse a result name. Search the bounded, already
  // published primitives from newest to oldest.
  for (auto it = model.primitives.rbegin(); it != model.primitives.rend();
       ++it) {
    if (it->result == name)
      return &it->subregion;
  }
  return nullptr;
}

SrSVGBox DefaultPrimitiveRegion(
    const canvas::SrFilterModel& model,
    const canvas::SrFilterPrimitiveModel& primitive) {
  if (primitive.type == canvas::SrFilterPrimitiveType::kFlood ||
      IsStandardFilterInput(primitive.input) ||
      IsStandardFilterInput(primitive.input2))
    return model.region;
  const SrSVGBox* first = FindResultRegion(model, primitive.input);
  const SrSVGBox* second = primitive.input2.empty()
                               ? nullptr
                               : FindResultRegion(model, primitive.input2);
  if (second)
    return first ? UnionBox(*first, *second) : *second;
  return first ? *first : model.region;
}

std::string ResolveResultName(const SrSVGFilterPrimitive& primitive,
                              size_t index) {
  if (!primitive.result().empty()) {
    return primitive.result();
  }
  return "__serval_filter_result_" + std::to_string(index);
}

}  // namespace

SrSVGBox SrSVGFilterPrimitive::ResolveRegion(
    const SrSVGBox& bounds, const SrSVGBox& defaults,
    const SrSVGRenderContext& context,
    SrSVGObjectBoundingBoxUnitType units) const {
  if (!x_ && !y_ && !width_ && !height_ && !HasAnimations())
    return defaults;
  const bool relative = units == SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX;
  auto local = context;
  if (relative)
    local.view_port = local.view_box = {0, 0, 1, 1};

  // Convert the computed input region back to primitiveUnits for sampling.
  // Positions include the object origin, whereas sizes only use its extent.
  auto resolve = [&](const char* name, const std::optional<SrSVGLength>& length,
                     SrSVGLengthType axis, float initial, float offset,
                     float extent) {
    if (!relative) {
      offset = 0;
      extent = 1;
    }
    float value;
    if (length) {
      if (!resolve_serval_length(&*length, &local, axis, &value))
        return std::numeric_limits<float>::quiet_NaN();
    } else {
      if (!HasAnimations() || extent <= 0)
        return initial;
      const float base = (initial - offset) / extent;
      value = SampleLength(name, base, local, axis);
      if (value == base)
        return initial;
    }
    return offset + value * extent;
  };
  return {resolve("x", x_, SR_SVG_LENGTH_TYPE_HORIZONTAL, defaults.left,
                  bounds.left, bounds.width),
          resolve("y", y_, SR_SVG_LENGTH_TYPE_VERTICAL, defaults.top,
                  bounds.top, bounds.height),
          resolve("width", width_, SR_SVG_LENGTH_TYPE_HORIZONTAL,
                  defaults.width, 0, bounds.width),
          resolve("height", height_, SR_SVG_LENGTH_TYPE_VERTICAL,
                  defaults.height, 0, bounds.height)};
}

bool SrSVGFilter::ParseAndSetAttribute(const char* name, const char* value) {
  if (strcmp(name, "x") == 0) {
    return ParseLengthAttribute(value, x_);
  } else if (strcmp(name, "y") == 0) {
    return ParseLengthAttribute(value, y_);
  } else if (strcmp(name, "width") == 0) {
    return ParseLengthAttribute(value, width_);
  } else if (strcmp(name, "height") == 0) {
    return ParseLengthAttribute(value, height_);
  } else if (strcmp(name, "filterUnits") == 0) {
    if (strcmp(value, "userSpaceOnUse") == 0) {
      filter_units_ = SR_SVG_OBB_UNIT_TYPE_USER_SPACE_ON_USE;
    } else if (strcmp(value, "objectBoundingBox") == 0) {
      filter_units_ = SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX;
    }
  } else if (strcmp(name, "primitiveUnits") == 0) {
    if (strcmp(value, "userSpaceOnUse") == 0) {
      primitive_units_ = SR_SVG_OBB_UNIT_TYPE_USER_SPACE_ON_USE;
    } else if (strcmp(value, "objectBoundingBox") == 0) {
      primitive_units_ = SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX;
    }
  } else {
    return SrSVGContainer::ParseAndSetAttribute(name, value);
  }
  return true;
}

SrSVGBox SrSVGFilter::ResolveFilterRegion(
    const SrSVGBox& object_bounds, const SrSVGRenderContext& context) const {
  float x = ResolveUnitLength(x_, context, SR_SVG_LENGTH_TYPE_HORIZONTAL,
                              filter_units_);
  float y = ResolveUnitLength(y_, context, SR_SVG_LENGTH_TYPE_VERTICAL,
                              filter_units_);
  float width = ResolveUnitLength(width_, context,
                                  SR_SVG_LENGTH_TYPE_HORIZONTAL, filter_units_);
  float height = ResolveUnitLength(height_, context,
                                   SR_SVG_LENGTH_TYPE_VERTICAL, filter_units_);

  if (filter_units_ == SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX) {
    x = object_bounds.left + x * object_bounds.width;
    y = object_bounds.top + y * object_bounds.height;
    width *= object_bounds.width;
    height *= object_bounds.height;
  }

  return SrSVGBox{x, y, width, height};
}

bool SrSVGFilter::BuildFilterModel(const SrSVGBox& object_bounds,
                                   bool has_object_bounds,
                                   const SrSVGRenderContext& context,
                                   canvas::SrFilterModel* model) const {
  if (!model ||
      children().size() > parser::SrSVGTraversalState::kMaxFilterPrimitives) {
    return false;
  }
  if (!has_object_bounds &&
      (filter_units_ == SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX ||
       primitive_units_ == SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX)) {
    return false;
  }

  model->region = ResolveFilterRegion(object_bounds, context);
  model->primitives.clear();
  if (model->region.width <= 0.f || model->region.height <= 0.f) {
    return std::isfinite(model->region.left) &&
           std::isfinite(model->region.top) &&
           std::isfinite(model->region.width) &&
           std::isfinite(model->region.height);
  }
  if (!serval_svg_valid_box(&model->region))
    return false;

  for (auto* child : children()) {
    if (!child) {
      continue;
    }
    switch (child->Tag()) {
      case SrSVGTag::kFeGaussianBlur:
      case SrSVGTag::kFeOffset:
      case SrSVGTag::kFeColorMatrix:
      case SrSVGTag::kFeComposite:
      case SrSVGTag::kFeBlend:
      case SrSVGTag::kFeFlood:
        break;
      default:
        continue;
    }
    auto* primitive = static_cast<SrSVGFilterPrimitive*>(child);

    canvas::SrFilterPrimitiveModel primitive_model;
    if (!primitive->input().empty()) {
      primitive_model.input = primitive->input();
    } else if (model->primitives.empty()) {
      primitive_model.input = "SourceGraphic";
    } else {
      primitive_model.input = model->primitives.back().result;
    }
    primitive_model.result =
        ResolveResultName(*primitive, model->primitives.size());

    switch (child->Tag()) {
      case SrSVGTag::kFeGaussianBlur: {
        auto* blur = static_cast<SrSVGFeGaussianBlur*>(child);
        primitive_model.type = canvas::SrFilterPrimitiveType::kGaussianBlur;
        primitive_model.std_deviation_x =
            primitive_units_ == SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX
                ? blur->std_deviation_x() * object_bounds.width
                : blur->std_deviation_x();
        primitive_model.std_deviation_y =
            primitive_units_ == SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX
                ? blur->std_deviation_y() * object_bounds.height
                : blur->std_deviation_y();
        if (!std::isfinite(primitive_model.std_deviation_x) ||
            !std::isfinite(primitive_model.std_deviation_y) ||
            primitive_model.std_deviation_x >
                parser::SrSVGTraversalState::kMaxBlurSigma ||
            primitive_model.std_deviation_y >
                parser::SrSVGTraversalState::kMaxBlurSigma)
          return false;
        break;
      }
      case SrSVGTag::kFeOffset: {
        auto* offset = static_cast<SrSVGFeOffset*>(child);
        primitive_model.type = canvas::SrFilterPrimitiveType::kOffset;
        primitive_model.dx =
            primitive_units_ == SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX
                ? offset->dx() * object_bounds.width
                : offset->dx();
        primitive_model.dy =
            primitive_units_ == SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX
                ? offset->dy() * object_bounds.height
                : offset->dy();
        if (!std::isfinite(primitive_model.dx) ||
            !std::isfinite(primitive_model.dy))
          return false;
        break;
      }
      case SrSVGTag::kFeColorMatrix: {
        auto* color_matrix = static_cast<SrSVGFeColorMatrix*>(child);
        primitive_model.type = canvas::SrFilterPrimitiveType::kColorMatrix;
        primitive_model.color_matrix_type = color_matrix->type();
        primitive_model.color_matrix_values = color_matrix->values();
        break;
      }
      case SrSVGTag::kFeComposite: {
        auto* composite = static_cast<SrSVGFeComposite*>(child);
        primitive_model.type = canvas::SrFilterPrimitiveType::kComposite;
        primitive_model.input2 = composite->input2();
        primitive_model.composite_operator = composite->composite_operator();
        primitive_model.k1 = composite->k1();
        primitive_model.k2 = composite->k2();
        primitive_model.k3 = composite->k3();
        primitive_model.k4 = composite->k4();
        break;
      }
      case SrSVGTag::kFeBlend: {
        auto* blend = static_cast<SrSVGFeBlend*>(child);
        primitive_model.type = canvas::SrFilterPrimitiveType::kBlend;
        primitive_model.input2 = blend->input2();
        primitive_model.blend_mode = blend->mode();
        break;
      }
      case SrSVGTag::kFeFlood: {
        auto* flood = static_cast<SrSVGFeFlood*>(child);
        primitive_model.type = canvas::SrFilterPrimitiveType::kFlood;
        primitive_model.flood_opacity = flood->flood_opacity();
        if (flood->flood_color() &&
            flood->flood_color()->type == SERVAL_PAINT_COLOR &&
            flood->flood_color()->content.color.type == SERVAL_COLOR) {
          primitive_model.flood_color =
              flood->flood_color()->content.color.color;
        }
        break;
      }
      default:
        continue;
    }

    primitive_model.subregion = primitive->ResolveRegion(
        object_bounds, DefaultPrimitiveRegion(*model, primitive_model), context,
        primitive_units_);
    const auto& region = primitive_model.subregion;
    if (!std::isfinite(region.left + region.width) ||
        !std::isfinite(region.top + region.height) || region.width < 0.f ||
        region.height < 0.f)
      return false;
    model->primitives.push_back(std::move(primitive_model));
  }
  return true;
}

}  // namespace element
}  // namespace svg
}  // namespace serval
