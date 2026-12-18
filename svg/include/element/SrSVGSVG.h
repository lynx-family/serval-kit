// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_ELEMENT_SRSVGSVG_H_
#define SVG_INCLUDE_ELEMENT_SRSVGSVG_H_

#include <optional>
#include <string>
#include <vector>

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
  bool RenderChildAt(canvas::SrCanvas* canvas, SrSVGRenderContext& context,
                     size_t index) override;
  bool RenderChildPathAt(canvas::SrCanvas* canvas, SrSVGRenderContext& context,
                         const std::vector<size_t>& path,
                         size_t depth = 0) override;

 protected:
  bool OnPrepareToRender(canvas::SrCanvas* canvas,
                         SrSVGRenderContext& context) const override;
  void OnRender(canvas::SrCanvas* canvas, SrSVGRenderContext& context) override;

 private:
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
