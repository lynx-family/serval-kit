// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_PARAGRAPH_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_PARAGRAPH_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "markdown/layout/markdown_layout_block.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_textlayout_headers.h"

namespace serval::markdown {

class MarkdownTextAttachment;

class LayoutParagraph : public LayoutBlock {
 public:
  explicit LayoutParagraph(
      MarkdownSyntaxType syntax = MarkdownSyntaxType::kParagraph)
      : LayoutBlock(LayoutNodeType::kParagraph, syntax) {}
  explicit LayoutParagraph(
      const tttext::ParagraphStyle& style,
      MarkdownSyntaxType syntax = MarkdownSyntaxType::kParagraph)
      : LayoutBlock(LayoutNodeType::kParagraph, syntax),
        paragraph_style_(style) {}

  tttext::ParagraphStyle paragraph_style_;
  std::optional<tttext::ParagraphHorizontalAlignment> last_line_alignment_;
  // Resolved [start, end) character offsets within this paragraph.
  struct Link {
    Range range_;
    std::string url_;
    std::string title_;
  };
  std::vector<Link> links_;
  std::vector<std::shared_ptr<const MarkdownTextAttachment>>
      inline_attachments_;

  float GetMaxIntrinsicWidth(const LayoutConstraints& limits);

  const tttext::TextLine* GetFirstLine() const {
    return region_ && GetLayoutBox().line_count_ ? region_->GetLine(0)
                                                 : nullptr;
  }

 protected:
  LayoutContent MeasureContent(const LayoutConstraints& constraints) override;
  RenderBlock* AppendRenderNode(MarkdownRenderTree& tree, RenderBlock& parent,
                                PointF& offset) const override;

 private:
  void BuildParagraph(const LayoutConstraints& limits);
  // Only placeholders depend on the width used to prepare the runs.
  std::optional<float> placeholder_width_;
  std::shared_ptr<tttext::Paragraph> paragraph_;
  std::shared_ptr<tttext::LayoutRegion> region_;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_PARAGRAPH_H_
