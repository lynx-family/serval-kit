// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_PARSER_SRSVGDOM_H_
#define SVG_INCLUDE_PARSER_SRSVGDOM_H_

#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "canvas/SrCanvas.h"
#include "element/SrSVGSVG.h"
#include "parser/SrDOM.h"

namespace serval {
namespace svg {
namespace parser {

struct SrSVGDiagnostic {
  SrSVGDiagnosticCode code{SR_SVG_DIAGNOSTIC_NONE};
  std::string message;
  std::string subject;
  bool fatal{false};
};

class SrSVGDOM {
 public:
  using Node = element::SrSVGNodeBase;

  static std::unique_ptr<SrSVGDOM> make(const char*, size_t,
                                        std::vector<SrSVGDiagnostic>*);
  // Start with just an SVG viewport, without parsing an XML document.
  static std::unique_ptr<SrSVGDOM> MakeEmpty(const std::string& root_id = {});
  SrSVGDOM(const SrSVGDOM&) = delete;
  SrSVGDOM& operator=(const SrSVGDOM&) = delete;
  ~SrSVGDOM();
  explicit SrSVGDOM(element::SrSVGSVG* root, element::IDMapper* id_mapper,
                    std::list<element::SrSVGNodeBase*>&& holder,
                    std::shared_ptr<SrDOM> xml_dom)
      : root_(root),
        id_mapper_(id_mapper),
        nodes_(std::move(holder)),
        xml_dom_(xml_dom) {}

  Node* Root() const { return root_; }
  size_t Size() const { return nodes_.size(); }

  // Query the XML factory without allocating a temporary node.
  static std::optional<element::SrSVGTag> ElementTag(const char* name);

  // Edit between frames on the rendering thread. The node pointer is its
  // identity. The optional SVG id is only for document-local references.
  std::unique_ptr<Node> CreateElement(const char* name,
                                      const std::string& id = {}) const;
  std::unique_ptr<Node> CreateTextNode(const char* text) const;
  Node* GetElementById(const std::string& id) const;
  // Walk document order, including anonymous definitions, SMIL and raw text.
  Node* FirstChild(Node* parent);
  Node* NextSibling(Node* node);
  // Insert takes ownership on success. The next sibling, if any, belongs
  // to the same document parent, even when it does not paint.
  bool InsertBefore(Node* parent, std::unique_ptr<Node>& child,
                    Node* before = nullptr);
  // Reparent a connected subtree without releasing or recreating its nodes.
  bool MoveBefore(Node* parent, Node* node, Node* before = nullptr);
  // Remove each element once. A parent can be released before its children.
  // Descendants stop resolving by id but stay alive for their callbacks.
  std::unique_ptr<Node> RemoveChild(Node* node);
  // SetAttribute and RemoveAttribute both return false for "style".
  // Inline style is parsed only when loading XML. Edit individual properties
  // such as "fill" or "stroke" at runtime.
  bool SetAttribute(Node* node, const char* name, const char* value);
  // Remove a presentation attribute and its SMIL base value. Replace an
  // animate node to remove timing attributes.
  bool RemoveAttribute(Node* node, const char* name);
  // Packed ARGB. An absent value restores inheritance from the parent.
  void SetComputedColor(Node* node, std::optional<uint32_t> color);

  float dpi_{0.f};
  std::optional<uint32_t> default_color_;
  void SetDefaultColor(uint32_t color);
  void ResetDefaultColor();
  void Render(canvas::SrCanvas* canvas) const;
  void Render(canvas::SrCanvas* canvas, SrSVGBox view_port) const;
  void RenderAtTime(canvas::SrCanvas* canvas, double seconds) const;
  void RenderAtTime(canvas::SrCanvas* canvas, SrSVGBox view_port,
                    double seconds) const;
  bool HasAnimations() const;
  double AnimationTimelineEndSeconds() const;
  const std::vector<SrSVGDiagnostic>& diagnostics() const {
    return diagnostics_;
  }
  const SrSVGDiagnostic* last_diagnostic() const;
  void SetBuildDiagnostics(std::vector<SrSVGDiagnostic> diagnostics);
  void ReplaceRuntimeDiagnostics(
      std::vector<SrSVGDiagnostic> diagnostics) const;
  void BindTargetAnimations();

 private:
  // nodes_ owns nodes in document order. A subtree is a contiguous range,
  // including definitions and tracks that do not occur in the paint list.
  using Position = std::list<Node*>::iterator;
  struct Link {
    Position first;
    Position last;
    int depth;
    // Tracks in this subtree form a contiguous slice in EditIndex::tracks.
    int track_count;
    uint64_t order;  // Increasing labels in nodes_, with gaps for edits.
  };
  struct EditIndex {
    std::unordered_map<Node*, Link> links;
    std::vector<Node*> tracks;
    // XML resolves duplicate IDs to the last declaration. Link just those
    // collisions in parse order so any node can be removed in constant time.
    struct IdLink {
      Node* previous{nullptr};
      Node* next{nullptr};
    };
    std::unordered_map<Node*, IdLink> duplicate_ids;
    // Count even unresolved references so removing one track cannot hide
    // another track that is waiting for the same ID.
    std::unordered_map<std::string, size_t> target_ids;
  };
  bool EnsureEditIndex();
  bool CanInsert(Node* parent, Node* node, Node* before) const;
  void UpdateLast(Node* parent, Position previous, Position last);
  void Mount(Node* parent, Node* node, Node* before);
  void Unmount(Node* node);
  void AdjustTrackCount(Node* parent, int delta);
  void AssignOrder(const Link& range, size_t count);
  size_t TrackOffset(Node* node) const;
  static std::vector<element::SrSVGAnimation*>* AnimationList(Node* target);
  void BindAnimation(element::SrSVGAnimation* track, bool in_order = true);
  void UpdateAnimationHref(element::SrSVGAnimation* track, const char* name,
                           const char* value);
  void UnbindAnimation(element::SrSVGAnimation* track);
  void ApplyAnimations(const std::vector<Node*>& targets, double seconds,
                       SrSVGBox view_port = {}) const;
  void RenderFrame(canvas::SrCanvas* canvas, SrSVGBox view_port,
                   std::optional<double> seconds) const;
  void Disconnect(Node* node);
  void RefreshInheritance(const Link& subtree, const char* name);
  void RefreshMotionPath(Node* motion);
  // Returns true when the resolved target changed.
  bool UnregisterId(Node* node);
  bool ChangeId(Node* node, const std::string& id);

  // Non-owning animation targets and derived timing only. The embedding
  // renderer supplies playback time and decides when to request a frame.
  class AnimationCache {
   public:
    void InitializeEmpty();
    void Rebuild(const std::list<Node*>& nodes);
    const std::vector<Node*>& Targets(const std::list<Node*>& nodes);
    const std::vector<Node*>& SamplingTargets(const SrSVGDOM& dom);
    void InvalidateOrder() { ordered_ = false; }
    void AddTarget(Node* target) {
      targets_.push_back(target);
      InvalidateOrder();
    }
    void RemoveTarget(Node* target);
    void InvalidateTiming() { end_.reset(); }
    double TimelineEndSeconds(const SrSVGDOM& dom);

   private:
    bool initialized_{false};
    bool ordered_{false};
    std::vector<Node*> targets_;
    std::optional<double> end_;
  };

  element::SrSVGSVG* root_;
  element::IDMapper* id_mapper_;
  std::list<element::SrSVGNodeBase*> nodes_;
  //release SrDOM after rendering is complete
  std::shared_ptr<SrDOM> xml_dom_;
  mutable std::vector<SrSVGDiagnostic> diagnostics_;
  mutable size_t static_diagnostic_count_{0};
  std::unique_ptr<EditIndex> edits_;
  mutable AnimationCache animations_;
};

}  // namespace parser
}  // namespace svg
}  // namespace serval

#endif  // SVG_INCLUDE_PARSER_SRSVGDOM_H_
