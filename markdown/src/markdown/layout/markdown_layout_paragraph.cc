// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_paragraph.h"
#include "markdown/render/markdown_render_node_owner.h"

#include <algorithm>
#include <cassert>
#include <memory>

#include "markdown/element/markdown_context.h"
#include "markdown/render/markdown_render_paragraph.h"
#include "markdown/utils/markdown_platform.h"

namespace serval::markdown {

MarkdownLayoutParagraph::MarkdownLayoutParagraph(MarkdownContext* context)
    : MarkdownLayoutNode(context) {}

MarkdownLayoutParagraph::MarkdownLayoutParagraph(
    MarkdownContext* context, std::unique_ptr<tttext::Paragraph> paragraph)
    : MarkdownLayoutNode(context), paragraph_(std::move(paragraph)) {}

MarkdownLayoutParagraph::~MarkdownLayoutParagraph() = default;

MarkdownLayoutNode::LayoutResult MarkdownLayoutParagraph::OnLayout(
    LayoutParams params) {
  layout_region_ = nullptr;
  if (paragraph_ == nullptr || paragraph_->GetCharCount() == 0) {
    return {};
  }
  // Textra updates paragraph styles and shaping caches during layout. A
  // published render tree reads them, so relayout requires fresh input or the
  // previous render tree to have been released.
  assert(paragraph_.use_count() == 1);
  const float inner_left = paddings_.left_ + borders_.left_.width_;
  const float inner_top = paddings_.top_ + borders_.top_.width_;
  const float inner_right = paddings_.right_ + borders_.right_.width_;
  const float inner_bottom = paddings_.bottom_ + borders_.bottom_.width_;
  region_offset_ = {inner_left, inner_top};
  if (params.height <= inner_top + inner_bottom || params.max_lines == 0) {
    return {.overflow = true, .truncated = false};
  }
  LayoutResult result;
  bool full_filled = false;
  if (context_ != nullptr) {
    auto* text_layout = context_->GetTextLayout();
    if (text_layout != nullptr) {
      text_context_.Reset();
      text_context_.SetHarmonyShaperForceLowAPI(
          context_->IsHarmonyShaperForceLowAPI());
      text_context_.SetLastLineCanOverflow(text_overflow_ ==
                                           MarkdownTextOverflow::kClip);
      layout_region_ = std::make_shared<tttext::LayoutRegion>(
          params.width - inner_left - inner_right,
          params.height - inner_top - inner_bottom, params.width_mode,
          params.height_mode);
      auto& paragraph_style = paragraph_->GetParagraphStyle();
      const auto original_style = paragraph_style;
      const auto current_para_max_lines = original_style.GetMaxLines();
      if (text_overflow_ == MarkdownTextOverflow::kClip) {
        paragraph_style.SetEllipsis("");
      }
      bool use_global_max_line = false;
      if (params.max_lines >= 0 &&
          static_cast<uint32_t>(params.max_lines) <= current_para_max_lines) {
        paragraph_style.SetMaxLines(params.max_lines);
        use_global_max_line = true;
      }
      auto layout_result = text_layout->LayoutEx(
          paragraph_.get(), layout_region_.get(), text_context_);
      paragraph_style = original_style;

      if (layout_region_->IsEmpty()) {
        result.baseline = inner_top;
        result.char_count = 0;
      } else {
        result.baseline =
            inner_top + layout_region_->GetLine(0)->GetLineBaseLine();
        result.char_count = static_cast<int32_t>(
            layout_region_->GetLine(layout_region_->GetLineCount() - 1)
                ->GetEndCharPos());
      }
      result.line_count = static_cast<int32_t>(layout_region_->GetLineCount());
      if (paragraph_->GetCharCount() > result.char_count) {
        if (use_global_max_line ||
            (layout_result == tttext::LayoutResult::kBreakPage &&
             !layout_region_->DidExceedMaxLines())) {
          full_filled = true;
        }
      }
    }
  }
  if (layout_region_ == nullptr) {
    return {.overflow = false, .truncated = false};
  }
  if (layout_region_->IsEmpty() ||
      (text_overflow_ == MarkdownTextOverflow::kEllipsis &&
       layout_region_->GetLayoutedHeight() >
           params.height - inner_top - inner_bottom)) {
    layout_region_ = nullptr;
    return {.overflow = true, .truncated = false};
  }

  if (!full_filled && last_line_align_ != MarkdownTextAlign::kUndefined) {
    tttext::ParagraphHorizontalAlignment converted_align =
        tttext::ParagraphHorizontalAlignment::kLeft;
    switch (last_line_align_) {
      case MarkdownTextAlign::kCenter:
        converted_align = tttext::ParagraphHorizontalAlignment::kCenter;
        break;
      case MarkdownTextAlign::kRight:
        converted_align = tttext::ParagraphHorizontalAlignment::kRight;
        break;
      case MarkdownTextAlign::kJustify:
        converted_align = tttext::ParagraphHorizontalAlignment::kJustify;
        break;
      case MarkdownTextAlign::kLeft:
      case MarkdownTextAlign::kUndefined:
      default:
        converted_align = tttext::ParagraphHorizontalAlignment::kLeft;
        break;
    }
    for (uint32_t index = 0; index < layout_region_->GetLineCount(); index++) {
      auto* line = layout_region_->GetLine(index);
      if (line->IsLastLineOfParagraph()) {
        line->ModifyHorizontalAlignment(converted_align);
      }
    }
  }
  result.width =
      MarkdownPlatform::GetMdLayoutRegionWidth(layout_region_.get()) +
      inner_left + inner_right;
  result.height =
      MarkdownPlatform::GetMdLayoutRegionHeight(layout_region_.get()) +
      inner_top + inner_bottom;
  result.overflow = full_filled;
  result.truncated = full_filled;
  return result;
}

bool MarkdownLayoutParagraph::ForceAddTruncation() {
  if (text_overflow_ != MarkdownTextOverflow::kEllipsis ||
      layout_region_ == nullptr || layout_region_->IsEmpty()) {
    return false;
  }
  const auto& paragraph_style = paragraph_->GetParagraphStyle();
  if (paragraph_style.GetEllipsis().empty() &&
      paragraph_style.GetEllipsisDelegate() == nullptr) {
    return false;
  }
  auto* line = layout_region_->GetLine(layout_region_->GetLineCount() - 1);
  if (line == nullptr) {
    return false;
  }
  const float width_before =
      MarkdownPlatform::GetMdLayoutRegionWidth(layout_region_.get());
  line->StripByEllipsis(nullptr);
  layout_region_->UpdateLayoutedSize(line, text_context_);
  const float width_after =
      MarkdownPlatform::GetMdLayoutRegionWidth(layout_region_.get());
  layout_result_.width += std::max(0.f, width_after - width_before);
  return true;
}

tttext::TextLine* MarkdownLayoutParagraph::GetMarkerBaseLine() {
  return layout_region_ == nullptr ? nullptr : layout_region_->GetLine(0);
}

MarkdownRenderNode* MarkdownLayoutParagraph::CreateRenderNode(
    MarkdownRenderNodeOwner* owner) {
  return owner->CreateNode<MarkdownRenderParagraph>(paragraph_, layout_region_,
                                                    region_offset_);
}
}  // namespace serval::markdown
