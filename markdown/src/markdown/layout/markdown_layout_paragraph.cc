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
#include "markdown/utils/markdown_paragraph_text.h"
#include "markdown/utils/markdown_platform.h"

namespace serval::markdown {

MarkdownLayoutParagraph::MarkdownLayoutParagraph(MarkdownContext* context)
    : MarkdownLayoutNode(context) {}

MarkdownLayoutParagraph::MarkdownLayoutParagraph(
    MarkdownContext* context, std::unique_ptr<tttext::Paragraph> paragraph)
    : MarkdownLayoutNode(context), paragraph_(std::move(paragraph)) {}

MarkdownLayoutParagraph::~MarkdownLayoutParagraph() = default;
void MarkdownLayoutParagraph::RemoveLastShapeRunAltString(int32_t char_offset) {
  if (!shape_run_alt_strings_.empty() &&
      shape_run_alt_strings_.back().first == char_offset) {
    shape_run_alt_strings_.pop_back();
  }
}

void MarkdownLayoutParagraph::CollectLineEndCharIndices(
    std::vector<int32_t>* result, int32_t char_offset) const {
  if (layout_region_ == nullptr) {
    return;
  }
  for (uint32_t index = 0; index < layout_region_->GetLineCount(); index++) {
    result->push_back(char_offset +
                      layout_region_->GetLine(index)->GetEndCharPos());
  }
}

void MarkdownLayoutParagraph::CollectLineTexts(
    std::vector<std::string>* result) const {
  if (layout_region_ == nullptr) {
    return;
  }
  int32_t start = 0;
  for (uint32_t index = 0; index < layout_region_->GetLineCount(); ++index) {
    const auto* line = layout_region_->GetLine(index);
    const int32_t end = line->GetEndCharPos();
    auto& text = result->emplace_back();
    AppendParagraphText(&text, *line->GetParagraph(), shape_run_alt_strings_,
                        start, end);
    start = end;
  }
}

MarkdownLayoutNode::TypewriterInfo
MarkdownLayoutParagraph::OnCalculateTypewriterInfo(
    int32_t char_pos, const TypewriterCursorMetrics* cursor) const {
  TypewriterInfo result;
  const int32_t max_char_count =
      std::clamp(char_pos - absolute_char_pos_, 0, GetCharCount());
  if (layout_region_ == nullptr) {
    return result;
  }
  const bool after_last_char = max_char_count == GetCharCount();
  const tttext::TextLine* cursor_line = nullptr;
  if (after_last_char) {
    result.max_height = GetViewportRect().GetHeight();
    if (cursor != nullptr) {
      cursor_line = layout_region_->GetLine(layout_region_->GetLineCount() - 1);
    }
  } else {
    for (uint32_t index = 0; index < layout_region_->GetLineCount(); index++) {
      const auto* line = layout_region_->GetLine(index);
      if (max_char_count > static_cast<int32_t>(line->GetStartCharPos())) {
        result.max_height = region_offset_.y_ + line->GetLineBottom();
      }
      if (max_char_count >= static_cast<int32_t>(line->GetStartCharPos()) &&
          max_char_count < static_cast<int32_t>(line->GetEndCharPos())) {
        cursor_line = line;
        break;
      }
    }
  }
  if (cursor != nullptr) {
    assert(cursor_line != nullptr);
    float bounds[4];
    if (after_last_char) {
      const bool rtl = paragraph_->GetResolvedWriteDirection() ==
                       tttext::WriteDirection::kRTL;
      bounds[0] = rtl ? cursor_line->GetLineLeft() - cursor->size.width_
                      : cursor_line->GetLineRight();
      bounds[1] = cursor_line->GetLineTop();
      bounds[2] = 0;
      bounds[3] = cursor_line->GetLineHeight();
    } else {
      cursor_line->GetCharBoundingRect(bounds, max_char_count);
    }
    PointF position{bounds[0],
                    cursor_line->GetLineBaseLine() - cursor->size.baseline_};
    switch (cursor->vertical_align) {
      case MarkdownVerticalAlign::kTop:
        position.y_ = bounds[1];
        break;
      case MarkdownVerticalAlign::kTextTop:
        position.y_ = after_last_char ? cursor_line->GetLineBaseLine() -
                                            cursor_line->GetMaxAscent()
                                      : bounds[1];
        break;
      case MarkdownVerticalAlign::kCenter:
        position.y_ = bounds[1] + (bounds[3] - cursor->size.height_) / 2;
        break;
      case MarkdownVerticalAlign::kBottom:
        position.y_ = bounds[1] + bounds[3] - cursor->size.height_;
        break;
      case MarkdownVerticalAlign::kTextBottom:
        position.y_ = after_last_char
                          ? cursor_line->GetLineBaseLine() +
                                cursor_line->GetMaxDescent() -
                                cursor->size.height_
                          : bounds[1] + bounds[3] - cursor->size.height_;
        break;
      case MarkdownVerticalAlign::kLength:
        position.y_ -= cursor->vertical_align_length;
        break;
      case MarkdownVerticalAlign::kBaseline:
        break;
    }
    position += region_offset_;
    result.has_cursor = true;
    result.cursor_position = absolute_position_ + position;
    result.cursor_bounds = RectF::MakeLTWH(
        position.x_, position.y_, cursor->size.width_, cursor->size.height_);
    if (!after_last_char) {
      result.max_height = std::max(
          result.max_height, region_offset_.y_ + cursor_line->GetLineBottom());
    }
  }
  if (result.has_cursor) {
    result.max_height =
        std::max(result.max_height, result.cursor_bounds.GetBottom());
  }
  result.max_height += absolute_position_.y_;
  return result;
}

MarkdownLayoutNode::LayoutResult MarkdownLayoutParagraph::OnLayout(
    LayoutParams params) {
  layout_region_ = nullptr;
  has_truncation_ = false;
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
  has_truncation_ =
      text_overflow_ == MarkdownTextOverflow::kEllipsis &&
      paragraph_->GetCharCount() > static_cast<uint32_t>(result.char_count);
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
  has_truncation_ = true;
  return true;
}

tttext::TextLine* MarkdownLayoutParagraph::GetMarkerBaseLine() {
  return layout_region_ == nullptr ? nullptr : layout_region_->GetLine(0);
}

MarkdownRenderNode* MarkdownLayoutParagraph::CreateRenderNode(
    MarkdownRenderNodeOwner* owner) {
  auto* render = owner->CreateNode<MarkdownRenderParagraph>(
      paragraph_, layout_region_, region_offset_, shape_run_alt_strings_);
  if (has_truncation_) {
    auto delegate = paragraph_->GetParagraphStyle().GetEllipsisDelegate();
    if (delegate != nullptr) {
      owner->SetTruncationPosition(
          render, delegate,
          region_offset_ +
              PointF{delegate->GetXOffset(), delegate->GetYOffset()});
    }
  }
  return render;
}
}  // namespace serval::markdown
