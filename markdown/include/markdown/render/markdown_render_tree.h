// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_TREE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_TREE_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "markdown/element/markdown_drawable.h"
#include "markdown/render/markdown_render_block.h"
#include "markdown/render/markdown_render_node.h"
#include "markdown/render/markdown_render_paragraph.h"
#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_marco.h"

namespace serval::markdown {

// One layout result. The pool owns nodes independently of their tree depth.
class L_EXPORT MarkdownRenderTree {
 public:
  explicit MarkdownRenderTree(SizeF size = {});
  explicit MarkdownRenderTree(const RectF& root_rect, Range char_range = {},
                              PointF origin = {},
                              std::string_view source_content = {},
                              std::string_view source_content_id = {});
  MarkdownRenderTree(const MarkdownRenderTree&) = delete;
  MarkdownRenderTree& operator=(const MarkdownRenderTree&) = delete;

  RenderBlock* GetRoot() { return static_cast<RenderBlock*>(nodes_[0].get()); }
  const RenderBlock* GetRoot() const {
    return static_cast<const RenderBlock*>(nodes_[0].get());
  }
  size_t GetNodeCount() const { return nodes_.size(); }
  const RenderNode* GetNode(size_t id) const { return nodes_[id].get(); }

  // Only blocks with horizontal overflow, in tree order (ancestors first).
  const std::vector<const RenderBlock*>& GetScrollableRegions() const {
    return scrollable_regions_;
  }
  // Topmost visible scroll viewport at a page point, or nullptr.
  const RenderBlock* GetScrollableRegionByPoint(PointF point) const;
  RenderBlock* GetScrollableRegionByPoint(PointF point) {
    const auto* block = std::as_const(*this).GetScrollableRegionByPoint(point);
    return block ? MutableBlock(*block) : nullptr;
  }
  // Whether that region can move at least part of the drag. Negative x
  // moves the content left. The query leaves all scroll offsets unchanged.
  bool CanScroll(PointF point, PointF motion) const;
  // Call before swapping trees to copy offsets from the displayed result.
  // Scrollable blocks match by layout ID and type.
  void InheritScrollState(const MarkdownRenderTree& previous);
  void ApplyRootStyle(const LayoutBlock& root);

  // The full input is independent of truncation and the current draw prefix.
  const std::string& GetSourceContent() const { return source_content_; }
  const std::string& GetSourceContentID() const { return source_content_id_; }

  // Source and laid-out character offsets both count Unicode code points.
  // At a syntax gap, starts follow the next run and ends stay with the last.
  int32_t SourceOffsetToCharOffset(int32_t source_offset) const;
  int32_t CharOffsetToSourceOffset(int32_t char_offset) const;
  Range SourceRangeToCharRange(Range source) const;
  Range CharRangeToSourceRange(Range chars) const;

  // Append paragraph-local mappings in document order during tree construction.
  void AppendSourceMappings(Range paragraph,
                            const std::vector<SourceMapping>& mappings);

  struct Link {
    Range range_;
    std::string url_;
    std::string title_;
    const RenderParagraph* paragraph_;

    L_EXPORT std::string GetContent() const;
  };

  // Document order and global offsets, limited to laid-out characters.
  // Paragraph, image and view pointers belong to this render result.
  const std::vector<Link>& GetLinks() const { return links_; }
  const std::vector<MarkdownImage>& GetImages() const { return images_; }
  // Includes inline, block and replacement views. Truncation and cursor
  // views are outside the document character range.
  const std::vector<MarkdownInlineView>& GetInlineViews() const {
    return inline_views_;
  }
  void AddLink(Link link) { links_.push_back(std::move(link)); }
  void AddImage(MarkdownImage image) { images_.push_back(std::move(image)); }
  void AddInlineView(MarkdownInlineView view) {
    inline_views_.push_back(std::move(view));
  }

  // Page coordinates after scrolling and clipping. Results point into the
  // corresponding document-order list and share this render tree's lifetime.
  std::vector<const Link*> GetLinksByViewRect(RectF view_rect) const;
  std::vector<const MarkdownImage*> GetImageByViewRect(RectF view_rect) const;

  // Attach after building the tree. Fixed ranges are distributed immediately.
  // Negative endpoints count back from the visible prefix at Draw time,
  // with -1 denoting its exclusive end.
  void AddTextAttachments(
      std::vector<std::unique_ptr<MarkdownTextAttachment>> attachments);
  const std::vector<std::unique_ptr<MarkdownTextAttachment>>&
  GetTextAttachments() const {
    return attachments_;
  }
  void ClearAttachments();

  struct ClickTarget {
    const Link* link_{nullptr};
    const MarkdownImage* image_{nullptr};
    const MarkdownTextAttachment* attachment_{nullptr};
  };

  // Hit visible content at a page point, using the same prefix as Draw.
  // Only the first match (link, image, then attachment with an ID) is set.
  // The tree owns the result's targets. ClearAttachments invalidates attachments.
  ClickTarget GetClickTargetByPoint(
      PointF point, int32_t max_char_count = RenderNode::kAllChars) const;

  // Document [start, end) in laid-out characters. Include list markers at
  // item starts and paragraph or cell separators at complete paragraph ends.
  std::string GetText(Range range) const;

  // Apply text and background colors to laid-out document chars [start, end).
  // Overrides belong to this render result and do not trigger layout.
  void ApplyStyleInRange(const MarkdownBaseStylePart& style, Range range);

  // Account for scrolling when locating a laid-out character, even outside
  // the viewport. No selectable text returns -1 or an empty range.
  using CharRangeType = RenderNode::CharRangeType;
  int32_t GetCharIndexByPoint(PointF point) const;
  Range GetCharRangeByPoint(PointF point,
                            CharRangeType type = CharRangeType::kChar) const;

  // Document [start, end) in laid-out characters, in page coordinates after
  // scrolling. All text bounds skip block views and follow document order.
  // Character boxes keep the selected runs' vertical bounds without clipping.
  std::vector<RectF> GetTextCharBoundingRect(Range range) const;
  // Fully clipped lines keep a zero-width or zero-height box at the edge.
  std::vector<RectF> GetTextLineBoundingRect(Range range) const;
  // Union of visible line boxes, or an empty rect if no text is visible.
  RectF GetTextBoundingRect(Range range) const;

  // Publish the native view even when a prefix skips its paragraph.
  void UpdateTruncationBounds(
      int32_t max_char_count = RenderNode::kAllChars) const;

  // Draw the first max_char_count laid-out characters without relayout.
  void Draw(tttext::ICanvasHelper* canvas, MarkdownContext* context,
            int32_t max_char_count = RenderNode::kAllChars) const;

  struct TypewriterFrame {
    int32_t max_char_count_;
    RectF cursor_rect_{};  // Page coordinates after scrolling.
    std::shared_ptr<MarkdownDrawable> cursor_{};
    std::optional<RectF> clip_{};

    // Use the same host origin as MarkdownLayoutTree::Align.
    void AlignCursor(PointF document_origin = {}) const {
      if (cursor_) {
        cursor_->Align(document_origin.x_ + cursor_rect_.GetLeft(),
                       document_origin.y_ + cursor_rect_.GetTop());
      }
    }
  };

  // Publish page-space bounds on the render thread without Align or Draw.
  // The prefix controls the truncation view. Pass a prepared frame to also
  // position the custom cursor. All laid-out placeholders keep full bounds.
  void UpdateDrawableBounds(
      int32_t max_char_count = RenderNode::kAllChars) const {
    UpdateDrawableBounds(TypewriterFrame{max_char_count});
  }
  void UpdateDrawableBounds(const TypewriterFrame& frame) const;

  void SetTypewriterCursor(const MarkdownTypewriterCursorStylePart& style,
                           std::shared_ptr<MarkdownDrawable> custom_cursor);
  // The cursor follows the next laid-out character. At the end of a stream
  // it stays to the right of the final character until content is complete.
  // Prepare again after scrolling. Drawing a prepared frame never measures.
  TypewriterFrame PrepareTypewriterFrame(MarkdownContext* context,
                                         int32_t max_char_count,
                                         bool content_complete);
  void Draw(tttext::ICanvasHelper* canvas, MarkdownContext* context,
            const TypewriterFrame& frame) const;

  // Each direct child of the render root is one region, in paint order.
  const std::vector<const RenderNode*>& GetRegions() const {
    return GetRoot()->GetChildren();
  }
  int32_t GetRegionCount() const { return GetRoot()->GetChildCount(); }
  const RenderNode* GetRegion(size_t index) const {
    return GetRegions()[index];
  }
  // Full region bounds in page coordinates, including the root's scroll.
  RectF GetRegionRect(size_t index) const;
  // Return -1 for the root itself or a character outside the laid-out text.
  int32_t GetRegionIndexByNode(const RenderNode& node) const;
  int32_t GetRegionIndexByCharIndex(int32_t char_index) const;
  // Region ranges include both endpoints, as in MarkdownDocument. An empty
  // result is {-1, -1}. The viewport lookup assumes non-overlapping regions
  // in vertical order and includes both neighbors at a gap.
  Range GetShowedRegions(float top, float bottom) const;
  Range GetChangedRegionsWhenAnimationUpdated(int32_t from_step,
                                              int32_t to_step) const;

  // Only blocks can contain children. Paragraphs own their inline runs.
  template <typename T, typename... Args>
  T* AppendChild(RenderBlock* parent, const RectF& rect, Args&&... args) {
    auto node = std::make_unique<T>(rect, std::forward<Args>(args)...);
    auto* child = node.get();
    AppendNode(*parent, std::move(node));
    return child;
  }

 private:
  // Traversal exposes read-only children. The tree owns the mutable nodes.
  RenderBlock* MutableBlock(const RenderBlock& block) {
    return static_cast<RenderBlock*>(nodes_[block.GetId()].get());
  }
  RenderParagraph* MutableParagraph(const RenderParagraph& paragraph) const {
    return static_cast<RenderParagraph*>(nodes_[paragraph.GetId()].get());
  }
  void AppendNode(RenderBlock& parent, std::unique_ptr<RenderNode> node);
  void UpdateFrameBounds(const TypewriterFrame& frame) const;
  void PrepareDefaultCursor(MarkdownContext* context, float text_size);
  RectF GetImageBounds(const MarkdownImage& image) const;
  std::vector<RectF> GetTextRects(Range range,
                                  MarkdownSelection::RectType type) const;
  void DistributeAttachment(size_t index, Range range, bool relative,
                            std::vector<RenderParagraph*>& touched) const;

  std::vector<std::unique_ptr<RenderNode>> nodes_;
  std::vector<const RenderBlock*> scrollable_regions_;
  std::string source_content_;
  std::string source_content_id_;
  std::vector<SourceMapping> source_mappings_;
  std::vector<Link> links_;
  std::vector<MarkdownImage> images_;
  std::vector<MarkdownInlineView> inline_views_;
  std::vector<std::unique_ptr<MarkdownTextAttachment>> attachments_;
  std::vector<RenderParagraph*> fixed_attachment_paragraphs_;
  std::vector<size_t> relative_attachment_indices_;
  RenderParagraph* truncation_paragraph_{nullptr};
  MarkdownVerticalAlign cursor_align_{MarkdownVerticalAlign::kBaseline};
  bool use_default_cursor_{true};
  float cursor_text_size_{0};
  std::shared_ptr<MarkdownDrawable> cursor_;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_TREE_H_
