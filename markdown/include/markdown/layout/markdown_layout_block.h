// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_BLOCK_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_BLOCK_H_

#include <cstdint>
#include <memory>
#include <optional>

#include "markdown/layout/markdown_layout_box_style.h"
#include "markdown/layout/markdown_layout_node.h"
#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_definition.h"

namespace serval::markdown {

class LayoutParagraph;
class MarkdownBackgroundDrawable;
class MarkdownContext;
class MarkdownRenderTree;
class RenderBlock;

struct LayoutConstraints {
  float width_;
  float height_;
  int32_t remaining_lines_{-1};  // Negative is unlimited, zero is exhausted.
  // Required for text and inline content. Borrowed for this pass only.
  MarkdownContext* context_{nullptr};
  // Width passed to the tree before applying any box spacing or width limits.
  float block_view_width_{0};
  const char* truncation_view_id_{nullptr};  // Borrowed from the layout tree.
};

struct LayoutContent {
  float width_{0};
  float height_{0};
  int32_t line_count_{0};
  bool overflow_{false};
  bool layout_children_{false};
  int32_t char_count_{0};
  bool has_block_view_{false};
  // Last visible paragraph that still needs a document truncation marker.
  LayoutParagraph* truncation_target_{nullptr};
  // A subsequent sibling can overflow even when this subtree fits.
  std::optional<MarkdownTextOverflow> last_text_overflow_{};
};

struct LayoutBox {
  RectF border_rect_;      // Relative to the parent's border box.
  RectF content_rect_;     // Relative to this border box.
  float scroll_width_{0};  // Includes padding and borders.
  LayoutEdges margin_{};
  float space_after_{0};
  int32_t line_count_{0};
  Range char_range_{};  // [start, end) in the text laid out in this pass.
  bool placed_{false};
  bool overflow_{false};
  bool has_block_view_{false};
  // OnTextOverflow reports the last placed element's policy. Layout can run
  // out of space before placing any element, leaving this unset.
  std::optional<MarkdownTextOverflow> text_overflow_{};
};

class LayoutBlock : public LayoutNode {
 public:
  explicit LayoutBlock(
      MarkdownSyntaxType syntax = MarkdownSyntaxType::kUndefined)
      : LayoutBlock(LayoutNodeType::kBlock, syntax) {}

  // Each block owns its box. Its parent sets the border box origin.
  const LayoutBox& Layout(const LayoutConstraints& constraints);
  const LayoutBox& GetLayoutBox() const { return box_; }
  // Top left of the border box in host coordinates after Align.
  PointF GetOrigin() const { return origin_; }
  PointF GetContentOrigin() const {
    const auto& rect = box_.content_rect_;
    return GetOrigin() + PointF{rect.GetLeft(), rect.GetTop()};
  }
  Range GetCharRange() const { return box_.char_range_; }
  bool IsDirty() const { return dirty_; }
  bool HasBoxDecoration() const;
  virtual void ApplyRenderStyle(RenderBlock& block) const;

  LayoutBoxStyle box_style_{};
  uint32_t background_color_{0};
  std::shared_ptr<MarkdownBackgroundDrawable> background_drawable_;
  float space_after_{0};
  bool scroll_x_{false};

  float HorizontalInsets() const {
    const auto insets = ContentInsets();
    return insets.left_ + insets.right_;
  }

 protected:
  explicit LayoutBlock(LayoutNodeType type, MarkdownSyntaxType syntax =
                                                MarkdownSyntaxType::kUndefined)
      : LayoutNode(type, syntax) {}

  virtual bool HasContent() const { return GetFirstChild() != nullptr; }
  virtual void ClearLayout();
  // Containers lay out their children, while leaves return their dimensions.
  virtual LayoutContent MeasureContent(const LayoutConstraints& constraints);
  virtual void LayoutChildren(LayoutContent& content,
                              const LayoutConstraints& limits,
                              const LayoutEdges& insets);
  virtual void AlignContent(PointF document_origin);
  virtual bool NeedsRenderBlock() const;
  // Offset is relative to the nearest retained render parent.
  virtual RenderBlock* AppendRenderNode(MarkdownRenderTree& tree,
                                        RenderBlock& parent,
                                        PointF& offset) const;
  virtual LayoutEdges ContentInsets() const;

 private:
  friend class LayoutListItem;
  friend class LayoutTableRow;
  friend class MarkdownLayoutTree;
  void Align(PointF document_origin);
  LayoutContent LayoutSubtree(LayoutConstraints limits, int32_t char_start);
  void AppendTruncation(LayoutParagraph& paragraph,
                        const LayoutConstraints& limits);
  bool FitsContentWidth() const;
  bool IsGroup() const;
  // A dirty subtree has no layout results left to clear.
  bool dirty_{true};
  LayoutBox box_{};
  PointF origin_;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_BLOCK_H_
