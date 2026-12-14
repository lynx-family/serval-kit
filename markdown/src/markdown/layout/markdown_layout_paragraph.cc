// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_paragraph.h"

#include <algorithm>

#include "markdown/element/markdown_context.h"
#include "markdown/layout/markdown_layout_inline.h"
#include "markdown/render/markdown_render_tree.h"
#include "markdown/utils/markdown_platform.h"

namespace serval::markdown {
namespace {

void LayoutIntoRegion(tttext::Paragraph& paragraph,
                      tttext::LayoutRegion& region, MarkdownContext& context) {
  tttext::TTTextContext text_context;
  text_context.SetHarmonyShaperForceLowAPI(
      context.IsHarmonyShaperForceLowAPI());
  context.GetTextLayout()->LayoutEx(&paragraph, &region, text_context);
}

float MeasureIntrinsicWidth(tttext::Paragraph& paragraph,
                            MarkdownContext& context) {
  // Textra needs formatted runs for GetMaxIntrinsicWidth(). An empty region
  // stops LayoutEx after shaping, before it breaks or positions any lines.
  tttext::LayoutRegion shape_only(0, 0);
  LayoutIntoRegion(paragraph, shape_only, context);
  return paragraph.GetMaxIntrinsicWidth();
}

}  // namespace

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
  const float max_width = MeasureIntrinsicWidth(*paragraph_, *limits.context_);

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
  // Inline resources keep the viewport width. AtMost text can discover its
  // own width unless an alignment needs a finite right edge up front.
  float width = scroll_x_ ? box_style_.max_width_ : limits.width_;
  const auto natural_width = [&](float intrinsic) {
    return std::max(limits.width_, intrinsic + style.GetFirstLineIndentInPx());
  };
  const bool unbounded = scroll_x_ && width <= 0 &&
                         width_mode == tttext::LayoutMode::kAtMost &&
                         !last_line_alignment_;
  if (unbounded) {
    width = tttext::LAYOUT_MAX_UNITS;
  } else if (scroll_x_ && width <= 0) {
    width = natural_width(MeasureIntrinsicWidth(*paragraph_, *context));
  }
  const auto layout = [&](float region_width, tttext::LayoutMode mode) {
    region_ = std::make_shared<tttext::LayoutRegion>(
        region_width, limits.height_, mode, tttext::LayoutMode::kAtMost);
    LayoutIntoRegion(*paragraph_, *region_, *context);
  };
  const auto max_lines = style.GetMaxLines();
  if (limits.remaining_lines_ > 0 &&
      static_cast<uint32_t>(limits.remaining_lines_) < max_lines) {
    style.SetMaxLines(limits.remaining_lines_);
  }
  layout(width, width_mode);
  // Auto direction is resolved during shaping. RTL start is right-aligned,
  // so the reported width must include the space to the left of the text.
  if (width_mode == tttext::LayoutMode::kAtMost &&
      style.GetHorizontalAlign() ==
          tttext::ParagraphHorizontalAlignment::kStart &&
      paragraph_->GetResolvedWriteDirection() == tttext::WriteDirection::kRTL) {
    if (unbounded) {
      width = natural_width(paragraph_->GetMaxIntrinsicWidth());
    }
    layout(width, tttext::LayoutMode::kDefinite);
  }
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
