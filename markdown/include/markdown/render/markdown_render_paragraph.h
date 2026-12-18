// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_PARAGRAPH_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_PARAGRAPH_H_

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "markdown/render/markdown_render_node.h"
#include "markdown/utils/markdown_textlayout_headers.h"

namespace serval::markdown {

enum class AttachmentLayer;
class MarkdownTextAttachment;
class MarkdownDrawable;

struct SourceMapping {
  Range source_;
  Range chars_;
};

struct BlockViewPlacement {
  int32_t char_index_;  // Document character index.
  RectF rect_;          // Absolute host coordinates at alignment time.
  std::shared_ptr<MarkdownDrawable> drawable_;
};

struct TruncationPlacement {
  RectF rect_;  // Relative to the paragraph content origin.
  std::shared_ptr<MarkdownDrawable> drawable_;
};

class RenderParagraph final : public RenderNode {
 public:
  struct Placeholder {
    int32_t char_index_;  // Paragraph-local placeholder position.
    bool is_block_view_;
    std::string alt_text_;
    RectF bounds_;  // Relative to the paragraph content origin.
    std::shared_ptr<MarkdownDrawable> drawable_;
  };

  RenderParagraph(const RectF& rect,
                  std::shared_ptr<tttext::Paragraph> paragraph,
                  std::shared_ptr<tttext::LayoutRegion> region,
                  Range char_range = {}, PointF origin = {},
                  std::vector<BlockViewPlacement> block_views = {},
                  std::shared_ptr<const TruncationPlacement> truncation = {},
                  std::vector<Placeholder> placeholders = {})
      : RenderNode(RenderNodeType::kParagraph, rect, char_range, origin),
        paragraph_(std::move(paragraph)),
        region_(std::move(region)),
        block_views_(std::move(block_views)),
        truncation_(std::move(truncation)),
        placeholders_(std::move(placeholders)) {}

  const tttext::Paragraph* GetParagraph() const { return paragraph_.get(); }
  // Textra's LayoutDrawer takes a mutable region pointer.
  tttext::LayoutRegion* GetRegion() const { return region_.get(); }

  const std::vector<BlockViewPlacement>& GetBlockViews() const {
    return block_views_;
  }

  const TruncationPlacement* GetTruncationView() const {
    return truncation_.get();
  }

  void AddInlineAttachment(
      const std::shared_ptr<const MarkdownTextAttachment>& attachment);

  // Paragraph-local [start, end) in laid-out characters. Each placeholder
  // expands to its alt text after slicing, without changing character offsets.
  std::string GetText(Range range) const;

  // Paragraph-local text fragments, excluding block views.
  std::vector<RectF> GetLineRects(uint32_t start, uint32_t end) const;

 private:
  friend class MarkdownRenderTree;

  void UpdateDrawableBounds(bool scrolled) const override;
  void UpdateTruncationBounds() const;

  // The tree owns the style. Geometry and character positions are local to
  // this paragraph, while widths follow the continuous document-wide span.
  struct AttachmentFragment {
    const MarkdownTextAttachment* style_;
    Range range_;
    std::vector<RectF> lines_;
    float offset_width_;
    float total_width_;
  };

  struct InlineAttachment {
    std::shared_ptr<const MarkdownTextAttachment> style_;
    std::vector<RectF> lines_;
    float width_{0};
  };

  struct StyleOverride {
    Range range_;
    std::shared_ptr<const tttext::Style> style_;
  };

  void DrawContent(tttext::ICanvasHelper* canvas, MarkdownContext* context,
                   int32_t max_char_count) const override;
  void DrawAttachments(tttext::ICanvasHelper* canvas, MarkdownContext* context,
                       AttachmentLayer layer, int32_t end) const;

  Range HitTestPagePoint(PointF point, CharRangeType type) const override;
  int32_t GetCharIndexByPoint(PointF local) const;
  Range GetSentenceRange(int32_t index) const;
  uint32_t FirstLineForChar(uint32_t index) const;
  std::vector<Placeholder>::const_iterator FirstPlaceholder(
      int32_t start) const;
  void VisitParagraphs(Range range,
                       const ParagraphVisitor& visit) const override;
  void VisitTextBounds(Range range, TextViewport viewport,
                       const LineVisitor& visit) const override;
  void AppendText(Range range, std::string& text,
                  char separator) const override;
  template <typename Visitor>
  void VisitLineRects(uint32_t start, uint32_t end, RectType type,
                      Visitor visit) const;

  // Region lines refer to the paragraph. Destroy the region first.
  std::shared_ptr<tttext::Paragraph> paragraph_;
  std::shared_ptr<tttext::LayoutRegion> region_;
  std::vector<StyleOverride> style_overrides_;
  std::vector<InlineAttachment> inline_attachments_;
  std::vector<AttachmentFragment> fixed_attachments_;
  std::vector<AttachmentFragment> relative_attachments_;
  std::vector<BlockViewPlacement> block_views_;
  std::shared_ptr<const TruncationPlacement> truncation_;
  std::vector<Placeholder> placeholders_;
  bool truncation_visible_{true};
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_PARAGRAPH_H_
