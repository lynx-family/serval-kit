// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_BLOCK_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_BLOCK_H_

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "markdown/element/markdown_attachments.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/layout/markdown_layout_box_style.h"
#include "markdown/layout/markdown_layout_node.h"
#include "markdown/render/markdown_render_node.h"
#include "markdown/style/markdown_style.h"

namespace serval::markdown {

class LayoutBlock;

// Endpoints are on the stroke centerline in block-local coordinates.
struct RenderLineAttachment {
  PointF start_;
  PointF end_;
  MarkdownAttachmentLineStyle style_;
};

struct RenderListMarker {
  RectF rect_;  // Relative to the list item's border box.
  std::shared_ptr<MarkdownDrawable> drawable_;
  std::string alt_text_;
};

class RenderBlock final : public RenderNode {
 public:
  explicit RenderBlock(const RectF& rect, Range char_range = {},
                       PointF origin = {})
      : RenderNode(RenderNodeType::kBlock, rect, char_range, origin),
        viewport_rect_(RectF::MakeWH(rect.GetWidth(), rect.GetHeight())),
        content_width_(rect.GetWidth()) {}
  RenderBlock(const RectF& rect, const LayoutBlock& source);

  const std::vector<const RenderNode*>& GetChildren() const override {
    return children_;
  }

  static bool CanDrawLine(float length, const MarkdownLineStylePart& line);
  void AddLineAttachment(PointF start, PointF end,
                         const MarkdownLineStylePart& line);

  LayoutEdges border_width_{};
  uint32_t border_color_{0};
  float border_radius_{0};
  uint32_t background_color_{0};
  std::shared_ptr<MarkdownBackgroundDrawable> background_drawable_;
  std::vector<RenderLineAttachment> line_attachments_;
  std::unique_ptr<RenderListMarker> marker_;

  // Table height for partial drawing through a given row.
  struct TableRow {
    int32_t char_end_;
    float table_height_;
  };
  std::vector<TableRow> table_rows_;

  bool border_overlay_{false};  // Paint over child backgrounds.
  bool clip_to_viewport_{false};
  bool scroll_x_{false};
  RectF viewport_rect_;  // In block-local coordinates.
  float content_width_;

  // Signed content translation in pixels. Negative values move content left.
  float GetScrollXOffset() const { return scroll_x_offset_; }
  PointF GetGlobalContentOffset() const {
    return GetGlobalOffset() + PointF{scroll_x_offset_, 0};
  }
  bool CanScrollX(float delta_x) const;
  // Always interrupts inertia. Returns whether the clamped offset changed.
  bool SetScrollXOffset(float offset) {
    StopScrollInertia();
    return ApplyScrollXOffset(offset);
  }

  // Release velocity in pixels per second, with the same sign as the drag.
  bool StartScrollInertia(float velocity_x);
  void StopScrollInertia() { scroll_x_velocity_ = 0; }
  bool HasScrollInertia() const { return scroll_x_velocity_ != 0; }
  // Pass the time since the previous frame. Returns whether to redraw,
  // including the final frame. HasScrollInertia() indicates another frame.
  bool AdvanceScrollInertia(float elapsed_ms);

 private:
  friend class MarkdownRenderTree;

  // The root is layout block zero. Flattening can change render node IDs.
  size_t layout_block_id_{0};
  LayoutNodeType layout_block_type_{LayoutNodeType::kBlock};

  float MinScrollXOffset() const;
  bool ApplyScrollXOffset(float offset);
  void UpdateDrawableBounds(bool scrolled) const override;
  float scroll_x_offset_{0};
  float scroll_x_velocity_{0};

  void AppendChild(RenderNode* child);
  Range HitTestPagePoint(PointF point, CharRangeType type) const override;
  void ApplyViewport(TextViewport& viewport) const;
  bool IsPointInViewport(PointF point) const;
  const RenderParagraph* FindParagraph(int32_t index,
                                       TextViewport& viewport) const;
  std::vector<const RenderNode*>::const_iterator FirstChildAtOrAfter(
      int32_t char_index) const;
  template <typename Visitor>
  void VisitChildrenInRange(Range range, Visitor visit) const;
  void AppendText(Range range, std::string& text,
                  char separator) const override;
  void VisitParagraphs(Range range,
                       const ParagraphVisitor& visit) const override;
  void VisitTextBounds(Range range, TextViewport viewport,
                       const LineVisitor& visit) const override;

  enum class ChildOrder { kVertical, kTableRow, kOverlapping };
  ChildOrder child_order_{ChildOrder::kVertical};
  // Non-owning, in paint order. The tree's node pool owns each child.
  std::vector<const RenderNode*> children_;

  void DrawContent(tttext::ICanvasHelper* canvas, MarkdownContext* context,
                   int32_t max_char_count) const override;
  void DrawBorder(tttext::ICanvasHelper* canvas, const RectF& bounds,
                  float radius) const;
  void DrawAttachments(tttext::ICanvasHelper* canvas,
                       MarkdownContext* context) const;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_BLOCK_H_
