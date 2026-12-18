// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGContainer.h"

#include "parser/SrSVGTraversalState.h"

namespace serval {
namespace svg {
namespace element {

namespace {

// Full and partial traversal need the same isolation and offscreen budget.
class GroupOpacityScope {
 public:
  GroupOpacityScope(canvas::SrCanvas* canvas, const SrSVGRenderContext& context,
                    float opacity)
      : budget_(context) {
    if (opacity < 1.f && budget_.Reserve(*canvas, 1) &&
        canvas->TryBeginOpacityLayer(nullptr, opacity))
      canvas_ = canvas;
  }
  ~GroupOpacityScope() {
    if (canvas_)
      canvas_->EndOpacityLayer();
  }

 private:
  parser::SrSVGOffscreenScope budget_;
  canvas::SrCanvas* canvas_{nullptr};
};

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
  RenderChildren(canvas, context, nullptr, 0);
}

bool SrSVGContainer::RenderChildren(canvas::SrCanvas* canvas,
                                    SrSVGRenderContext& context,
                                    const size_t* path, size_t count) {
  const float opacity = ClampOpacity(opacity_.value_or(1.f));
  if (opacity <= 0.f || (path && *path >= children_.size()))
    return false;
  float xform[6];
  ResolvedTransform(xform, context, canvas->PathFactory());
  canvas->Transform(xform);
  GroupOpacityScope layer(canvas, context, opacity);
  if (!path) {
    for (auto* child : children_)
      RenderChild(canvas, context, child);
    return true;
  }
  auto* child = children_[*path];
  if (count == 1) {
    RenderChild(canvas, context, child);
    return true;
  }
  auto* container = child ? child->AsContainer() : nullptr;
  if (!container)
    return false;
  ScopedInheritance inheritance(*container, *this, context);
  return container->RenderInternal(canvas, context, path + 1, count - 1);
}

void SrSVGContainer::RenderChild(canvas::SrCanvas* canvas,
                                 SrSVGRenderContext& context,
                                 SrSVGNodeBase* child) {
  if (!child || !child->IsSVGNode()) {
    return;
  }
  ScopedInheritance inheritance(*static_cast<SrSVGNode*>(child), *this,
                                context);
  child->Render(canvas, context);
}

size_t SrSVGContainer::ChildCount() const {
  return children_.size();
}

bool SrSVGContainer::RenderChildAt(canvas::SrCanvas* canvas,
                                   SrSVGRenderContext& context, size_t index) {
  return RenderSelection(canvas, context, &index, 1);
}

bool SrSVGContainer::RenderChildPathAt(canvas::SrCanvas* canvas,
                                       SrSVGRenderContext& context,
                                       const std::vector<size_t>& path,
                                       size_t depth) {
  return depth < path.size() &&
         RenderSelection(canvas, context, path.data() + depth,
                         path.size() - depth);
}

bool SrSVGContainer::RenderSelection(canvas::SrCanvas* canvas,
                                     SrSVGRenderContext& context,
                                     const size_t* path, size_t count) {
  if (!canvas || !count || *path >= children_.size())
    return false;
  if (context.traversal_state)
    return RenderInternal(canvas, context, path, count);

  // Direct callers can bypass SrSVGDOM::RenderFrame. References and masks
  // still need one traversal state shared across the selected subtree.
  parser::SrSVGTraversalState state;
  struct ResetTraversal {
    SrSVGRenderContext& context;
    ~ResetTraversal() { context.traversal_state = nullptr; }
  } reset{context};
  context.traversal_state = &state;
  return RenderInternal(canvas, context, path, count);
}

std::unique_ptr<canvas::Path> SrSVGContainer::AsPath(
    canvas::PathFactory* path_factory, SrSVGRenderContext* context,
    bool include_transform) const {
  parser::SrSVGRenderScope scope(context);
  if (!path_factory || !context || !scope)
    return nullptr;
  // Direct clip queries can bypass SrSVGDOM::Render. Share a temporary
  // traversal state with nested groups and use instances in that case.
  if (Tag() == SrSVGTag::kClipPath && !context->traversal_state) {
    auto state = std::make_unique<parser::SrSVGTraversalState>();
    auto local = *context;
    local.traversal_state = state.get();
    return AsPath(path_factory, &local, include_transform);
  }
  std::unique_ptr<canvas::Path> path = path_factory->CreateMutable();
  if (!path)
    return nullptr;
  for (SrSVGNodeBase* child : children_) {
    parser::SrSVGRenderScope child_scope(context);
    if (!child_scope)
      break;
    if (auto child_path = ChildPath(child, path_factory, context))
      path_factory->Op(path.get(), child_path.get(), canvas::OP::UNION);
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
