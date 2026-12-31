// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_ELEMENT_SRSVGSVG_H_
#define SVG_INCLUDE_ELEMENT_SRSVGSVG_H_

#include <memory>
#include <optional>
#include <string>

#include "SrSVGContainer.h"
#include "SrSVGNode.h"
#include "SrSVGTypes.h"

namespace serval {
namespace svg {
namespace element {

class SrSVGSVG : public SrSVGContainer {
 public:
  SrSVGSVG(SrSVGTag tag);
  ~SrSVGSVG();

  bool ParseAndSetAttribute(const char* name, const char* value) override;
  static SrSVGSVG* Make() { return new SrSVGSVG(SrSVGTag::kSvg); }
  inline SrSVGBox viewBox() const { return this->view_box_; }
  SrSVGBox ResolveImplicitViewport(float dpi) const;
  SrSVGBox DefinitionViewBox(const SrSVGRenderContext& context) const;
  inline SrSVGPreserveAspectRatio preserveAspectRatio() const {
    return preserve_aspect_radio_;
  }
  std::unique_ptr<canvas::Path> AsPath(
      canvas::PathFactory* factory, SrSVGRenderContext* context,
      bool include_transform = true) const override;

 private:
  std::unique_ptr<canvas::Path> AsClipPath(canvas::PathFactory* factory,
                                           SrSVGRenderContext* context,
                                           SrSVGFillRule rule) const override;
  std::unique_ptr<canvas::Path> ViewportPath(
      canvas::PathFactory* factory, SrSVGRenderContext* context,
      bool include_transform, std::optional<SrSVGFillRule> rule) const;
  struct ViewportMapping {
    SrSVGBox viewport;
    float element[6];
    float content[6];
  };
  bool ResolveMapping(SrSVGRenderContext& context, canvas::PathFactory* factory,
                      ViewportMapping& mapping) const;
  bool ApplyTransform(canvas::SrCanvas* canvas,
                      SrSVGRenderContext& context) const override;
  SrSVGBox ResolveViewport(const SrSVGRenderContext& parent) const;
  SrSVGBox UserSpace(const SrSVGBox& viewport) const;
  SrSVGPreserveAspectRatio preserve_aspect_radio_;
  void ClearAnimatedAttribute(const std::string& name) override;
  bool has_view_box_{false};
  SrSVGBox view_box_;
  std::optional<SrSVGLength> width_, height_;
  bool parsing_style_{false};
  bool has_css_transform_{false};
  float css_transform_[6]{1.f, 0.f, 0.f, 1.f, 0.f, 0.f};
};

}  // namespace element
}  // namespace svg
}  // namespace serval

#endif  // SVG_INCLUDE_ELEMENT_SRSVGSVG_H_
