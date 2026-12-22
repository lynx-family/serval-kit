// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGContainer.h"

#include <utility>

#include "parser/SrSVGTraversalState.h"

namespace serval {
namespace svg {
namespace element {

namespace {

bool IsContainerTag(SrSVGTag tag) {
  switch (tag) {
    case SrSVGTag::kSvg:
    case SrSVGTag::kG:
    case SrSVGTag::kDefs:
    case SrSVGTag::kClipPath:
    case SrSVGTag::kMask:
    case SrSVGTag::kMarker:
    case SrSVGTag::kFilter:
    case SrSVGTag::kPattern:
    case SrSVGTag::kLinearGradient:
    case SrSVGTag::kRadialGradient:
      return true;
    default:
      return false;
  }
}

}  // namespace

SrSVGContainer* SrSVGNodeBase::AsContainer() {
  return IsContainerTag(Tag()) ? static_cast<SrSVGContainer*>(this) : nullptr;
}

bool SrSVGContainer::ParseAndSetAttribute(const char* name, const char* value) {
  return SrSVGNode::ParseAndSetAttribute(name, value);
}

void SrSVGContainer::OnRender(canvas::SrCanvas* canvas,
                              SrSVGRenderContext& context) {
  PaintChildren(canvas, context, nullptr);
}

void SrSVGContainer::PaintChildren(canvas::SrCanvas* canvas,
                                   SrSVGRenderContext& context,
                                   Selection* selection) {
  const float group_opacity =
      opacity_ ? SrSVGNode::ClampOpacity(opacity_.value_or(1.f)) : 1.f;
  if (opacity_ && group_opacity <= 0.f) {
    return;
  }
  parser::SrSVGOffscreenScope opacity_budget(context);
  const bool has_opacity_layer =
      opacity_ && group_opacity < 1.f && opacity_budget.Reserve(*canvas, 1) &&
      canvas->TryBeginOpacityLayer(nullptr, group_opacity);
  if (!selection) {
    for (auto* child : children_)
      RenderChild(canvas, context, child);
  } else {
    auto* child = children_[selection->path[selection->depth]];
    if (selection->depth + 1 == selection->path.size()) {
      RenderChild(canvas, context, child);
      selection->rendered = true;
    } else if (auto* container = child->AsContainer()) {
      ScopedRenderInheritance inheritance(*container, *this, context);
      selection->rendered = container->RenderChildPathAt(
          canvas, context, selection->path, selection->depth + 1);
    }
  }
  if (has_opacity_layer) {
    canvas->EndOpacityLayer();
  }
}

void SrSVGContainer::RenderChild(canvas::SrCanvas* canvas,
                                 SrSVGRenderContext& context,
                                 SrSVGNodeBase* child) {
  if (!child || !child->IsSVGNode()) {
    return;
  }
  ScopedRenderInheritance inheritance(*static_cast<SrSVGNode*>(child), *this,
                                      context);
  child->Render(canvas, context);
}

size_t SrSVGContainer::ChildCount() const {
  return children_.size();
}

bool SrSVGContainer::RenderChildAt(canvas::SrCanvas* canvas,
                                   SrSVGRenderContext& context, size_t index) {
  return RenderChildPathAt(canvas, context, {index});
}

bool SrSVGContainer::RenderChildPathAt(canvas::SrCanvas* canvas,
                                       SrSVGRenderContext& context,
                                       const std::vector<size_t>& path,
                                       size_t depth) {
  if (depth >= path.size() || path[depth] >= children_.size())
    return false;
  auto* child = children_[path[depth]];
  if (!child || !child->IsSVGNode())
    return false;

  // Change only the source content. Ancestor masks (including their full
  // definition subtree), filters, transforms and opacity use normal rendering.
  Selection selection{path, depth};
  RenderWithContent(
      canvas, context,
      [](SrSVGNodeBase& node, canvas::SrCanvas* c, SrSVGRenderContext& ctx,
         void* data) {
        static_cast<SrSVGContainer&>(node).PaintChildren(
            c, ctx, static_cast<Selection*>(data));
      },
      &selection);
  return selection.rendered;
}

std::unique_ptr<canvas::Path> SrSVGContainer::AsPath(
    canvas::PathFactory* path_factory, SrSVGRenderContext* context,
    bool include_transform) const {
  return ChildrenPath(
      path_factory, context, include_transform,
      Tag() == SrSVGTag::kClipPath ? std::optional(clip_rule()) : std::nullopt);
}

std::unique_ptr<canvas::Path> SrSVGContainer::AsClipPath(
    canvas::PathFactory* factory, SrSVGRenderContext* context,
    SrSVGFillRule rule) const {
  return ChildrenPath(factory, context, true, InheritClipRule(rule));
}

std::unique_ptr<canvas::Path> SrSVGContainer::ChildrenPath(
    canvas::PathFactory* path_factory, SrSVGRenderContext* context,
    bool include_transform, std::optional<SrSVGFillRule> clip_rule) const {
  parser::SrSVGRenderScope scope(context);
  if (!path_factory || !context || !scope)
    return nullptr;
  std::unique_ptr<canvas::Path> path = path_factory->CreateMutable();
  if (!path)
    return nullptr;
  for (SrSVGNodeBase* child : children_) {
    parser::SrSVGRenderScope child_scope(context);
    if (!child_scope)
      break;
    if (child) {
      auto child_path = ChildPath(child, path_factory, context, clip_rule);
      if (child_path) {
        if (clip_rule)
          path_factory->UnionClipPath(path.get(), std::move(child_path));
        else
          path_factory->Op(path.get(), child_path.get(), canvas::OP::UNION);
      }
    }
  }
  if (include_transform && path) {
    float xform[6];
    ResolvedTransform(xform, *context, path_factory);
    path->Transform(xform);
  }
  return path;
}

void SrSVGContainer::AppendChild(SrSVGNodeBase* node) {
  children_.push_back(node);
}

SrSVGContainer::~SrSVGContainer() = default;

bool SrSVGContainer::HasChildren() const {
  return !children_.empty();
}

}  // namespace element
}  // namespace svg
}  // namespace serval
