// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "parser/SrSVGDOM.h"
#include <new>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string>
#include <unordered_set>
#include <vector>

#include "element/SrSVGAnimation.h"
#include "element/SrSVGCircle.h"
#include "element/SrSVGClipPath.h"
#include "element/SrSVGDefs.h"
#include "element/SrSVGEllipse.h"
#include "element/SrSVGFilter.h"
#include "element/SrSVGFilterPrimitives.h"
#include "element/SrSVGG.h"
#include "element/SrSVGImage.h"
#include "element/SrSVGLine.h"
#include "element/SrSVGLinearGradient.h"
#include "element/SrSVGMarker.h"
#include "element/SrSVGMask.h"
#include "element/SrSVGPath.h"
#include "element/SrSVGPattern.h"
#include "element/SrSVGPolyLine.h"
#include "element/SrSVGPolygon.h"
#include "element/SrSVGRadialGradient.h"
#include "element/SrSVGRect.h"
#include "element/SrSVGStop.h"
#include "element/SrSVGText.h"
#include "element/SrSVGUse.h"
#include "parser/SrDOM.h"
#include "parser/SrSVGParseLimits.h"
#include "parser/SrSVGTraversalState.h"
#include "parser/SrXMLParserError.h"
#include "renderer/SrSVGPlaybackState.h"
#include "utils/SrFloatComparison.h"
#include "utils/SrSVGLog.h"

namespace serval {
namespace svg {
namespace parser {

namespace {

float RenderDpi(float dpi) {
  return FloatsLarger(dpi, 0.f) ? dpi : 96.f;
}

SrSVGDiagnostic MakeParserDiagnostic(const SrXMLParserError& error) {
  std::string message;
  error.GetErrorString(message);
  if (message.empty()) {
    message = "Failed to build SVG DOM.";
  }

  SrSVGDiagnostic diagnostic;
  diagnostic.code = error.HasError() && error.GetErrorCode() ==
                                            SrXMLParserError::kUnknownError
                        ? SR_SVG_DIAGNOSTIC_XML_UNEXPECTED_CLOSE_TAG
                        : SR_SVG_DIAGNOSTIC_XML_BUILD_FAILED;
  diagnostic.message = message;
  diagnostic.subject = error.HasNoun() ? error.GetNoun() : "";
  diagnostic.fatal = true;
  return diagnostic;
}

void ReportDiagnosticToTraversalState(void* ctx, ::SrSVGDiagnosticCode code,
                                      const char* message, const char* subject,
                                      uint8_t fatal) {
  if (!ctx || code == SR_SVG_DIAGNOSTIC_NONE) {
    return;
  }
  static_cast<SrSVGTraversalState*>(ctx)->Report(code, message, subject,
                                                 fatal != 0);
}

SrSVGDiagnosticSink MakeDiagnosticSink(SrSVGTraversalState* state) {
  SrSVGDiagnosticSink sink{};
  sink.ctx = state;
  sink.report = ReportDiagnosticToTraversalState;
  return sink;
}

// The target list is stable for the duration of a frame. Restore it even
// when a backend exits during painting or a later target fails to sample.
struct AnimationFrame {
  const std::vector<element::SrSVGNodeBase*>& targets;
  ~AnimationFrame() {
    for (auto* node : targets)
      node->RestoreAnimatedAttributes();
  }
};

bool IsAnimationTag(element::SrSVGTag tag) {
  return tag == element::SrSVGTag::kAnimate ||
         tag == element::SrSVGTag::kAnimateColor ||
         tag == element::SrSVGTag::kAnimateMotion ||
         tag == element::SrSVGTag::kAnimateTransform ||
         tag == element::SrSVGTag::kSet;
}

std::string NormalizeHref(const std::string& href) {
  if (!href.empty() && href[0] == '#') {
    return href.substr(1);
  }
  return href;
}

element::SrSVGNodeBase* ResolveAnimationTarget(
    element::SrSVGAnimation* track, const element::IDMapper* ids,
    std::unordered_map<std::string, size_t>* target_ids = nullptr) {
  // Only omission selects the parent. An explicit empty reference is
  // unresolved, and still takes precedence over xlink:href.
  if (!track->HasTargetHref())
    return track->authored_parent_;
  const auto& href = track->TargetHref();
  if (href.empty() || !ids)
    return nullptr;
  const auto id = NormalizeHref(href);
  if (target_ids)
    ++(*target_ids)[id];
  auto it = ids->find(id);
  return it == ids->end() ? nullptr : it->second;
}

}  // namespace

static bool gEnableDumpDom = false;

static void DumpDomTree(const SrDOM& dom, const SrDOM::Node* node, int depth) {
  if (!node) {
    return;
  }
  std::string indent(depth * 2, ' ');
  const char* name = dom.GetName(node);
  LOGI("%s[%d] Node: %s", indent.c_str(), depth, name);

  SrDOM::AttrIter attr_iter(node);
  const char* attr_name;
  const char* attr_value;
  while ((attr_name = attr_iter.Next(&attr_value))) {
    LOGI("%s  Attr: %s = %s", indent.c_str(), attr_name, attr_value);
  }

  for (auto* child = dom.GetFirstChild(node, nullptr); child;
       child = dom.GetNextSibling(child)) {
    DumpDomTree(dom, child, depth + 1);
  }
}

static bool IsNonRenderingTag(element::SrSVGTag tag) {
  switch (tag) {
    case element::SrSVGTag::kDefs:
    case element::SrSVGTag::kAnimate:
    case element::SrSVGTag::kAnimateColor:
    case element::SrSVGTag::kAnimateMotion:
    case element::SrSVGTag::kAnimateTransform:
    case element::SrSVGTag::kMPath:
    case element::SrSVGTag::kSet:
    case element::SrSVGTag::kStop:
    case element::SrSVGTag::kLinearGradient:
    case element::SrSVGTag::kRadialGradient:
    case element::SrSVGTag::kClipPath:
    case element::SrSVGTag::kMask:
    case element::SrSVGTag::kMarker:
    case element::SrSVGTag::kFilter:
    case element::SrSVGTag::kPattern:
    case element::SrSVGTag::kFeBlend:
    case element::SrSVGTag::kFeColorMatrix:
    case element::SrSVGTag::kFeComposite:
    case element::SrSVGTag::kFeFlood:
    case element::SrSVGTag::kFeGaussianBlur:
    case element::SrSVGTag::kFeOffset:
      return true;
    default:
      return false;
  }
}

// Prevents non-rendering nodes (defs/mask/filter/gradient/fe*) from being
// added as renderable children of normal containers (g/svg). These nodes are
// still registered in IDMapper for IRI-based lookup. Without this filter,
// Container::OnRender() would cascade inherited attributes onto these nodes,
// polluting their state when later referenced via url(#id).
static bool ShouldAppendChild(const element::SrSVGNodeBase* parent,
                              const element::SrSVGNodeBase* child) {
  if (!parent || !child) {
    return false;
  }
  if (IsAnimationTag(child->Tag())) {
    return false;
  }
  // Marker references resolve definitions through the ID map. A definition
  // stays out of the child traversal even inside a pattern tile.
  if (child->Tag() == element::SrSVGTag::kMarker) {
    return false;
  }
  if (parent->Tag() == element::SrSVGTag::kAnimateMotion &&
      child->Tag() == element::SrSVGTag::kMPath) {
    return true;
  }
  if (!IsNonRenderingTag(child->Tag())) {
    return true;
  }

  switch (parent->Tag()) {
    case element::SrSVGTag::kDefs:
    case element::SrSVGTag::kFilter:
    case element::SrSVGTag::kLinearGradient:
    case element::SrSVGTag::kRadialGradient:
    case element::SrSVGTag::kPattern:
      return true;
    default:
      return false;
  }
}

// Keep the XML compatibility policy inside the loader. Host edits must
// go through the DOM so ID bindings, inheritance and timing stay in sync.
struct SrSVGXmlAttributes {
  static void Apply(const SrDOM::Node* xmlNode, element::SrSVGNodeBase* svgNode,
                    element::IDMapper* id_mapper,
                    const SrSVGDiagnosticSink* diagnostic_sink) {
    constexpr auto source = element::SrSVGNodeBase::AttributeSource::kXml;
    svgNode->SetDiagnosticSink(diagnostic_sink);
    const char *name, *value;
    SrDOM::AttrIter attr_iter(xmlNode);
    const char* inline_style = nullptr;
    while ((name = attr_iter.Next(&value))) {
      if (!std::strcmp(name, "style")) {
        inline_style = value;
        continue;
      }
      if (!std::strcmp(name, "id")) {
        if (*value)
          (*id_mapper)[value] = svgNode;
      }
      svgNode->SetBaseAttribute(name, value, source);
    }
    // Inline CSS wins over presentation attributes regardless of XML order.
    if (inline_style)
      svgNode->SetBaseAttribute("style", inline_style, source);
    svgNode->SetDiagnosticSink(nullptr);
  }
};

void pre_parse_inherit_attribute(const element::SrSVGNode* parent_node,
                                 element::SrSVGNode* node) {
  for (size_t i = 0; i < node->markers_.size(); ++i) {
    node->inherit_markers_[i] = parent_node->markers_[i]
                                    ? parent_node->markers_[i]
                                    : parent_node->inherit_markers_[i];
  }
  node->inherit_fill_opacity_ = parent_node->fill_opacity_
                                    ? parent_node->fill_opacity_
                                    : parent_node->inherit_fill_opacity_;
  node->inherit_stroke_opacity_ = parent_node->stroke_opacity_
                                      ? parent_node->stroke_opacity_
                                      : parent_node->inherit_stroke_opacity_;
  node->inherit_stroke_width_ = parent_node->stroke_width_
                                    ? parent_node->stroke_width_
                                    : parent_node->inherit_stroke_width_;
}

void pre_parse_inherit_color(const element::SrSVGNodeBase* parent_node,
                             element::SrSVGNodeBase* child_node) {
  if (parent_node->color_) {
    child_node->inherit_color_ = parent_node->color_;
  } else {
    child_node->inherit_color_ = parent_node->inherit_color_;
  }
}

namespace {

using Node = element::SrSVGNodeBase;
using Tag = element::SrSVGTag;

// Leave room for repeated inserts between adjacent document positions.
constexpr uint64_t kOrderStride = uint64_t{1} << 40;
static_assert(kSVGMaxNodes < UINT64_MAX / kOrderStride);

bool IsTextContainer(const Node* node) {
  return node->Tag() == Tag::kText || node->Tag() == Tag::kTSpan;
}

void Inherit(const Node* parent, Node* node) {
  if (parent->IsSVGNode() && node->IsSVGNode())
    pre_parse_inherit_attribute(static_cast<const element::SrSVGNode*>(parent),
                                static_cast<element::SrSVGNode*>(node));
  pre_parse_inherit_color(parent, node);
}

// The document contains every child, including definitions with no paint
// entry. A motion path or a text span goes through its parent's own hook.
void Attach(Node* parent, Node* node) {
  node->authored_parent_ = parent;
  if (ShouldAppendChild(parent, node))
    parent->AppendChild(node);
}

bool IsEditableAttributeName(const char* name) {
  // XML loading folds inline style into individual base values. There is no
  // separate declaration block to replace or remove. Hosts edit each property.
  return name && *name && strcmp(name, "style") != 0;
}

template <typename T>
void RemovePointer(std::vector<T*>& list, T* item) {
  if (!list.empty() && list.back() == item) {
    list.pop_back();
    return;
  }
  auto it = std::find(list.begin(), list.end(), item);
  if (it != list.end())
    list.erase(it);
}

// XML, external element registries and direct construction share the same tags.
std::unique_ptr<Node> MakeSvgElement(const char* name) {
  const auto tag = SrSVGDOM::ElementTag(name);
  if (!tag)
    return nullptr;
  Node* node = nullptr;
  switch (*tag) {
    case Tag::kAnimate:
      node = element::SrSVGAnimation::MakeAnimate();
      break;
    case Tag::kAnimateColor:
      node = element::SrSVGAnimation::MakeAnimateColor();
      break;
    case Tag::kAnimateTransform:
      node = element::SrSVGAnimation::MakeAnimateTransform();
      break;
    case Tag::kAnimateMotion:
      node = element::SrSVGAnimation::MakeAnimateMotion();
      break;
    case Tag::kSet:
      node = element::SrSVGAnimation::MakeSet();
      break;
    case Tag::kMPath:
      node = element::SrSVGAnimation::MakeMPath();
      break;
    case Tag::kSvg:
      node = element::SrSVGSVG::Make();
      break;
    case Tag::kRect:
      node = element::SrSVGRect::Make();
      break;
    case Tag::kCircle:
      node = element::SrSVGCircle::Make();
      break;
    case Tag::kLine:
      node = element::SrSVGLine::Make();
      break;
    case Tag::kPolygon:
      node = element::SrSVGPolygon::Make();
      break;
    case Tag::kPolyline:
      node = element::SrSVGPolyLine::Make();
      break;
    case Tag::kPath:
      node = element::SrSVGPath::Make();
      break;
    case Tag::kPattern:
      node = element::SrSVGPattern::Make();
      break;
    case Tag::kEllipse:
      node = element::SrSVGEllipse::Make();
      break;
    case Tag::kDefs:
      node = element::SrSVGDefs::Make();
      break;
    case Tag::kStop:
      node = element::SrSVGStop::Make();
      break;
    case Tag::kLinearGradient:
      node = element::SrSVGLinearGradient::Make();
      break;
    case Tag::kRadialGradient:
      node = element::SrSVGRadialGradient::Make();
      break;
    case Tag::kMask:
      node = element::SrSVGMask::Make();
      break;
    case Tag::kMarker:
      node = element::SrSVGMarker::Make();
      break;
    case Tag::kUse:
      node = element::SrSVGUse::Make();
      break;
    case Tag::kImage:
      node = element::SrSVGImage::Make();
      break;
    case Tag::kClipPath:
      node = element::SrSVGClipPath::Make();
      break;
    case Tag::kFilter:
      node = element::SrSVGFilter::Make();
      break;
    case Tag::kFeGaussianBlur:
      node = element::SrSVGFeGaussianBlur::Make();
      break;
    case Tag::kFeOffset:
      node = element::SrSVGFeOffset::Make();
      break;
    case Tag::kFeColorMatrix:
      node = element::SrSVGFeColorMatrix::Make();
      break;
    case Tag::kFeComposite:
      node = element::SrSVGFeComposite::Make();
      break;
    case Tag::kFeBlend:
      node = element::SrSVGFeBlend::Make();
      break;
    case Tag::kFeFlood:
      node = element::SrSVGFeFlood::Make();
      break;
    case Tag::kG:
      node = element::SrSVGG::Make();
      break;
    case Tag::kText:
      node = element::SrSVGText::Make();
      break;
    case Tag::kTSpan:
      node = element::SrSVGTextSpan::Make();
      break;
    case Tag::kTextLiteral:
      break;
  }
  return std::unique_ptr<Node>(node);
}

element::SrSVGNodeBase* ConstructSvgNode(
    const SrDOM& dom, const element::SrSVGNodeBase* parentNode,
    const SrDOM::Node* curNode, element::IDMapper* id_mapper,
    std::list<element::SrSVGNodeBase*>& holder,
    const SrSVGDiagnosticSink* diagnostic_sink, bool& has_animation_elements) {
  const char* el = dom.GetName(curNode);
  const auto type = dom.GetType(curNode);

  if (type == SrDOM::Type::kText_Type) {
    std::unique_ptr<element::SrSVGRawText> text_el(
        element::SrSVGRawText::Make());
    text_el->SetText(el);
    holder.push_back(text_el.get());
    return text_el.release();
  }

  auto pending = MakeSvgElement(el);
  if (!pending)
    return nullptr;
  auto* node = pending.get();
  holder.push_back(node);
  pending.release();
  if (parentNode)
    Inherit(parentNode, node);
  SrSVGXmlAttributes::Apply(curNode, node, id_mapper, diagnostic_sink);
  for (auto* child = dom.GetFirstChild(curNode, nullptr); child;
       child = dom.GetNextSibling(child)) {
    element::SrSVGNodeBase* childNode =
        ConstructSvgNode(dom, node, child, id_mapper, holder, diagnostic_sink,
                         has_animation_elements);
    if (!childNode)
      continue;
    Attach(node, childNode);
    if (IsAnimationTag(childNode->Tag()))
      has_animation_elements = true;
  }
  return node;
}

}  // namespace

std::optional<element::SrSVGTag> SrSVGDOM::ElementTag(const char* name) {
  if (!name)
    return std::nullopt;
  if (!strcmp(name, "animate"))
    return Tag::kAnimate;
  if (!strcmp(name, "animateColor"))
    return Tag::kAnimateColor;
  if (!strcmp(name, "animateTransform"))
    return Tag::kAnimateTransform;
  if (!strcmp(name, "animateMotion"))
    return Tag::kAnimateMotion;
  if (!strcmp(name, "set"))
    return Tag::kSet;
  if (!strcmp(name, "mpath"))
    return Tag::kMPath;
  if (!strcmp(name, "svg"))
    return Tag::kSvg;
  if (!strcmp(name, "rect"))
    return Tag::kRect;
  if (!strcmp(name, "circle"))
    return Tag::kCircle;
  if (!strcmp(name, "line"))
    return Tag::kLine;
  if (!strcmp(name, "polygon"))
    return Tag::kPolygon;
  if (!strcmp(name, "polyline"))
    return Tag::kPolyline;
  if (!strcmp(name, "path"))
    return Tag::kPath;
  if (!strcmp(name, "pattern"))
    return Tag::kPattern;
  if (!strcmp(name, "ellipse"))
    return Tag::kEllipse;
  if (!strcmp(name, "defs"))
    return Tag::kDefs;
  if (!strcmp(name, "stop"))
    return Tag::kStop;
  if (!strcmp(name, "linearGradient"))
    return Tag::kLinearGradient;
  if (!strcmp(name, "radialGradient"))
    return Tag::kRadialGradient;
  if (!strcmp(name, "mask"))
    return Tag::kMask;
  if (!strcmp(name, "marker"))
    return Tag::kMarker;
  if (!strcmp(name, "use"))
    return Tag::kUse;
  if (!strcmp(name, "image"))
    return Tag::kImage;
  if (!strcmp(name, "clipPath"))
    return Tag::kClipPath;
  if (!strcmp(name, "filter"))
    return Tag::kFilter;
  if (!strcmp(name, "feGaussianBlur"))
    return Tag::kFeGaussianBlur;
  if (!strcmp(name, "feOffset"))
    return Tag::kFeOffset;
  if (!strcmp(name, "feColorMatrix"))
    return Tag::kFeColorMatrix;
  if (!strcmp(name, "feComposite"))
    return Tag::kFeComposite;
  if (!strcmp(name, "feBlend"))
    return Tag::kFeBlend;
  if (!strcmp(name, "feFlood"))
    return Tag::kFeFlood;
  if (!strcmp(name, "g"))
    return Tag::kG;
  if (!strcmp(name, "text"))
    return Tag::kText;
  if (!strcmp(name, "tspan"))
    return Tag::kTSpan;
  return std::nullopt;
}

// Keep the original symbol for existing native callers.
element::SrSVGNodeBase* construct_svg_node(
    const SrDOM& dom, const element::SrSVGNodeBase* parentNode,
    const SrDOM::Node* curNode, element::IDMapper* id_mapper,
    std::list<element::SrSVGNodeBase*>& holder,
    const SrSVGDiagnosticSink* diagnostic_sink) {
  bool has_animation_elements = false;
  auto* root = ConstructSvgNode(dom, parentNode, curNode, id_mapper, holder,
                                diagnostic_sink, has_animation_elements);
  if (has_animation_elements) {
    // Legacy callers may supply a holder containing already bound nodes.
    for (auto* node : holder) {
      if (node && IsAnimationTag(node->Tag())) {
        auto* track = static_cast<element::SrSVGAnimation*>(node);
        if (auto* target = ResolveAnimationTarget(track, id_mapper))
          target->AddAnimation(track);
      }
    }
  }
  return root;
}

std::unique_ptr<SrSVGDOM> SrSVGDOM::make(
    const char* doc, size_t len, std::vector<SrSVGDiagnostic>* diagnostics) {
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
  try {
#endif
    SrSVGTraversalState build_state;
    SrSVGDiagnosticSink build_sink = MakeDiagnosticSink(&build_state);
    auto xml_dom = std::make_shared<SrDOM>();
    SrXMLParserError parser_error;
    if (!xml_dom->build(doc, len, &parser_error, &build_sink)) {
      if (diagnostics && parser_error.HasError()) {
        diagnostics->push_back(MakeParserDiagnostic(parser_error));
      }
      return nullptr;
    }
    if (parser_error.HasError()) {
      build_state.diagnostics.push_back(MakeParserDiagnostic(parser_error));
    }
    if (gEnableDumpDom) {
      DumpDomTree(*xml_dom, xml_dom->GetRootNode(), 0);
    }
    auto id_mapper = std::make_unique<element::IDMapper>();
    std::list<element::SrSVGNodeBase*> holder;
    struct CleanupNodes {
      std::list<element::SrSVGNodeBase*>& nodes;
      ~CleanupNodes() {
        for (auto* node : nodes)
          delete node;
      }
    } cleanup{holder};
    auto* root_node = xml_dom->GetRootNode();
    if (!root_node) {
      if (diagnostics && !build_state.diagnostics.empty()) {
        *diagnostics = build_state.diagnostics;
      }
      return nullptr;
    }
    bool has_animation_elements = false;
    auto* root = ConstructSvgNode(*xml_dom, nullptr, root_node, id_mapper.get(),
                                  holder, &build_sink, has_animation_elements);
    if (!root) {
      if (diagnostics && !build_state.diagnostics.empty()) {
        *diagnostics = build_state.diagnostics;
      }
      return nullptr;
    }
    if (root->Tag() == element::SrSVGTag::kSvg) {
      auto svg_dom = std::make_unique<SrSVGDOM>(
          static_cast<element::SrSVGSVG*>(root), id_mapper.get(),
          std::move(holder), xml_dom);
      id_mapper.release();
      if (has_animation_elements) {
        svg_dom->BindTargetAnimations();
      } else {
        svg_dom->animations_.InitializeEmpty();
      }
      svg_dom->SetBuildDiagnostics(std::move(build_state.diagnostics));
      if (diagnostics) {
        *diagnostics = svg_dom->diagnostics();
      }
      return svg_dom;
    }
    if (diagnostics && !build_state.diagnostics.empty()) {
      *diagnostics = build_state.diagnostics;
    }
    return nullptr;
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
  } catch (const std::bad_alloc&) {
    return nullptr;
  }
#endif
}

std::unique_ptr<SrSVGDOM> SrSVGDOM::MakeEmpty(const std::string& root_id) {
  if (root_id.find('\0') != std::string::npos)
    return nullptr;
  std::unique_ptr<element::SrSVGSVG> root(element::SrSVGSVG::Make());
  auto ids = std::make_unique<element::IDMapper>();
  if (!root_id.empty()) {
    root->ParseAndSetAttribute("id", root_id.c_str());
    Node* node = root.get();
    ids->emplace(root_id, node);
  }
  auto dom = std::make_unique<SrSVGDOM>(root.get(), ids.get(),
                                        std::list<Node*>{root.get()}, nullptr);
  root.release();
  ids.release();
  dom->animations_.InitializeEmpty();
  return dom;
}

std::unique_ptr<SrSVGDOM::Node> SrSVGDOM::CreateElement(
    const char* name, const std::string& id) const {
  if (!name || id.find('\0') != std::string::npos)
    return nullptr;
  auto node = MakeSvgElement(name);
  if (node && !id.empty())
    node->ParseAndSetAttribute("id", id.c_str());
  return node;
}

std::unique_ptr<SrSVGDOM::Node> SrSVGDOM::CreateTextNode(
    const char* text) const {
  std::unique_ptr<element::SrSVGRawText> node(element::SrSVGRawText::Make());
  node->SetText(text);
  return node;
}

SrSVGDOM::Node* SrSVGDOM::GetElementById(const std::string& id) const {
  if (!id_mapper_ || id.empty())
    return nullptr;
  auto it = id_mapper_->find(id);
  return it == id_mapper_->end() ? nullptr : it->second;
}

SrSVGDOM::Node* SrSVGDOM::FirstChild(Node* parent) {
  if (!EnsureEditIndex())
    return nullptr;
  const auto it = edits_->links.find(parent);
  if (it == edits_->links.end() || it->second.first == it->second.last)
    return nullptr;
  return *std::next(it->second.first);
}

SrSVGDOM::Node* SrSVGDOM::NextSibling(Node* node) {
  if (!EnsureEditIndex())
    return nullptr;
  auto it = edits_->links.find(node);
  if (it == edits_->links.end() || !node->authored_parent_)
    return nullptr;
  auto next = std::next(it->second.last);
  return next != nodes_.end() &&
                 (*next)->authored_parent_ == node->authored_parent_
             ? *next
             : nullptr;
}

bool SrSVGDOM::EnsureEditIndex() {
  if (edits_)
    return true;
  if (!root_ || !id_mapper_)
    return false;

  // XML construction registers parents before their children, including
  // resources outside the paint tree. An empty viewport visits just its root.
  auto index = std::make_unique<EditIndex>();
  for (auto pos = nodes_.begin(); pos != nodes_.end(); ++pos) {
    Node* node = *pos;
    int depth = 0;
    if (node != root_) {
      auto parent = index->links.find(node->authored_parent_);
      if (parent == index->links.end())
        return false;
      depth = parent->second.depth + 1;
    }
    const bool is_track = IsAnimationTag(node->Tag());
    const uint64_t order = (index->links.size() + 1) * kOrderStride;
    index->links.emplace(node, Link{pos, pos, depth, is_track, order});
    if (!node->Id().empty()) {
      auto* winner = GetElementById(node->Id());
      if (winner && winner != node) {
        // The ID map already knows the final declaration. Insert each
        // earlier occurrence immediately before it in XML order.
        auto& tail = index->duplicate_ids[winner];
        if (tail.previous)
          index->duplicate_ids.at(tail.previous).next = node;
        index->duplicate_ids.emplace(node,
                                     EditIndex::IdLink{tail.previous, winner});
        tail.previous = node;
      }
    }
    if (is_track) {
      index->tracks.push_back(node);
      const auto& href =
          static_cast<element::SrSVGAnimation*>(node)->TargetHref();
      if (!href.empty())
        ++index->target_ids[NormalizeHref(href)];
    }
  }
  // In reverse order the first child seen is the parent's last child.
  for (auto it = nodes_.rbegin(); it != nodes_.rend(); ++it) {
    if (auto* parent = (*it)->authored_parent_) {
      auto& entry = index->links.at(parent);
      const auto& child = index->links.at(*it);
      entry.track_count += child.track_count;
      if (entry.last == entry.first)
        entry.last = child.last;
    }
  }
  edits_ = std::move(index);
  return true;
}

void SrSVGDOM::AdjustTrackCount(Node* parent, int delta) {
  if (!delta)
    return;
  for (; parent; parent = parent->authored_parent_)
    edits_->links.at(parent).track_count += delta;
}

void SrSVGDOM::AssignOrder(const Link& range, size_t count) {
  auto& links = edits_->links;
  auto first = range.first;
  auto end = std::next(range.last);
  const auto limit = std::next(links.at(root_).last);
  // Normally only the inserted or moved range needs new labels. If repeated
  // inserts exhaust a gap, spread a growing neighborhood across a wider gap.
  for (;;) {
    const uint64_t left = links.at(*std::prev(first)).order;
    const uint64_t right = end == limit ? UINT64_MAX : links.at(*end).order;
    const uint64_t step = std::min(kOrderStride, (right - left) / (count + 1));
    if (step) {
      uint64_t order = left;
      for (auto pos = first; pos != end; ++pos) {
        order += step;
        links.at(*pos).order = order;
      }
      return;
    }
    // Keep the root as the left sentinel. The node limit guarantees space.
    const auto expand = count;
    for (size_t i = 0; i < expand && *std::prev(first) != root_; ++i) {
      --first;
      ++count;
    }
    for (size_t i = 0; i < expand && end != limit; ++i) {
      ++end;
      ++count;
    }
  }
}

size_t SrSVGDOM::TrackOffset(Node* node) const {
  const auto& tracks = edits_->tracks;
  const auto& links = edits_->links;
  const auto order = links.at(node).order;
  return std::lower_bound(tracks.begin(), tracks.end(), order,
                          [&](Node* track, uint64_t key) {
                            return links.at(track).order < key;
                          }) -
         tracks.begin();
}

std::vector<element::SrSVGAnimation*>* SrSVGDOM::AnimationList(Node* target) {
  if (!target)
    return nullptr;
  if (target->IsSVGNode())
    return &static_cast<element::SrSVGNode*>(target)->animations_;
  if (target->Tag() == Tag::kStop)
    return &static_cast<element::SrSVGStop*>(target)->animations_;
  return nullptr;
}

void SrSVGDOM::BindAnimation(element::SrSVGAnimation* track, bool in_order) {
  if (edits_ && edits_->rebind)
    return;
  auto* target = ResolveAnimationTarget(track, id_mapper_,
                                        edits_ ? &edits_->target_ids : nullptr);
  track->BindTarget(target);
  if (auto* list = AnimationList(target)) {
    if (list->empty())
      animations_.AddTarget(target);
    // Rebuilds and appends are already ordered. A retargeted track can
    // land anywhere in this target's list, without disturbing other targets.
    if (!in_order && !list->empty()) {
      const auto& links = edits_->links;
      const auto order = links.at(track).order;
      if (links.at(list->back()).order > order) {
        auto pos = std::lower_bound(list->begin(), list->end(), order,
                                    [&](Node* item, uint64_t key) {
                                      return links.at(item).order < key;
                                    });
        list->insert(pos, track);
        return;
      }
    }
    list->push_back(track);
  }
}

void SrSVGDOM::UnbindAnimation(element::SrSVGAnimation* track) {
  if (edits_->rebind)
    return;
  if (!track->TargetHref().empty()) {
    auto& ids = edits_->target_ids;
    auto it = ids.find(NormalizeHref(track->TargetHref()));
    if (it != ids.end() && --it->second == 0)
      ids.erase(it);
  }
  auto* target = ResolveAnimationTarget(track, id_mapper_);
  if (auto* list = AnimationList(target)) {
    RemovePointer(*list, track);
    if (list->empty())
      animations_.RemoveTarget(target);
  }
  // Unresolved tracks can also participate in syncbase timing.
  animations_.InvalidateTiming();
}

void SrSVGDOM::BindTargetAnimations() {
  if (edits_ && edits_->rebind)
    return;
  for (auto* target : animations_.Targets(nodes_)) {
    if (auto* list = AnimationList(target))
      list->clear();
  }
  animations_.InitializeEmpty();
  if (edits_) {
    // Detached descendants may still be owned by nodes_.
    edits_->target_ids.clear();
    // Drop borrowed pointers before anything can be deleted. Rebuild once
    // using the final ID map and document order at the outermost commit.
    if (update_depth_) {
      edits_->rebind = true;
      return;
    }
    for (auto* node : edits_->tracks)
      BindAnimation(static_cast<element::SrSVGAnimation*>(node));
  } else {
    for (auto* node : nodes_)
      if (IsAnimationTag(node->Tag()))
        BindAnimation(static_cast<element::SrSVGAnimation*>(node));
  }
  animations_.InvalidateTiming();
}

void SrSVGDOM::RefreshMotionPath(Node* motion) {
  // animateMotion copies its mpath reference when the child is attached.
  // Replay just these children after href changes, removal or reordering.
  if (!motion || motion->Tag() != Tag::kAnimateMotion)
    return;
  auto* track = static_cast<element::SrSVGAnimation*>(motion);
  track->ResetCaches();
  track->path_href_.clear();
  for (auto* child = FirstChild(motion); child; child = NextSibling(child))
    track->AppendChild(child);
  // A path changes which key lists the motion track samples.
  animations_.InvalidateTiming();
}

bool SrSVGDOM::CanInsert(Node* parent, Node* node, Node* before) const {
  const auto& links = edits_->links;
  auto p = links.find(parent);
  if (p == links.end() || p->second.depth < 0 ||
      p->second.depth + 1 >= kSVGMaxDepth)
    return false;
  if (before && (!links.count(before) || before->authored_parent_ != parent))
    return false;
  if (IsAnimationTag(node->Tag()))
    return parent->IsSVGNode() || parent->Tag() == Tag::kStop;
  if (node->Tag() == Tag::kMPath)
    return parent->Tag() == Tag::kAnimateMotion;
  if (IsTextContainer(parent))
    return node->Tag() == Tag::kTSpan || node->Tag() == Tag::kTextLiteral;
  return parent->AsContainer() != nullptr;
}

void SrSVGDOM::UpdateLast(Node* parent, Position previous, Position last) {
  // Appends and removal of the last child only affect the rightmost chain.
  for (; parent; parent = parent->authored_parent_) {
    auto& entry = edits_->links.at(parent);
    if (entry.last != previous)
      break;
    entry.last = last;
  }
}

void SrSVGDOM::Mount(Node* parent, Node* node, Node* before) {
  auto& links = edits_->links;
  AdjustTrackCount(parent, links.at(node).track_count);
  if (!before)
    UpdateLast(parent, links.at(parent).last, links.at(node).last);
  Inherit(parent, node);
  Attach(parent, node);

  // A reference sibling may be non-painting. Only visit local siblings
  // until the next entry in the relevant list, skipping their subtrees.
  if (node->Tag() == Tag::kMPath) {
    RefreshMotionPath(parent);
  } else if (before && ShouldAppendChild(parent, node)) {
    if (auto* container = parent->AsContainer()) {
      auto& list = container->children_;
      while (before && !ShouldAppendChild(parent, before))
        before = NextSibling(before);
      if (before) {
        auto pos = std::find(list.begin(), list.end(), before);
        if (pos != list.end())
          std::rotate(pos, std::prev(list.end()), list.end());
      }
    } else if (IsTextContainer(parent)) {
      auto& list = static_cast<element::SrSVGTextContainer*>(parent)->children_;
      while (before && before->Tag() != Tag::kTextLiteral &&
             before->Tag() != Tag::kTSpan)
        before = NextSibling(before);
      if (before)
        list.splice(std::find(list.begin(), list.end(), before), list,
                    std::prev(list.end()));
    }
  }
}

void SrSVGDOM::Unmount(Node* node) {
  auto* parent = node->authored_parent_;
  auto& link = edits_->links.at(node);
  AdjustTrackCount(parent, -link.track_count);
  UpdateLast(parent, link.last, std::prev(link.first));
  node->authored_parent_ = nullptr;
  if (!ShouldAppendChild(parent, node))
    return;
  if (auto* container = parent->AsContainer())
    RemovePointer(container->children_, node);
  else if (IsTextContainer(parent)) {
    auto& list = static_cast<element::SrSVGTextContainer*>(parent)->children_;
    auto item = std::find(list.begin(), list.end(), node);
    if (item != list.end())
      list.erase(item);
  }
}

bool SrSVGDOM::InsertBefore(Node* parent, std::unique_ptr<Node>& child,
                            Node* before) {
  if (!child || nodes_.size() >= kSVGMaxNodes || !EnsureEditIndex() ||
      !CanInsert(parent, child.get(), before))
    return false;
  auto update = BeginUpdate();
  Node* node = child.get();
  const auto& id = node->Id();
  if (!id.empty() && !id_mapper_->emplace(id, node).second)
    return false;
  auto& links = edits_->links;
  const auto& p = links.at(parent);
  auto at = before ? links.at(before).first : std::next(p.last);
  auto pos = nodes_.insert(at, node);
  child.release();
  const bool is_track = IsAnimationTag(node->Tag());
  links.emplace(node, Link{pos, pos, p.depth + 1, is_track, 0});
  Mount(parent, node, before);
  AssignOrder(links.at(node), 1);
  if (is_track) {
    auto& tracks = edits_->tracks;
    const auto offset = TrackOffset(node);
    if (offset != tracks.size()) {
      tracks.insert(tracks.begin() + offset, node);
      BindTargetAnimations();
    } else {
      // A new trailing track cannot displace another animation on its target.
      tracks.push_back(node);
      BindAnimation(static_cast<element::SrSVGAnimation*>(node));
      animations_.InvalidateTiming();
    }
  } else if (!id.empty() && edits_->target_ids.count(id)) {
    BindTargetAnimations();
  } else if (!id.empty() && node->Tag() == Tag::kPath) {
    // mpath references geometry, independently of animation target binding.
    animations_.InvalidateTiming();
  }
  return true;
}

bool SrSVGDOM::MoveBefore(Node* parent, Node* node, Node* before) {
  if (!node || node == root_ || !EnsureEditIndex())
    return false;
  auto& links = edits_->links;
  auto found = links.find(node);
  if (found == links.end() || found->second.depth < 0 ||
      !CanInsert(parent, node, before))
    return false;
  if (node == before ||
      (node->authored_parent_ == parent && NextSibling(node) == before))
    return true;
  for (auto* ancestor = parent; ancestor; ancestor = ancestor->authored_parent_)
    if (ancestor == node)
      return false;
  const auto& range = found->second;
  const auto end = std::next(range.last);
  const int delta = links.at(parent).depth + 1 - range.depth;
  if (delta > 0) {
    for (auto pos = range.first; pos != end; ++pos)
      if (links.at(*pos).depth + delta >= kSVGMaxDepth)
        return false;
  }
  auto update = BeginUpdate();
  auto* old_parent = node->authored_parent_;
  const auto old_offset = range.track_count ? TrackOffset(node) : 0;
  Unmount(node);
  auto at = before ? links.at(before).first : std::next(links.at(parent).last);
  // Locate the insertion point in the original track vector before the
  // splice changes document order. Detached descendants follow the root.
  size_t dest = edits_->tracks.size();
  if (range.track_count && at != nodes_.end() && links.at(*at).depth >= 0)
    dest = TrackOffset(*at);
  const bool reordered = at != range.first && at != end;
  if (reordered)
    nodes_.splice(at, nodes_, range.first, end);
  Mount(parent, node, before);
  if (old_parent != parent && node->Tag() == Tag::kMPath)
    RefreshMotionPath(old_parent);
  size_t count = 0;
  for (auto pos = range.first; pos != std::next(range.last); ++pos) {
    ++count;
    links.at(*pos).depth += delta;
    if (delta && (*pos)->HasAnimations())
      animations_.InvalidateOrder();
    if (*pos != node)
      Inherit((*pos)->authored_parent_, *pos);
  }
  if (reordered)
    AssignOrder(range, count);
  if (range.track_count) {
    auto first = edits_->tracks.begin() + old_offset;
    auto last = first + range.track_count;
    auto destination = edits_->tracks.begin() + dest;
    if (destination < first)
      std::rotate(destination, first, last);
    else if (destination > last)
      std::rotate(first, last, destination);
    // A directly reparented track may change its implicit target even when
    // its position among all tracks stays the same.
    if (destination < first || destination > last ||
        (old_parent != parent && IsAnimationTag(node->Tag())))
      BindTargetAnimations();
  }
  return true;
}

void SrSVGDOM::Disconnect(Node* node) {
  // Retire ids and tracks immediately. Keep detached descendants alive until
  // their individual removal callbacks arrive, even in parent-first order.
  auto& links = edits_->links;
  auto& range = links.at(node);
  auto end = std::next(range.last);
  const int count = range.track_count;
  // Resolve the old target before Unmount clears the implicit parent.
  const bool single_track = count == 1 && IsAnimationTag(node->Tag());
  if (single_track)
    UnbindAnimation(static_cast<element::SrSVGAnimation*>(node));
  auto& tracks = edits_->tracks;
  if (single_track && tracks.back() == node) {
    tracks.pop_back();
  } else if (count) {
    auto first = tracks.begin() + TrackOffset(node);
    tracks.erase(first, first + count);
  }
  Unmount(node);
  bool changed_target = false;
  for (auto pos = range.first; pos != end; ++pos) {
    Node* item = *pos;
    if (IsAnimationTag(item->Tag()))
      edits_->pending.erase(static_cast<Track*>(item));
    const bool removed_id = UnregisterId(item);
    if (removed_id && item->Tag() == Tag::kPath)
      animations_.InvalidateTiming();
    changed_target |= item->HasAnimations() ||
                      (removed_id && edits_->target_ids.count(item->Id()));
    item->authored_parent_ = nullptr;
    if (auto* container = item->AsContainer())
      container->children_.clear();
    else if (IsTextContainer(item))
      static_cast<element::SrSVGTextContainer*>(item)->children_.clear();
    auto& entry = links.at(item);
    entry.last = entry.first;
    entry.depth = -1;
    entry.track_count = 0;
    if (item->Tag() == Tag::kAnimateMotion)
      RefreshMotionPath(item);
  }
  if (end != nodes_.end())
    nodes_.splice(nodes_.end(), nodes_, range.first, end);
  if ((count && !single_track) || changed_target)
    BindTargetAnimations();
}

std::unique_ptr<SrSVGDOM::Node> SrSVGDOM::RemoveChild(Node* node) {
  if (!node || node == root_ || !EnsureEditIndex())
    return nullptr;
  auto& links = edits_->links;
  auto it = links.find(node);
  if (it == links.end())
    return nullptr;
  auto update = BeginUpdate();
  if (it->second.depth >= 0) {
    auto* parent = node->authored_parent_;
    Disconnect(node);
    if (node->Tag() == Tag::kMPath)
      RefreshMotionPath(parent);
  }
  nodes_.erase(it->second.first);
  links.erase(it);
  return std::unique_ptr<Node>(node);
}

bool SrSVGDOM::UnregisterId(Node* node) {
  const auto& id = node->Id();
  if (id.empty())
    return false;
  auto& duplicates = edits_->duplicate_ids;
  auto it = duplicates.find(node);
  if (it == duplicates.end())
    return id_mapper_->erase(id) != 0;
  auto [previous, next] = it->second;
  duplicates.erase(it);
  if (previous)
    duplicates.at(previous).next = next;
  if (next) {
    duplicates.at(next).previous = previous;
    return false;
  }
  if (previous) {
    id_mapper_->at(id) = previous;
    // A newly exposed animation may also be referenced by begin/end.
    animations_.InvalidateTiming();
  } else {
    id_mapper_->erase(id);
  }
  return true;
}

bool SrSVGDOM::ChangeId(Node* node, const std::string& id) {
  // Reserve the new name before releasing the old entry so a duplicate
  // cannot break existing url(#id) or SMIL references.
  if (node->Id() == id)
    return true;
  if (!id.empty() && !id_mapper_->emplace(id, node).second)
    return false;
  const bool removed = UnregisterId(node);
  const bool affects_target =
      (removed && edits_->target_ids.count(node->Id())) ||
      edits_->target_ids.count(id);
  node->ParseAndSetAttribute("id", id.c_str());
  // An id can be the destination of a SMIL href or a timing syncbase.
  if (affects_target)
    BindTargetAnimations();
  else if (IsAnimationTag(node->Tag()) || node->Tag() == Tag::kPath)
    animations_.InvalidateTiming();
  return true;
}

void SrSVGDOM::RefreshInheritance(const Link& subtree, const char* name) {
  if (subtree.first == subtree.last)
    return;
  // Referenced resources can render without visiting their authored ancestors.
  // Refresh only the properties cached by Inherit, in parent-first order.
  if (strcmp(name, "color") && strcmp(name, "stroke-width") &&
      strcmp(name, "fill-opacity") && strcmp(name, "stroke-opacity") &&
      strcmp(name, "marker") && strcmp(name, "marker-start") &&
      strcmp(name, "marker-mid") && strcmp(name, "marker-end"))
    return;
  const auto end = std::next(subtree.last);
  for (auto pos = std::next(subtree.first); pos != end; ++pos)
    Inherit((*pos)->authored_parent_, *pos);
}

void SrSVGDOM::AttachPlaybackState(renderer::SrSVGPlaybackState& state) {
  state.ResetTimeline(HasAnimations(), AnimationTimelineEndSeconds());
  playback_state_ = &state;
}

bool SrSVGDOM::Update::Commit() {
  if (auto* dom = std::exchange(dom_, nullptr)) {
    if (--dom->update_depth_ == 0)
      accepted_ = dom->FinishUpdate();
  }
  return accepted_;
}

bool SrSVGDOM::FinishUpdate() {
  bool valid = true;
  if (edits_) {
    // Commit geometry before validating motion keys, including tracks
    // retargeted by an ID change anywhere in the same batch.
    bool has_motion = false;
    for (const auto& [track, changes] : edits_->pending) {
      if (track->Tag() == Tag::kAnimateMotion)
        has_motion = true;
      else if (!ApplyTrackChanges(track, changes))
        valid = false;
    }
    if (std::exchange(edits_->rebind, false))
      BindTargetAnimations();
    if (has_motion) {
      for (const auto& [track, changes] : edits_->pending) {
        if (track->Tag() == Tag::kAnimateMotion &&
            !ApplyTrackChanges(track, changes))
          valid = false;
      }
    }
    edits_->pending.clear();
  }
  if (playback_state_ && animations_.NeedsTiming())
    playback_state_->UpdateTimeline(HasAnimations(),
                                    AnimationTimelineEndSeconds());
  return valid;
}

bool SrSVGDOM::ApplyTrackChanges(Track* track, const Track::Changes& changes) {
  Track candidate(track->Tag());
  if (!candidate.Stage(*track, changes))
    return false;
  auto* target = ResolveAnimationTarget(&candidate, id_mapper_);
  candidate.BindTarget(target);
  {
    // A referenced path's timing may itself depend on this motion's begin
    // or end. Resolve that syncbase against the staged declarations without
    // committing the edit (or copying the entire document's ID table).
    struct RestoreBinding {
      Node** slot = nullptr;
      Node* original = nullptr;
      ~RestoreBinding() {
        if (slot)
          *slot = original;
      }
    } binding;
    if (track->Tag() == Tag::kAnimateMotion && id_mapper_) {
      auto it = id_mapper_->find(track->Id());
      if (it != id_mapper_->end() && it->second == track) {
        binding.slot = &it->second;
        binding.original = std::exchange(it->second, &candidate);
      }
    }
    if (!candidate.ValidUpdate(changes, !target || AnimationList(target),
                               id_mapper_))
      return false;
  }
  const bool rebind = candidate.HasTargetHref() != track->HasTargetHref() ||
                      candidate.TargetHref() != track->TargetHref();
  if (rebind)
    UnbindAnimation(track);
  track->Commit(std::move(candidate));
  if (rebind)
    BindAnimation(track, false);
  animations_.InvalidateTiming();
  return true;
}

bool SrSVGDOM::SetAnimationAttributes(Node* node,
                                      const AnimationAttributes& edits) {
  if (edits.empty() || !EnsureEditIndex())
    return false;
  auto it = edits_->links.find(node);
  if (it == edits_->links.end() || it->second.depth < 0 ||
      !IsAnimationTag(node->Tag()))
    return false;
  Track::Changes changes;
  for (const auto& [key, value] : edits) {
    if (!IsEditableAttributeName(key.c_str()) || key == "id" ||
        key.find('\0') != std::string::npos ||
        value.find('\0') != std::string::npos ||
        !changes.emplace(key, value).second)
      return false;
  }
  auto update = BeginUpdate();
  auto [it_pending, inserted] = edits_->pending.try_emplace(
      static_cast<Track*>(node), std::move(changes));
  if (!inserted) {
    for (auto& [key, value] : changes)
      it_pending->second[key] = std::move(value);
  }
  return update.Commit();
}

bool SrSVGDOM::SetAttribute(Node* node, const char* name, const char* value) {
  if (!value || !IsEditableAttributeName(name) || !EnsureEditIndex())
    return false;
  auto it = edits_->links.find(node);
  if (it == edits_->links.end() || it->second.depth < 0)
    return false;
  auto update = BeginUpdate();
  if (!strcmp(name, "id"))
    return ChangeId(node, value);
  if (IsAnimationTag(node->Tag())) {
    edits_->pending[static_cast<Track*>(node)][name] = value;
    return update.Commit();
  }
  // Coordinate-only edits leave motion timing intact. Adding or removing
  // vertices can make a discrete mpath match its keyTimes again.
  const auto* path = node->Tag() == Tag::kPath && !node->Id().empty() &&
                             !strcmp(name, "d") && !edits_->tracks.empty() &&
                             !animations_.NeedsTiming()
                         ? static_cast<element::SrSVGPath*>(node)
                         : nullptr;
  auto vertices = [path] {
    return path ? Track::MotionVertexCount(path->path_data()) : 0u;
  };
  const auto previous_count = vertices();
  if (!node->SetBaseAttribute(name, value, Node::AttributeSource::kDynamic))
    return false;
  if (path && previous_count != vertices())
    animations_.InvalidateTiming();
  if (node->Tag() == Tag::kMPath) {
    RefreshMotionPath(node->authored_parent_);
  } else if (node->IsSVGNode()) {
    RefreshInheritance(it->second, name);
  }
  return true;
}

bool SrSVGDOM::RemoveAttribute(Node* node, const char* name) {
  if (!IsEditableAttributeName(name) || !EnsureEditIndex())
    return false;
  auto it = edits_->links.find(node);
  if (it == edits_->links.end() || it->second.depth < 0)
    return false;
  auto update = BeginUpdate();
  if (!strcmp(name, "id"))
    return ChangeId(node, {});
  if (IsAnimationTag(node->Tag())) {
    edits_->pending[static_cast<Track*>(node)][name] = std::nullopt;
    return update.Commit();
  }
  if (node->IsSVGNode()) {
    auto* shape = static_cast<element::SrSVGNode*>(node);
    shape->base_attributes_.erase(name);
    shape->ClearAnimatedAttribute(name);
    if (node->Tag() == Tag::kPath && !strcmp(name, "d"))
      animations_.InvalidateTiming();
    RefreshInheritance(it->second, name);
  } else if (node->Tag() == Tag::kStop) {
    auto* stop = static_cast<element::SrSVGStop*>(node);
    stop->base_attributes_.erase(name);
    stop->ClearAnimatedAttribute(name);
  } else if (node->Tag() == Tag::kMPath &&
             (!strcmp(name, "href") || !strcmp(name, "xlink:href"))) {
    auto* path = static_cast<Track*>(node);
    path->SetHref(name, nullptr);
    path->ResetCaches();
    RefreshMotionPath(node->authored_parent_);
  } else {
    return false;
  }
  return true;
}

void SrSVGDOM::SetComputedColor(Node* node, std::optional<uint32_t> color) {
  if (!EnsureEditIndex())
    return;
  auto it = edits_->links.find(node);
  if (it == edits_->links.end() || it->second.depth < 0 ||
      (!node->IsSVGNode() && node->Tag() != Tag::kStop))
    return;
  if (!color) {
    if (node->color_)
      RemoveAttribute(node, "color");
    return;
  }
  if (node->color_ && node->color_->color == *color)
    return;
  // Keep a CSS base value for SMIL interpolation and restoration. Convert
  // ARGB to #RRGGBBAA only when the computed color actually changes.
  SetAttribute(node, "color",
               element::SrSVGNode::CssColorValue(*color).c_str());
}

void SrSVGDOM::SetDefaultColor(uint32_t color) {
  default_color_ = color;
}

void SrSVGDOM::ResetDefaultColor() {
  default_color_.reset();
}

void SrSVGDOM::Render(canvas::SrCanvas* canvas) const {
  if (root_ && canvas)
    Render(canvas, root_->ResolveImplicitViewport(RenderDpi(dpi_)));
}

void SrSVGDOM::Render(canvas::SrCanvas* canvas, SrSVGBox view_port) const {
  RenderFrame(canvas, view_port, std::nullopt);
}

void SrSVGDOM::RenderFrame(canvas::SrCanvas* canvas, SrSVGBox view_port,
                           std::optional<double> seconds) const {
  if (root_ && canvas && serval_svg_valid_box(&view_port)) {
    SrSVGBox view_box = root_->viewBox();
    SrSVGTraversalState render_state;
    render_state.animation_time = seconds;
    SrSVGRenderContext context{
        .width = view_port.width,
        .height = view_port.height,
        .dpi = RenderDpi(dpi_),
        .font_size = 0.f,
        .id_mapper = id_mapper_,
        .traversal_state = &render_state,
        .view_port = view_port,
        .view_box = view_box,
        .has_default_color = static_cast<uint8_t>(default_color_.has_value()),
        .default_color = default_color_.value_or(0),
    };
    root_->Render(canvas, context);
    ReplaceRuntimeDiagnostics(std::move(render_state.diagnostics));
  }
}

void SrSVGDOM::ApplyAnimations(const std::vector<Node*>& targets,
                               double seconds, const SrSVGBox* viewport) const {
  if (!root_ || targets.empty())
    return;
  using Phase = element::SrSVGNode::SamplePhase;
  // mpath reads the current geometry, including when the motion target is
  // itself a path. Sample all d tracks before evaluating any consumers.
  for (auto* node : targets) {
    if (node->Tag() == Tag::kPath)
      static_cast<element::SrSVGNode*>(node)->ApplyAnimationTracks(
          seconds, id_mapper_, Phase::kPath);
  }
  bool has_patterns = false;
  SrSVGRenderContext lengths{};
  lengths.dpi = RenderDpi(dpi_);
  auto update_viewport = [&] {
    lengths.view_port =
        viewport ? *viewport : root_->ResolveImplicitViewport(lengths.dpi);
    lengths.view_box = root_->viewBox();
    if (!serval_svg_valid_box(&lengths.view_box))
      lengths.view_box = lengths.view_port;
  };
  auto sample = [&](element::SrSVGNode* node, Phase phase) {
    const auto local = node->DefinitionContext(lengths);
    node->ApplyAnimationTracks(seconds, id_mapper_, phase, default_color_,
                               &local);
  };
  update_viewport();
  for (auto* node : targets) {
    if (node->IsSVGNode()) {
      sample(static_cast<element::SrSVGNode*>(node), Phase::kProperties);
      // Targets are parent-first. A sampled viewBox (or intrinsic size)
      // establishes the percentage basis for this frame's descendants.
      if (node == root_)
        update_viewport();
      has_patterns |= node->Tag() == Tag::kPattern;
    } else if (node->Tag() == Tag::kStop) {
      static_cast<element::SrSVGStop*>(node)->ApplyAnimationTracks(
          seconds, id_mapper_, default_color_.value_or(NSVG_RGB(0, 0, 0)));
    }
  }
  if (!has_patterns || !id_mapper_)
    return;
  // Animated hrefs are now available. Visit each template before its consumers,
  // following static intermediates without scanning the rest of the document.
  std::unordered_set<element::SrSVGPattern*> visited;
  std::vector<element::SrSVGPattern*> chain;
  for (auto* target : targets) {
    if (target->Tag() != Tag::kPattern)
      continue;
    auto* pattern = static_cast<element::SrSVGPattern*>(target);
    while (chain.size() < kSVGMaxDepth && visited.insert(pattern).second) {
      chain.push_back(pattern);
      if (!pattern->has_href())
        break;
      auto it = id_mapper_->find(pattern->href());
      if (it == id_mapper_->end() || !it->second ||
          it->second->Tag() != Tag::kPattern)
        break;
      pattern = static_cast<element::SrSVGPattern*>(it->second);
    }
    while (!chain.empty()) {
      auto* item = chain.back();
      chain.pop_back();
      if (item->HasAnimations())
        sample(item, Phase::kPattern);
    }
  }
}

void SrSVGDOM::RenderAtTime(canvas::SrCanvas* canvas, double seconds) const {
  const AnimationFrame frame{animations_.SamplingTargets(*this)};
  ApplyAnimations(frame.targets, seconds);
  if (root_ && canvas)
    RenderFrame(canvas, root_->ResolveImplicitViewport(RenderDpi(dpi_)),
                seconds);
}

void SrSVGDOM::RenderAtTime(canvas::SrCanvas* canvas, SrSVGBox view_port,
                            double seconds) const {
  const AnimationFrame frame{animations_.SamplingTargets(*this)};
  ApplyAnimations(frame.targets, seconds, &view_port);
  RenderFrame(canvas, view_port, seconds);
}

bool SrSVGDOM::HasAnimations() const {
  return !animations_.Targets(nodes_).empty();
}

double SrSVGDOM::AnimationTimelineEndSeconds() const {
  return animations_.TimelineEndSeconds(*this);
}

const SrSVGDiagnostic* SrSVGDOM::last_diagnostic() const {
  return diagnostics_.empty() ? nullptr : &diagnostics_.back();
}

void SrSVGDOM::SetBuildDiagnostics(std::vector<SrSVGDiagnostic> diagnostics) {
  diagnostics_ = std::move(diagnostics);
  static_diagnostic_count_ = diagnostics_.size();
}

void SrSVGDOM::ReplaceRuntimeDiagnostics(
    std::vector<SrSVGDiagnostic> diagnostics) const {
  diagnostics_.resize(static_diagnostic_count_);
  diagnostics_.insert(diagnostics_.end(),
                      std::make_move_iterator(diagnostics.begin()),
                      std::make_move_iterator(diagnostics.end()));
}

void SrSVGDOM::AnimationCache::RemoveTarget(Node* target) {
  RemovePointer(targets_, target);
}

void SrSVGDOM::AnimationCache::InitializeEmpty() {
  targets_.clear();
  initialized_ = true;
  end_ = 0.0;
}

void SrSVGDOM::AnimationCache::Rebuild(const std::list<Node*>& nodes) {
  targets_.clear();
  for (auto* node : nodes) {
    if (node && node->HasAnimations())
      targets_.push_back(node);
  }
  initialized_ = true;
  InvalidateTiming();
}

const std::vector<SrSVGDOM::Node*>& SrSVGDOM::AnimationCache::Targets(
    const std::list<Node*>& nodes) {
  if (!initialized_)
    Rebuild(nodes);
  return targets_;
}

const std::vector<SrSVGDOM::Node*>& SrSVGDOM::AnimationCache::SamplingTargets(
    const SrSVGDOM& dom) {
  Targets(dom.nodes_);
  if (ordered_ || targets_.size() < 2)
    return targets_;

  // An href track can precede its target's animated ancestors. Sample
  // parents first without changing the document order of tracks per target.
  // Cache this order across frames and single-track removals.
  auto depth = [&dom](Node* node) {
    if (dom.edits_)
      return dom.edits_->links.at(node).depth;
    int result = 0;
    for (auto* p = node->authored_parent_; p; p = p->authored_parent_)
      ++result;
    return result;
  };
  auto before = [&](Node* a, Node* b) {
    return depth(a) < depth(b);
  };
  if (!std::is_sorted(targets_.begin(), targets_.end(), before))
    std::stable_sort(targets_.begin(), targets_.end(), before);
  ordered_ = true;
  return targets_;
}

double SrSVGDOM::AnimationCache::ScanTimeline(const SrSVGDOM& dom) {
  double end = 0.0;
  bool cacheable = true;
  // Only bound effects can request frames. All tracks remain in the ID map
  // so a valid effect can still use an unbound track's begin or end time.
  for (auto* target : Targets(dom.nodes_)) {
    const auto* tracks = AnimationList(target);
    if (!tracks)
      continue;
    for (auto* track : *tracks) {
      end = std::max(end, track->LastChangeSeconds(dom.id_mapper_));
      cacheable &= track->source_.has_value();
      if (std::isinf(end)) {
        end_ = end;
        return end;
      }
    }
  }
  if (cacheable)
    end_ = end;
  return end;
}

// Id mapper should only ref to an svg node, but should never copy or delete
// them. They will be released within the svg dom deconstruction process while
// svg node delete their children iteratively
SrSVGDOM::~SrSVGDOM() {
  if (id_mapper_) {
    delete id_mapper_;
    id_mapper_ = nullptr;
  }

  for (auto* node : nodes_) {
    delete node;
  }
}

}  // namespace parser
}  // namespace svg
}  // namespace serval
