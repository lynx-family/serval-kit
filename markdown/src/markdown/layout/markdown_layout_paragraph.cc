// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_paragraph.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "markdown/element/markdown_context.h"
#include "markdown/layout/markdown_layout_inline.h"
#include "markdown/layout/markdown_layout_list_item.h"
#include "markdown/parser/markdown_resource_loader.h"
#include "markdown/render/markdown_render_tree.h"
#include "markdown/utils/markdown_float_comparison.h"
#include "markdown/utils/markdown_platform.h"

namespace serval::markdown {
namespace {

void LayoutIntoRegion(tttext::Paragraph& paragraph,
                      tttext::LayoutRegion& region, MarkdownContext& context,
                      tttext::TTTextContext& text_context) {
  text_context.SetHarmonyShaperForceLowAPI(
      context.IsHarmonyShaperForceLowAPI());
  context.GetTextLayout()->LayoutEx(&paragraph, &region, text_context);
}

float MeasureIntrinsicWidth(tttext::Paragraph& paragraph,
                            MarkdownContext& context) {
  // Textra needs formatted runs for GetMaxIntrinsicWidth(). An empty region
  // stops LayoutEx after shaping, before it breaks or positions any lines.
  tttext::LayoutRegion shape_only(0, 0);
  tttext::TTTextContext text_context;
  LayoutIntoRegion(paragraph, shape_only, context, text_context);
  return paragraph.GetMaxIntrinsicWidth();
}

std::string GetListPrefix(const LayoutParagraph& paragraph) {
  std::string prefix;
  const auto start = paragraph.GetCharRange().start_;
  // Only the first text in an item shares its start, even inside a quote or
  // table. Nested markers on the same line are copied outermost first.
  for (auto* node = paragraph.GetParent(); node; node = node->GetParent()) {
    if (static_cast<const LayoutBlock*>(node)->GetCharRange().start_ != start) {
      break;
    }
    if (node->GetType() == LayoutNodeType::kListItem) {
      const auto& marker = static_cast<const LayoutListItem*>(node)->marker_;
      if (marker) {
        prefix.insert(0, marker->GetAltText());
      }
    }
  }
  return prefix;
}

}  // namespace

void LayoutParagraph::ClearLayout() {
  // A tighter line budget may skip this paragraph entirely on the next pass.
  block_views_.clear();
  truncation_.reset();
  LayoutBlock::ClearLayout();
}

void LayoutParagraph::BuildParagraph(const LayoutConstraints& limits) {
  region_.reset();
  placeholder_width_.reset();
  block_view_width_.reset();
  objects_.clear();
  paragraph_ = tttext::Paragraph::Create();
  paragraph_->SetParagraphStyle(&paragraph_style_);
  if (limits.context_->GetAllowBreakAroundPunctuation()) {
    paragraph_->GetParagraphStyle().AllowBreakAroundPunctuation(true);
  }
  for (auto* child = GetFirstChild(); child; child = child->GetNext()) {
    if (child->GetType() == LayoutNodeType::kText) {
      static_cast<const LayoutText*>(child)->AppendToParagraph(*paragraph_);
      continue;
    }
    placeholder_width_ = limits.width_;
    const auto& placeholder = *static_cast<const LayoutPlaceholder*>(child);
    if (placeholder.IsBlockView()) {
      block_view_width_ = limits.block_view_width_;
    }
    placeholder.AppendToParagraph(*paragraph_, limits, objects_);
  }
}

float LayoutParagraph::GetMaxIntrinsicWidth(const LayoutConstraints& limits) {
  if (!GetFirstChild()) {
    return 0;
  }
  BuildParagraph(limits);
  return MeasureIntrinsicWidth(*paragraph_, *limits.context_);
}

LayoutContent LayoutParagraph::MeasureContent(const LayoutConstraints& limits) {
  if (!GetFirstChild()) {
    return {};
  }
  // Column sizing can prepare runs for the final pass. A completed region
  // and its paragraph may already belong to a published render tree.
  if (!paragraph_ || region_ ||
      (placeholder_width_ &&
       FloatsNotEqual(*placeholder_width_, limits.width_)) ||
      (block_view_width_ &&
       FloatsNotEqual(*block_view_width_, limits.block_view_width_))) {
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
  const bool clip = text_overflow_ == MarkdownTextOverflow::kClip;
  const auto layout = [&](float region_width, tttext::LayoutMode mode) {
    region_ = std::make_shared<tttext::LayoutRegion>(
        region_width, limits.height_, mode, tttext::LayoutMode::kAtMost);
    tttext::TTTextContext text_context;
    text_context.SetLastLineCanOverflow(clip);
    LayoutIntoRegion(*paragraph_, *region_, *context, text_context);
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
  // Textra checks max lines before height. Clip keeps a partially visible
  // line, but a line starting at the bottom edge is entirely hidden.
  if (FloatsLarger(region_->GetLayoutedHeight(), limits.height_)) {
    const auto* last = region_->GetLine(region_->GetLineCount() - 1);
    if (!clip || FloatsLargerOrEqual(last->GetLineTop(), limits.height_)) {
      style.SetMaxLines(0);
      layout(width, region_->GetWidthMode());
    }
  }
  style.SetMaxLines(max_lines);
  const auto lines = region_->GetLineCount();
  auto* last_line = lines ? region_->GetLine(lines - 1) : nullptr;
  if (last_line && last_line_alignment_) {
    last_line->ModifyHorizontalAlignment(*last_line_alignment_);
  }
  const auto char_count = last_line ? last_line->GetEndCharPos() : 0;
  const bool has_block_view =
      block_view_width_ && std::any_of(objects_.begin(), objects_.end(),
                                       [char_count](const auto& object) {
                                         return object.block_slot_ &&
                                                object.char_index_ < char_count;
                                       });
  const bool overflow =
      region_->DidExceedMaxLines() ||
      (region_->IsFullFilled() &&
       (lines == 0 || char_count < paragraph_->GetCharCount()));
  // Textra already inserts text ellipses within a paragraph. Load the single
  // custom view only after the document's last visible paragraph is known.
  const bool can_append = last_line && !clip &&
                          (limits.truncation_view_id_ ||
                           (!overflow && !style.GetEllipsis().empty()));
  return {.width_ = MarkdownPlatform::GetMdLayoutRegionWidth(region_.get()),
          .height_ = MarkdownPlatform::GetMdLayoutRegionHeight(region_.get()),
          .line_count_ = static_cast<int32_t>(lines),
          .overflow_ = overflow,
          .char_count_ = static_cast<int32_t>(char_count),
          .has_block_view_ = has_block_view,
          .truncation_target_ = can_append ? this : nullptr};
}

void LayoutParagraph::AlignContent(PointF document_origin) {
  const auto origin = GetContentOrigin();
  block_views_.clear();
  const auto range = GetCharRange();
  const auto char_count = static_cast<uint32_t>(range.end_ - range.start_);
  for (const auto& object : objects_) {
    if (object.char_index_ >= char_count) {
      break;
    }
    auto& drawable = *object.drawable_;
    auto* slot = object.block_slot_;
    const PointF position =
        slot ? PointF{document_origin.x_, origin.y_ + slot->GetYOffset()}
             : PointF{origin.x_ + drawable.GetXOffset(),
                      origin.y_ + drawable.GetYOffset()};
    drawable.Align(position.x_, position.y_);
    if (slot) {
      const auto index =
          range.start_ + static_cast<int32_t>(object.char_index_);
      block_views_.push_back({index,
                              {position.x_, position.y_, drawable.GetAdvance(),
                               drawable.GetDescent() - drawable.GetAscent()},
                              object.drawable_});
    }
  }
  if (truncation_) {
    const auto& rect = truncation_->rect_;
    truncation_->drawable_->Align(origin.x_ + rect.GetLeft(),
                                  origin.y_ + rect.GetTop());
  }
}

RenderBlock* LayoutParagraph::AppendRenderNode(MarkdownRenderTree& tree,
                                               RenderBlock& parent,
                                               PointF& offset) const {
  auto* block = LayoutBlock::AppendRenderNode(tree, parent, offset);
  if (region_) {
    // A single glyph can exceed its line width without stopping later blocks.
    if (FloatsLarger(region_->GetLayoutedWidth(), region_->GetPageWidth())) {
      tree.GetRoot()->clip_to_viewport_ = true;
    }
    auto rect = GetLayoutBox().content_rect_;
    rect.Offset(offset.x_, offset.y_);
    const auto range = GetCharRange();
    const auto count = range.end_ - range.start_;
    std::vector<RenderParagraph::AltText> alt_texts;
    for (const auto& object : objects_) {
      const auto index = static_cast<int32_t>(object.char_index_);
      if (index >= count) {
        break;
      }
      alt_texts.push_back({index, object.alt_text_});
    }
    // Unstyled rows and cells can be flattened out of the render tree.
    std::string suffix = "\n";
    if (GetParent()->GetType() == LayoutNodeType::kTableCell && !GetNext()) {
      const auto* row =
          static_cast<const LayoutBlock*>(GetParent()->GetParent());
      if (range.end_ < row->GetCharRange().end_) {
        suffix = " ";
      }
    }
    auto* paragraph = tree.AppendChild<RenderParagraph>(
        block, rect, paragraph_, region_, range, GetContentOrigin(),
        block_views_, truncation_, std::move(alt_texts), GetListPrefix(*this),
        std::move(suffix));
    tree.AppendSourceMappings(paragraph->GetCharRange(), source_mappings_);
    for (const auto& attachment : inline_attachments_) {
      paragraph->AddInlineAttachment(attachment);
    }
  }
  // Inline children are already represented by the paragraph runs.
  return nullptr;
}

LayoutContent LayoutParagraph::AppendTruncation(
    const LayoutConstraints& limits) {
  auto& context = *limits.context_;
  auto& style = paragraph_->GetParagraphStyle();
  std::shared_ptr<MarkdownDrawable> view;
  auto* loader = context.GetResourceLoader();
  if (limits.truncation_view_id_ && loader) {
    const float width =
        scroll_x_ ? GetLayoutBox().border_rect_.GetWidth() - HorizontalInsets()
                  : region_->GetPageWidth();
    view = loader->LoadInlineView(limits.truncation_view_id_, width,
                                  MeasureSpec::LAYOUT_MAX_SIZE);
    if (view) {
      const auto size = view->Measure(
          {.width_ = width, .width_mode_ = tttext::LayoutMode::kAtMost});
      style.SetEllipsis(std::make_shared<LayoutViewSlot>(size));
    }
  }
  // Textra's shared shaper borrows the context of the latest LayoutEx.
  // Bind a live context for the ellipsis without breaking lines again.
  tttext::TTTextContext text_context;
  tttext::LayoutRegion shape_only(0, 0);
  LayoutIntoRegion(*paragraph_, shape_only, context, text_context);
  auto* line = region_->GetLine(region_->GetLineCount() - 1);
  line->StripByEllipsis(nullptr);
  if (last_line_alignment_) {
    line->ModifyHorizontalAlignment(*last_line_alignment_);
  }
  // A slot that did not fit keeps Textra's unset offset.
  const auto& slot = style.GetEllipsisDelegate();
  if (view && slot->GetXOffset() != std::numeric_limits<float>::lowest()) {
    const RectF rect{slot->GetXOffset(), slot->GetYOffset(), slot->GetAdvance(),
                     slot->GetDescent() - slot->GetAscent()};
    truncation_ = std::make_shared<TruncationPlacement>(
        TruncationPlacement{rect, std::move(view)});
  }
  region_->UpdateLayoutedSize(line, text_context);
  const float width = MarkdownPlatform::GetMdLayoutRegionWidth(region_.get());
  return {.width_ = std::min(width, region_->GetPageWidth()),
          .char_count_ = static_cast<int32_t>(line->GetEndCharPos())};
}

}  // namespace serval::markdown
