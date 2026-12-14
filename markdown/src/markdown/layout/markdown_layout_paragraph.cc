// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_paragraph.h"

#include "markdown/element/markdown_context.h"
#include "markdown/layout/markdown_layout_inline.h"
#include "markdown/render/markdown_render_tree.h"
#include "markdown/utils/markdown_platform.h"

namespace serval::markdown {

void LayoutParagraph::BuildParagraph(const LayoutConstraints& limits) {
  region_.reset();
  paragraph_ = tttext::Paragraph::Create();
  paragraph_->SetParagraphStyle(&paragraph_style_);
  if (limits.context_->GetAllowBreakAroundPunctuation()) {
    paragraph_->GetParagraphStyle().AllowBreakAroundPunctuation(true);
  }
  for (auto* child = GetFirstChild(); child; child = child->GetNext()) {
    static_cast<const LayoutInline*>(child)->AppendToParagraph(*paragraph_,
                                                               limits);
  }
}

float LayoutParagraph::GetMaxIntrinsicWidth(const LayoutConstraints& limits) {
  if (!GetFirstChild()) {
    return 0;
  }
  BuildParagraph(limits);
  // Textra needs formatted runs for GetMaxIntrinsicWidth(). An empty region
  // stops LayoutEx after shaping, before it breaks or positions any lines.
  tttext::LayoutRegion shape_only(0, 0);
  tttext::TTTextContext text_context;
  text_context.SetHarmonyShaperForceLowAPI(
      limits.context_->IsHarmonyShaperForceLowAPI());
  limits.context_->GetTextLayout()->LayoutEx(paragraph_.get(), &shape_only,
                                             text_context);
  const float max_width = paragraph_->GetMaxIntrinsicWidth();

  for (auto* child = GetFirstChild(); child; child = child->GetNext()) {
    if (child->GetType() == LayoutNodeType::kPlaceholder) {
      // Rebuild width-dependent delegates with the assigned column width.
      paragraph_.reset();
      break;
    }
  }
  return max_width;
}

LayoutContent LayoutParagraph::MeasureContent(const LayoutConstraints& limits) {
  if (!GetFirstChild()) {
    return {};
  }
  // Reuse prepared text runs only until the first layout. Published render
  // trees retain their own paragraph and region across subsequent layouts.
  if (!paragraph_ || region_) {
    BuildParagraph(limits);
  }
  auto* context = limits.context_;
  auto& style = paragraph_->GetParagraphStyle();
  // Table columns have already been sized by the intrinsic-width pass.
  const auto width_mode = GetParent()->GetType() == LayoutNodeType::kTableCell
                              ? tttext::LayoutMode::kDefinite
                              : MarkdownPlatform::GetParagraphWidthMode(style);
  region_ = std::make_shared<tttext::LayoutRegion>(
      limits.width_, limits.height_, width_mode, tttext::LayoutMode::kAtMost);
  tttext::TTTextContext text_context;
  text_context.SetHarmonyShaperForceLowAPI(
      context->IsHarmonyShaperForceLowAPI());
  const auto max_lines = style.GetMaxLines();
  if (limits.remaining_lines_ > 0 &&
      static_cast<uint32_t>(limits.remaining_lines_) < max_lines) {
    style.SetMaxLines(limits.remaining_lines_);
  }
  context->GetTextLayout()->LayoutEx(paragraph_.get(), region_.get(),
                                     text_context);
  style.SetMaxLines(max_lines);
  const auto lines = region_->GetLineCount();
  auto* last_line = lines ? region_->GetLine(lines - 1) : nullptr;
  if (last_line && last_line_alignment_) {
    last_line->ModifyHorizontalAlignment(*last_line_alignment_);
  }
  const auto char_count = last_line ? last_line->GetEndCharPos() : 0;
  const bool overflow =
      region_->DidExceedMaxLines() ||
      (region_->IsFullFilled() &&
       (lines == 0 || char_count < paragraph_->GetCharCount()));
  return {.width_ = MarkdownPlatform::GetMdLayoutRegionWidth(region_.get()),
          .height_ = MarkdownPlatform::GetMdLayoutRegionHeight(region_.get()),
          .line_count_ = static_cast<int32_t>(lines),
          .overflow_ = overflow,
          .char_count_ = static_cast<int32_t>(char_count)};
}

RenderBlock* LayoutParagraph::AppendRenderNode(MarkdownRenderTree& tree,
                                               RenderBlock& parent,
                                               PointF& offset) const {
  auto* block = LayoutBlock::AppendRenderNode(tree, parent, offset);
  if (region_) {
    auto rect = GetLayoutBox().content_rect_;
    rect.Offset(offset.x_, offset.y_);
    auto* paragraph = tree.AppendChild<RenderParagraph>(
        block, rect, paragraph_, region_, GetCharRange());
    for (const auto& attachment : inline_attachments_) {
      paragraph->AddInlineAttachment(attachment);
    }
  }
  // Inline children are already represented by the paragraph runs.
  return nullptr;
}

}  // namespace serval::markdown
