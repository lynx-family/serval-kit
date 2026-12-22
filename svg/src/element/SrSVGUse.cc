// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGUse.h"
#include <cstring>

#include "canvas/SrCanvas.h"
#include "parser/SrSVGTraversalState.h"
#include "utils/SrSVGPatternUtils.h"
#ifdef __ANDROID__
#include <android/log.h>
#endif  // __ANDROID__

namespace serval {
namespace svg {
namespace element {

namespace {

bool IsSupportedUseTarget(SrSVGTag tag) {
  return tag != SrSVGTag::kSvg && tag != SrSVGTag::kMarker;
}

parser::SrSVGTraversalState* GetTraversalState(SrSVGRenderContext& context) {
  return static_cast<parser::SrSVGTraversalState*>(context.traversal_state);
}

parser::SrSVGTraversalState* GetTraversalState(
    const SrSVGRenderContext* context) {
  return context ? static_cast<parser::SrSVGTraversalState*>(
                       context->traversal_state)
                 : nullptr;
}

class UseReferenceScope {
 public:
  UseReferenceScope(parser::SrSVGTraversalState& state, const SrSVGUse& use)
      : state_(state) {
    auto& refs = state_.active_uses;
    for (size_t depth = 0; depth < state_.use_depth; ++depth) {
      if (refs[depth]->href() == use.href()) {
        cycle_ = true;
        return;
      }
    }
    if (state_.use_depth == refs.size())
      return;
    refs[state_.use_depth++] = &use;
    entered_ = true;
  }
  UseReferenceScope(const UseReferenceScope&) = delete;
  UseReferenceScope& operator=(const UseReferenceScope&) = delete;
  ~UseReferenceScope() {
    if (entered_)
      --state_.use_depth;
  }
  explicit operator bool() const { return entered_; }
  bool IsCycle() const { return cycle_; }

 private:
  parser::SrSVGTraversalState& state_;
  bool entered_{false};
  bool cycle_{false};
};

void ReportUseCycle(parser::SrSVGTraversalState* state, const std::string& href,
                    const char* message) {
  if (!state) {
    return;
  }
  state->Report(SR_SVG_DIAGNOSTIC_USE_REFERENCE_CYCLE, message, href.c_str(),
                false);
}

}  // namespace

bool SrSVGUse::ParseAndSetAttribute(const char* name, const char* value) {
  if (strcmp(name, "href") == 0 || strcmp(name, "xlink:href") == 0) {
    // Only local references are supported. Clearing href must also release
    // the old target when the same node is reused.
    href_ = value[0] == '#' ? value + 1 : "";
    return true;
  } else if (strcmp(name, "x") == 0) {
    return ParseLengthAttribute(value, x_);
  } else if (strcmp(name, "y") == 0) {
    return ParseLengthAttribute(value, y_);
  } else if (strcmp(name, "width") == 0) {
    return ParseLengthAttribute(value, width_, LengthRange::kNonNegative);
  } else if (strcmp(name, "height") == 0) {
    return ParseLengthAttribute(value, height_, LengthRange::kNonNegative);
  }
  return SrSVGNode::ParseAndSetAttribute(name, value);
}

void SrSVGUse::AppendChild(SrSVGNodeBase*) {
  // Do nothing, <use> should not append any child.
}

bool SrSVGUse::ApplyTransform(canvas::SrCanvas* canvas,
                              SrSVGRenderContext& context) const {
  float xform[6];
  if (!InstanceTransform(xform, context, canvas->PathFactory()))
    return false;
  canvas->Transform(xform);
  return true;
}

bool SrSVGUse::InstanceTransform(float (&out)[6],
                                 const SrSVGRenderContext& context,
                                 canvas::PathFactory* factory) const {
  float x, y, local[6], translation[6];
  if (!resolve_serval_length(&x_, &context, SR_SVG_LENGTH_TYPE_HORIZONTAL,
                             &x) ||
      !resolve_serval_length(&y_, &context, SR_SVG_LENGTH_TYPE_VERTICAL, &y))
    return false;
  ResolvedTransform(local, context, factory);
  xform_set_translation(translation, x, y);
  return ComposeAffineTransform(local, translation, out);
}

void SrSVGUse::OnRender(canvas::SrCanvas* canvas, SrSVGRenderContext& context) {
  IDMapper* id_mapper = static_cast<IDMapper*>(context.id_mapper);
  auto* traversal_state = GetTraversalState(context);
  if (!id_mapper || href_.empty() || !traversal_state) {
    return;
  }
  UseReferenceScope reference(*traversal_state, *this);
  if (!reference) {
    if (reference.IsCycle())
      ReportUseCycle(traversal_state, href_,
                     "Skipped recursive <use> reference.");
    return;
  }

  auto it = id_mapper->find(href_);
  if (it != id_mapper->end() && it->second) {
    renderRealNode(it->second, canvas, context);
  }
}

std::unique_ptr<canvas::Path> SrSVGUse::AsClipPath(canvas::PathFactory* factory,
                                                   SrSVGRenderContext* context,
                                                   SrSVGFillRule rule) const {
  return InstancePath(factory, context, true, InheritClipRule(rule));
}

std::unique_ptr<canvas::Path> SrSVGUse::AsPath(
    canvas::PathFactory* path_factory, SrSVGRenderContext* context,
    bool include_transform) const {
  return InstancePath(path_factory, context, include_transform, std::nullopt);
}

std::unique_ptr<canvas::Path> SrSVGUse::InstancePath(
    canvas::PathFactory* path_factory, SrSVGRenderContext* context,
    bool include_transform, std::optional<SrSVGFillRule> clip_rule) const {
  parser::SrSVGRenderScope scope(context);
  if (!context || !scope || !path_factory)
    return nullptr;
  const auto* ids = static_cast<const IDMapper*>(context->id_mapper);
  auto* state = GetTraversalState(context);
  if (!ids || href_.empty() || !state)
    return nullptr;
  auto it = ids->find(href_);
  if (it == ids->end() || !it->second ||
      !IsSupportedUseTarget(it->second->Tag()))
    return nullptr;

  std::unique_ptr<canvas::Path> path;
  {
    UseReferenceScope reference(*state, *this);
    if (!reference) {
      if (reference.IsCycle())
        ReportUseCycle(state, href_, "Skipped recursive <use> path expansion.");
      return nullptr;
    }
    path = ChildPath(it->second, path_factory, context, clip_rule);
  }
  // A fill-box transform origin may query this use's local geometry again.
  // Only expansion of the referenced subtree participates in cycle detection.
  if (!path || !include_transform)
    return path;
  float transform[6];
  SrSVGBox bounds;
  if (!InstanceTransform(transform, *context, path_factory) ||
      !TryMapBounds(path->GetBounds(), transform, &bounds))
    return nullptr;
  return path->CreateTransformCopy(transform);
}

void SrSVGUse::renderRealNode(SrSVGNodeBase* nodeBase, canvas::SrCanvas* canvas,
                              SrSVGRenderContext& context) {
  if (!nodeBase || !nodeBase->IsSVGNode() ||
      !IsSupportedUseTarget(nodeBase->Tag())) {
    return;
  }
  SrSVGNode* node = static_cast<SrSVGNode*>(nodeBase);
  ScopedRenderInheritance inheritance(*node, *this, context);

  const float use_opacity =
      opacity_ ? SrSVGNode::ClampOpacity(opacity_.value_or(1.f)) : 1.f;
  if (opacity_ && use_opacity <= 0.f) {
    return;
  }
  parser::SrSVGOffscreenScope opacity_budget(context);
  const bool has_opacity_layer =
      opacity_ && use_opacity < 1.f && opacity_budget.Reserve(*canvas, 1) &&
      canvas->TryBeginOpacityLayer(nullptr, use_opacity);

  node->Render(canvas, context);

  if (has_opacity_layer) {
    canvas->EndOpacityLayer();
  }
}

bool SrSVGUse::HasChildren() const {
  return false;
}

}  // namespace element
}  // namespace svg
}  // namespace serval
