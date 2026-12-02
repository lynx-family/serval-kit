// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_H_
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "markdown/element/markdown_attachments.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_node.h"
#include "textra/i_canvas_helper.h"
#include "textra/style.h"
namespace serval::markdown {
class MarkdownDrawable;
class MarkdownCanvasExtend;
class MarkdownLayoutNode;

// Render-thread state. Node ownership belongs to MarkdownRenderNodeOwner;
// parent/child links are non-owning and never reference layout nodes.
class MarkdownRenderNode : protected MarkdownNode {
 public:
  struct RenderParams {
    tttext::ICanvasHelper* canvas;
    // Content uses [0, max_char_count); decorations include max_char_count.
    int32_t max_char_count{std::numeric_limits<int32_t>::max()};
    MarkdownDrawable* cursor{nullptr};
    // Layout-computed bounds local to the cursor's paragraph. Empty hides it.
    RectF cursor_bounds{};
    MarkdownCanvasExtend* canvas_extend{nullptr};
  };
  struct ScrollViewport {
    // Sum of scroll offsets on the target element and all its ancestors.
    PointF scroll_offset{};
    // Absolute origin for coordinates local to the target element's content.
    PointF content_origin{};
    // Absolute intersection of clipping viewports, including ancestors above
    // the queried subtree. nullopt means no clipping; an empty rect hides it.
    std::optional<RectF> viewport;
  };
  enum class RectType { kSelection, kLineBounding, kCharBounding };
  enum class RectCoordinate { kAbsolute, kRelative };
  enum class CharRangeType { kChar, kWord, kSentence, kParagraph };

  MarkdownRenderNode();
  ~MarkdownRenderNode() override;
  int GetSign() const { return sign_; }
  void SetSign(int sign) { sign_ = sign; }

  void AppendChild(MarkdownRenderNode* child);
  MarkdownRenderNode* GetParent() const;
  MarkdownRenderNode* GetPrevious() const;
  MarkdownRenderNode* GetNext() const;
  MarkdownRenderNode* GetFirstChild() const;
  MarkdownRenderNode* GetLastChild() const;
  int32_t GetChildCount() const;

  // Position/bounds are parent-relative (absolute for the root). Size changes
  // the viewport, keeping measured content and character indices unchanged.
  void SetPosition(PointF position);
  void SetSize(SizeF size);
  void SetBounds(RectF bounds);
  PointF GetPosition() const { return {rect_.GetLeft(), rect_.GetTop()}; }
  SizeF GetSize() const { return {rect_.GetWidth(), rect_.GetHeight()}; }
  PointF GetAbsolutePosition() const { return absolute_position_; }
  int32_t GetAbsoluteCharPos() const { return absolute_char_pos_; }
  void Render(RenderParams params);
  int32_t GetCharCount() const;
  int32_t GetLineCount() const;
  RectF GetRect() const { return rect_; }
  RectF GetContentRect() const;
  RectF GetViewportRect() const { return viewport_rect_; }
  RectF GetVisibleRect() const;
  bool ScrollX() const { return scroll_x_; }
  float GetScrollXOffset() const { return scroll_x_offset_; }
  float GetMinScrollXOffset() const;
  bool SetScrollXOffset(float offset);
  bool ClipToBounds() const { return scroll_x_ || clip_to_bounds_; }
  // char_pos is an absolute character index in this subtree.
  ScrollViewport GetScrollViewportByCharPos(int32_t char_pos) const;
  const Borders& GetBorders() const { return borders_; }
  void SetBorders(Borders borders) { borders_ = borders; }
  const Background& GetBackground() const { return background_; }
  void SetBackground(Background background) {
    background_ = std::move(background);
  }
  // Attach on the render thread. Ranges must be resolved to parsed character
  // indices relative to this node; global attachments belong to the root.
  // Negative indices are relative to this node's current animation budget.
  void AddAttachment(std::unique_ptr<MarkdownTextAttachment> attachment);
  void SetAttachments(
      std::vector<std::unique_ptr<MarkdownTextAttachment>> attachments);
  void ClearAttachments();
  const std::vector<std::unique_ptr<MarkdownTextAttachment>>& GetAttachments()
      const {
    return attachments_;
  }
  // Legacy text click lookup: map the viewport-local point to a character,
  // then return the first matching text attachment with an id. Search this
  // node before its descendants; ranges are compared as stored.
  const MarkdownTextAttachment* GetAttachmentByPoint(PointF point);

  virtual Range GetCharRangeByPoint(PointF point, CharRangeType type);
  virtual void GetSelectionRectByCharPos(std::vector<RectF>* result,
                                         int32_t char_pos_start,
                                         int32_t char_pos_end, RectType type,
                                         RectCoordinate coordinate);
  RectF GetSelectionClosedRectByCharPos(
      int32_t char_pos_start, int32_t char_pos_end,
      RectType type = RectType::kSelection,
      RectCoordinate coordinate = RectCoordinate::kAbsolute);
  virtual void GetContentByCharPos(std::string* result, int32_t char_pos_start,
                                   int32_t char_pos_end);
  // Render-thread drawing updates over an absolute, exclusive-end character
  // range. Writes directly to shared paragraphs; existing glyphs, line layout
  // and geometry remain unchanged.
  virtual void ApplyStyleInRange(const tttext::Style& style, Range range);

 protected:
  // Content traversal never receives a cursor resource or cursor geometry.
  struct DrawParams {
    tttext::ICanvasHelper* canvas;
    int32_t max_char_count;
    MarkdownCanvasExtend* canvas_extend{nullptr};
  };
  virtual void OnRender(DrawParams params);
  void DrawBackground(const DrawParams& params) const;
  void DrawBorder(const DrawParams& params) const;
  void DrawChildren(DrawParams params) const;
  void DrawAttachments(const DrawParams& params, AttachmentLayer layer);
  float GetBorderRadius() const;
  void RenderContent(DrawParams params);
  PointF ToContentPoint(PointF point) const;
  RectF ClipRectToViewports(RectF rect) const;

  struct Geometry {
    float width{0};
    float height{0};
    int32_t char_count{0};
    int32_t line_count{0};
  };
  Geometry geometry_;
  int sign_{0};
  RectF rect_;
  RectF viewport_rect_;
  std::vector<MarkdownRenderNode*> render_children_;
  PointF absolute_position_{};
  int32_t absolute_char_pos_{0};
  Borders borders_{};
  Background background_{};
  bool horizontal_{false};
  bool scroll_x_{false};
  bool clip_to_bounds_{false};
  float scroll_x_offset_{0};

 private:
  // Only the one-way construction step copies geometry from layout to render.
  friend class MarkdownLayoutNode;
  void OffsetPosition(PointF offset);
  void DrawCursor(const RenderParams& params) const;
  const MarkdownTextAttachment* GetAttachmentByCharPos(int32_t char_pos) const;
  std::vector<std::unique_ptr<MarkdownTextAttachment>> attachments_;
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_H_
