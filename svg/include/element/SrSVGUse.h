// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_ELEMENT_SRSVGUSE_H_
#define SVG_INCLUDE_ELEMENT_SRSVGUSE_H_

#include <memory>
#include <optional>
#include <string>

#include "SrSVGShape.h"

namespace serval {
namespace svg {
namespace element {

class SrSVGUse : public SrSVGNode {
 public:
  static SrSVGUse* Make() { return new SrSVGUse(); }
  bool ParseAndSetAttribute(const char* name, const char* value) override;
  using SrSVGNode::OnPrepareToRender;
  void OnRender(canvas::SrCanvas* canvas, SrSVGRenderContext& context) override;
  bool HasChildren() const override;
  void AppendChild(SrSVGNodeBase*) override;
  std::unique_ptr<canvas::Path> AsPath(
      canvas::PathFactory* path_factory, SrSVGRenderContext* context,
      bool include_transform = true) const override;

  const std::string& href() const { return href_; }
  const SrSVGLength& x() const { return x_; }
  const SrSVGLength& y() const { return y_; }
  const SrSVGLength& width() const { return width_; }
  const SrSVGLength& height() const { return height_; }

 private:
  std::unique_ptr<canvas::Path> AsClipPath(canvas::PathFactory* factory,
                                           SrSVGRenderContext* context,
                                           SrSVGFillRule rule) const override;
  std::unique_ptr<canvas::Path> InstancePath(
      canvas::PathFactory* factory, SrSVGRenderContext* context,
      bool include_transform, std::optional<SrSVGFillRule> clip_rule) const;
  bool ApplyTransform(canvas::SrCanvas* canvas,
                      SrSVGRenderContext& context) const override;
  bool InstanceTransform(float (&out)[6], const SrSVGRenderContext& context,
                         canvas::PathFactory* factory) const;
  void renderRealNode(SrSVGNodeBase* node, canvas::SrCanvas* canvas,
                      SrSVGRenderContext& context);

 private:
  SrSVGUse() : SrSVGNode(SrSVGTag::kUse) {}
  std::string href_;
  SrSVGLength x_{0}, y_{0}, width_{0}, height_{0};
};

}  // namespace element
}  // namespace svg
}  // namespace serval

#endif  // SVG_INCLUDE_ELEMENT_SRSVGUSE_H_
