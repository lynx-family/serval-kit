// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_H_

#include <textra/i_canvas_helper.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "markdown/layout/markdown_selection.h"
#include "markdown/utils/markdown_definition.h"

namespace serval::markdown {

class MarkdownContext;
class RenderBlock;
class RenderParagraph;

enum class RenderNodeType : uint8_t {
  kBlock,
  kParagraph,
};

class RenderNode {
 public:
  RenderNode(const RenderNode&) = delete;
  RenderNode& operator=(const RenderNode&) = delete;
  virtual ~RenderNode() = default;

  RenderNodeType GetType() const { return type_; }
  size_t GetId() const { return id_; }
  // Snapshot of the layout node's global [start, end) character range.
  Range GetCharRange() const { return char_range_; }
  // The rect is relative to the parent. Page coordinates exclude scrolling.
  const RectF& GetRect() const { return rect_; }
  PointF GetPageOrigin() const { return page_origin_; }
  // Current page position of the node. Its own scroll moves only its content.
  PointF GetGlobalOffset() const { return global_offset_; }
  // Snapshot of this rect's top left in host coordinates at Align time.
  PointF GetOrigin() const { return origin_; }

  static constexpr int32_t kAllChars = std::numeric_limits<int32_t>::max();

  // The canvas is in parent coordinates. The exclusive character limit stays
  // in document coordinates even when drawing a subtree independently.
  void Draw(tttext::ICanvasHelper* canvas, MarkdownContext* context,
            int32_t max_char_count = kAllChars) const {
    DrawIfVisible(canvas, context, max_char_count);
  }

  // The point is in parent coordinates. Results use document indices.
  using CharRangeType = MarkdownSelection::CharRangeType;
  Range HitTest(PointF point, CharRangeType type) const;

  const RenderBlock* GetParent() const { return parent_; }
  const RenderNode* GetPrevious() const;
  const RenderNode* GetNext() const;
  virtual const std::vector<const RenderNode*>& GetChildren() const {
    static const std::vector<const RenderNode*> empty;
    return empty;
  }
  int32_t GetChildCount() const {
    return static_cast<int32_t>(GetChildren().size());
  }
  const RenderNode* GetChild(size_t index) const {
    return GetChildren()[index];
  }
  const RenderNode* GetFirstChild() const {
    const auto& children = GetChildren();
    return children.empty() ? nullptr : children.front();
  }
  const RenderNode* GetLastChild() const {
    const auto& children = GetChildren();
    return children.empty() ? nullptr : children.back();
  }

 protected:
  using RectType = MarkdownSelection::RectType;
  RectF ToPageRect(RectF rect) const {
    rect.Offset(global_offset_.x_, global_offset_.y_);
    return rect;
  }

  // Intersection of ancestor clips in page coordinates.
  struct TextViewport {
    RectType type{RectType::kSelection};
    std::optional<RectF> clip{};

    // Keep fully clipped lines and nested viewports on the nearest edge.
    RectF Clip(const RectF& rect) const {
      if (!clip) {
        return rect;
      }
      return RectF::MakeLTRB(
          std::clamp(rect.GetLeft(), clip->GetLeft(), clip->GetRight()),
          std::clamp(rect.GetTop(), clip->GetTop(), clip->GetBottom()),
          std::clamp(rect.GetRight(), clip->GetLeft(), clip->GetRight()),
          std::clamp(rect.GetBottom(), clip->GetTop(), clip->GetBottom()));
    }
  };
  using ParagraphVisitor = std::function<void(const RenderParagraph&, Range)>;
  using LineVisitor = std::function<void(const RectF&)>;

  RenderNode(RenderNodeType type, const RectF& rect, Range char_range,
             PointF origin)
      : type_(type),
        char_range_(char_range),
        rect_(rect),
        page_origin_{rect.GetLeft(), rect.GetTop()},
        global_offset_(page_origin_),
        origin_(origin) {}

 private:
  friend class MarkdownRenderTree;
  friend class RenderBlock;

  void UpdateGlobalOffset(PointF parent_offset) const {
    global_offset_ = parent_offset + PointF{rect_.GetLeft(), rect_.GetTop()};
  }

  bool DrawIfVisible(tttext::ICanvasHelper* canvas, MarkdownContext* context,
                     int32_t max_char_count) const {
    // Check the end first so zero-length separators at the limit are drawn.
    if (max_char_count == char_range_.end_) {
      max_char_count = kAllChars;
    } else if (max_char_count <= char_range_.start_) {
      return false;
    }
    canvas->Save();
    canvas->Translate(rect_.GetLeft(), rect_.GetTop());
    DrawContent(canvas, context, max_char_count);
    canvas->Restore();
    return true;
  }

  virtual void DrawContent(tttext::ICanvasHelper* canvas,
                           MarkdownContext* context,
                           int32_t max_char_count) const = 0;
  // Refresh the subtree. Only scrolling changes cached page offsets.
  virtual void UpdateDrawableBounds(bool scrolled) const = 0;
  virtual Range HitTestPagePoint(PointF point, CharRangeType type) const = 0;
  // The separator belongs to the last complete paragraph in this subtree.
  virtual void AppendText(Range range, std::string& text,
                          char separator) const = 0;
  virtual void VisitParagraphs(Range range,
                               const ParagraphVisitor& visit) const = 0;
  virtual void VisitTextBounds(Range range, TextViewport viewport,
                               const LineVisitor& visit) const = 0;

  RenderNodeType type_;
  // Siblings are appended in order and never reordered.
  int32_t index_in_parent_{0};
  const RenderBlock* parent_{nullptr};
  size_t id_{0};
  Range char_range_;
  RectF rect_;
  PointF page_origin_;
  mutable PointF global_offset_;
  PointF origin_;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_H_
