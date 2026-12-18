// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGSVG.h"

#include <algorithm>
#include <cmath>

#include "element/SrSVGContainer.h"
#include "element/SrSVGTypes.h"
#include "parser/SrSVGTraversalState.h"
#include "utils/SrFloatComparison.h"
#include "utils/SrSVGLog.h"

namespace serval {
namespace svg {
namespace element {

namespace {

void ApplyOriginWrappedTransform(canvas::SrCanvas* canvas,
                                 const float (&transform)[6], float origin_x,
                                 float origin_y) {
  float centered[6];
  xform_identity(centered);
  xform_pre_translate(centered, origin_x, origin_y);
  xform_multiply(centered, transform);
  xform_pre_translate(centered, -origin_x, -origin_y);
  if (std::all_of(centered, centered + 6,
                  [](float value) { return std::isfinite(value); })) {
    canvas->Transform(centered);
  } else {
    canvas->Transform(transform);
  }
}

void ResolveRootCssOrigin(const SrSVGSVG& svg, SrSVGRenderContext& context,
                          canvas::PathFactory* path_factory, float* x,
                          float* y) {
  if (svg.ResolveTransformOrigin(x, y, context, path_factory)) {
    return;
  }
  *x = context.view_box.left + context.view_box.width * 0.5f;
  *y = context.view_box.top + context.view_box.height * 0.5f;
}

}  // namespace

SrSVGSVG::SrSVGSVG(SrSVGTag tag)
    : SrSVGContainer(tag),
      preserve_aspect_radio_(make_default_preserve_aspect_radio()),
      view_box_{0.f, 0.f, 0.f, 0.f} {}

bool SrSVGSVG::ParseAndSetAttribute(const char* name, const char* value) {
  if (strcmp(name, "viewBox") == 0) {
    if (!parse_serval_view_box(value, &view_box_))
      return false;
    has_view_box_ = true;
    LOGV("viewBox =[%f, %f, %f, %f]", view_box_.left, view_box_.top,
         view_box_.width, view_box_.height);
    return true;
  } else if (strcmp(name, "width") == 0 || strcmp(name, "height") == 0) {
    auto& length = strcmp(name, "width") == 0 ? width_ : height_;
    return ParseLengthAttribute(value, length, LengthRange::kNonNegative);
  } else if (strcmp(name, "preserveAspectRatio") == 0) {
    if (!parse_serval_preserve_aspect_ratio(value, &preserve_aspect_radio_))
      return false;
    LOGV("preserveAspectRatio =[%f, %f, %f]", preserve_aspect_radio_.scale,
         preserve_aspect_radio_.align_x, preserve_aspect_radio_.align_y);
    return true;
  } else if (strcmp(name, "style") == 0) {
    parsing_style_ = true;
    ParseStyle(value);
    parsing_style_ = false;
    return true;
  } else if (strcmp(name, "transform") == 0 && parsing_style_) {
    if (!TryParseTransform(value, css_transform_))
      return false;
    has_css_transform_ = true;
    return true;
  }
  return SrSVGContainer::ParseAndSetAttribute(name, value);
}

SrSVGSVG::~SrSVGSVG() = default;

void SrSVGSVG::ClearAnimatedAttribute(const std::string& name) {
  if (name == "viewBox") {
    view_box_ = {};
    has_view_box_ = false;
  } else if (name == "width") {
    width_.reset();
  } else if (name == "height") {
    height_.reset();
  } else {
    SrSVGContainer::ClearAnimatedAttribute(name);
  }
}

SrSVGBox SrSVGSVG::ResolveImplicitViewport(float dpi) const {
  if (has_view_box_)
    return view_box_;
  SrSVGRenderContext context{};
  context.dpi = dpi;
  SrSVGBox viewport{};
  if (!width_ || !height_ ||
      !resolve_serval_length(&*width_, &context, SR_SVG_LENGTH_TYPE_HORIZONTAL,
                             &viewport.width) ||
      !resolve_serval_length(&*height_, &context, SR_SVG_LENGTH_TYPE_VERTICAL,
                             &viewport.height))
    return {};
  return viewport;
}

SrSVGBox SrSVGSVG::ResolveViewport(const SrSVGRenderContext& parent) const {
  // The host sizes the root. Nested SVGs default to 100% of the parent
  // user space on each axis, before applying their own viewBox transform.
  if (!authored_parent_)
    return parent.view_port;
  SrSVGBox viewport{0, 0, parent.view_box.width, parent.view_box.height};
  if ((width_ &&
       !resolve_serval_length(&*width_, &parent, SR_SVG_LENGTH_TYPE_HORIZONTAL,
                              &viewport.width)) ||
      (height_ &&
       !resolve_serval_length(&*height_, &parent, SR_SVG_LENGTH_TYPE_VERTICAL,
                              &viewport.height)))
    return {};
  return viewport;
}

SrSVGBox SrSVGSVG::UserSpace(const SrSVGBox& viewport) const {
  return has_view_box_ ? view_box_
                       : SrSVGBox{0, 0, viewport.width, viewport.height};
}

SrSVGBox SrSVGSVG::DefinitionViewBox(const SrSVGRenderContext& context) const {
  // A resource may be sampled before traversal, or painted by a consumer
  // in a different subtree. Follow only the viewport chain it depends on.
  if (has_view_box_)
    return view_box_;
  return UserSpace(ResolveViewport(DefinitionContext(context)));
}

bool SrSVGSVG::OnPrepareToRender(canvas::SrCanvas* canvas,
                                 SrSVGRenderContext& context) const {
  const auto viewport = ResolveViewport(context);
  const auto box = UserSpace(viewport);
  float xform[6];
  if (!resolve_serval_view_box_transform(&viewport, &box,
                                         preserve_aspect_radio_, xform))
    return false;
  if (!authored_parent_) {
    // SetViewBox also clears the backing surface on iOS and Skity.
    canvas->SetViewBox(viewport.left, viewport.top, viewport.width,
                       viewport.height);
  } else {
    auto* factory = canvas->PathFactory();
    if (!factory)
      return false;
    auto clip = factory->CreateRect(viewport.left, viewport.top, 0, 0,
                                    viewport.width, viewport.height);
    if (!clip)
      return false;
    canvas->ClipPath(clip.get(), SR_SVG_FILL);
  }
  // Keep view_port in host units for offscreen budgets. The enclosing
  // render scope restores the parent's percentage basis on exit.
  context.view_box = box;
  canvas->Transform(xform);
  return true;
}

void SrSVGSVG::OnRender(canvas::SrCanvas* canvas, SrSVGRenderContext& context) {
  if (has_css_transform_) {
    float origin_x = 0.f;
    float origin_y = 0.f;
    ResolveRootCssOrigin(*this, context, canvas->PathFactory(), &origin_x,
                         &origin_y);
    ApplyOriginWrappedTransform(canvas, css_transform_, origin_x, origin_y);
  }
  SrSVGContainer::OnRender(canvas, context);
}

bool SrSVGSVG::RenderChildAt(canvas::SrCanvas* canvas,
                             SrSVGRenderContext& context, size_t index) {
  parser::SrSVGViewBoxScope view_box_scope(context);
  canvas->Save();
  canvas->SetRenderContext(&context);
  if (!OnPrepareToRender(canvas, context)) {
    canvas->Restore();
    return false;
  }
  if (has_css_transform_) {
    float origin_x = 0.f;
    float origin_y = 0.f;
    ResolveRootCssOrigin(*this, context, canvas->PathFactory(), &origin_x,
                         &origin_y);
    ApplyOriginWrappedTransform(canvas, css_transform_, origin_x, origin_y);
  }
  bool rendered = SrSVGContainer::RenderChildAt(canvas, context, index);
  canvas->Restore();
  return rendered;
}

bool SrSVGSVG::RenderChildPathAt(canvas::SrCanvas* canvas,
                                 SrSVGRenderContext& context,
                                 const std::vector<size_t>& path,
                                 size_t depth) {
  parser::SrSVGViewBoxScope view_box_scope(context);
  canvas->Save();
  canvas->SetRenderContext(&context);
  if (!OnPrepareToRender(canvas, context)) {
    canvas->Restore();
    return false;
  }
  if (has_css_transform_) {
    float origin_x = 0.f;
    float origin_y = 0.f;
    ResolveRootCssOrigin(*this, context, canvas->PathFactory(), &origin_x,
                         &origin_y);
    ApplyOriginWrappedTransform(canvas, css_transform_, origin_x, origin_y);
  }
  bool rendered =
      SrSVGContainer::RenderChildPathAt(canvas, context, path, depth);
  canvas->Restore();
  return rendered;
}

}  // namespace element
}  // namespace svg
}  // namespace serval
