// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_PARAGRAPH_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_PARAGRAPH_H_

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "markdown/render/markdown_render_node.h"
#include "markdown/utils/markdown_textlayout_headers.h"

namespace serval::markdown {

enum class AttachmentLayer;
class MarkdownTextAttachment;

class RenderParagraph final : public RenderNode {
 public:
  RenderParagraph(const RectF& rect,
                  std::shared_ptr<tttext::Paragraph> paragraph,
                  std::shared_ptr<tttext::LayoutRegion> region,
                  Range char_range = {})
      : RenderNode(RenderNodeType::kParagraph, rect, char_range),
        paragraph_(std::move(paragraph)),
        region_(std::move(region)) {}

  const tttext::Paragraph* GetParagraph() const { return paragraph_.get(); }
  // Textra's LayoutDrawer takes a mutable region pointer.
  tttext::LayoutRegion* GetRegion() const { return region_.get(); }

  void AddInlineAttachment(
      const std::shared_ptr<const MarkdownTextAttachment>& attachment);

 private:
  struct InlineAttachment {
    std::shared_ptr<const MarkdownTextAttachment> style_;
    std::vector<RectF> lines_;
    float width_{0};
  };

  void DrawContent(tttext::ICanvasHelper* canvas, MarkdownContext* context,
                   int32_t max_char_count) const override;
  void DrawAttachments(tttext::ICanvasHelper* canvas, MarkdownContext* context,
                       AttachmentLayer layer, int32_t end) const;

  // Region lines refer to the paragraph. Destroy the region first.
  std::shared_ptr<tttext::Paragraph> paragraph_;
  std::shared_ptr<tttext::LayoutRegion> region_;
  std::vector<InlineAttachment> inline_attachments_;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_PARAGRAPH_H_
