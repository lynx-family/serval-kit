// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGSVG.h"

#include "element/SrSVGContainer.h"
#include "element/SrSVGTypes.h"
#include "utils/SrSVGLog.h"
#include "utils/SrSVGPatternUtils.h"

namespace serval {
namespace svg {
namespace element {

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

bool SrSVGSVG::ResolveMapping(SrSVGRenderContext& context,
                              canvas::PathFactory* factory,
                              ViewportMapping& mapping) const {
  mapping.viewport = ResolveViewport(context);
  const auto box = UserSpace(mapping.viewport);
  if (!resolve_serval_view_box_transform(
          &mapping.viewport, &box, preserve_aspect_radio_, mapping.content))
    return false;
  // Keep view_port in host units for offscreen budgets. Geometry queries
  // use a copy and the render scope restores the caller's percentage basis.
  context.view_box = box;
  ResolvedTransform(mapping.element, context, factory);
  if (has_css_transform_) {
    float x = 0, y = 0;
    if (!ResolveTransformOrigin(&x, &y, context, factory) &&
        !authored_parent_) {
      x = box.left + box.width * .5f;
      y = box.top + box.height * .5f;
    }
    float centered[6];
    xform_identity(centered);
    xform_pre_translate(centered, x, y);
    xform_multiply(centered, css_transform_);
    xform_pre_translate(centered, -x, -y);
    if (!ComposeAffineTransform(centered, mapping.element, mapping.element))
      return ComposeAffineTransform(css_transform_, mapping.element,
                                    mapping.element);
  }
  return true;
}

bool SrSVGSVG::ApplyTransform(canvas::SrCanvas* canvas,
                              SrSVGRenderContext& context) const {
  ViewportMapping mapping;
  auto* factory = canvas->PathFactory();
  if (!ResolveMapping(context, factory, mapping))
    return false;
  const auto& viewport = mapping.viewport;
  if (!authored_parent_) {
    // Only the host root initializes the surface. Keep its existing order.
    canvas->SetViewBox(viewport.left, viewport.top, viewport.width,
                       viewport.height);
    canvas->Transform(mapping.content);
    canvas->Transform(mapping.element);
    return true;
  }
  if (!factory)
    return false;
  auto clip = factory->CreateRect(viewport.left, viewport.top, 0, 0,
                                  viewport.width, viewport.height);
  if (!clip)
    return false;
  // A nested SVG moves as a unit, including the viewport clip.
  canvas->Transform(mapping.element);
  canvas->ClipPath(clip.get(), SR_SVG_FILL);
  canvas->Transform(mapping.content);
  return true;
}

std::unique_ptr<canvas::Path> SrSVGSVG::AsPath(canvas::PathFactory* factory,
                                               SrSVGRenderContext* context,
                                               bool include_transform) const {
  return ViewportPath(factory, context, include_transform, std::nullopt);
}

std::unique_ptr<canvas::Path> SrSVGSVG::AsClipPath(canvas::PathFactory* factory,
                                                   SrSVGRenderContext* context,
                                                   SrSVGFillRule rule) const {
  return ViewportPath(factory, context, true, InheritClipRule(rule));
}

std::unique_ptr<canvas::Path> SrSVGSVG::ViewportPath(
    canvas::PathFactory* factory, SrSVGRenderContext* context,
    bool include_transform, std::optional<SrSVGFillRule> rule) const {
  if (!include_transform || !authored_parent_)
    return ChildrenPath(factory, context, include_transform, rule);
  if (!context || !factory)
    return nullptr;
  auto local = *context;
  ViewportMapping mapping;
  if (!ResolveMapping(local, factory, mapping))
    return nullptr;
  auto path = ChildrenPath(factory, &local, false, rule);
  if (!path || !ComposeAffineTransform(mapping.element, mapping.content,
                                       mapping.content))
    return nullptr;
  path->Transform(mapping.content);
  return path;
}

}  // namespace element
}  // namespace svg
}  // namespace serval
