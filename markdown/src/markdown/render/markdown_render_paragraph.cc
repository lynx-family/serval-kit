// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_paragraph.h"

#include <algorithm>
#include <cstdint>
#include <utility>

#include "markdown/element/markdown_attachments.h"
#include "markdown/element/markdown_drawable.h"

namespace serval::markdown {

std::string RenderParagraph::GetText(Range range) const {
  const auto chars = GetCharRange();
  const auto end = std::min(range.end_, chars.end_ - chars.start_);
  auto next = range.start_;
  if (next >= end) {
    return {};
  }
  auto alt = std::lower_bound(alt_texts_.begin(), alt_texts_.end(), next,
                              [](const AltText& item, int32_t index) {
                                return item.char_index_ < index;
                              });
  if (alt == alt_texts_.end() || alt->char_index_ >= end) {
    return paragraph_->GetContentString(next, end - next);
  }
  std::string text;
  for (; alt != alt_texts_.end() && alt->char_index_ < end; ++alt) {
    if (next < alt->char_index_) {
      text += paragraph_->GetContentString(next, alt->char_index_ - next);
    }
    text += alt->text_;
    next = alt->char_index_ + 1;
  }
  if (next < end) {
    text += paragraph_->GetContentString(next, end - next);
  }
  return text;
}

std::vector<RectF> RenderParagraph::GetLineRects(uint32_t start,
                                                 uint32_t end) const {
  std::vector<RectF> rects;
  for (uint32_t i = 0; i < region_->GetLineCount(); ++i) {
    const auto* line = region_->GetLine(i);
    if (line->GetStartCharPos() >= end) {
      break;
    }
    const auto from = std::max(start, line->GetStartCharPos());
    const auto to = std::min(end, line->GetEndCharPos());
    if (from >= to) {
      continue;
    }
    float bounds[4];
    line->GetBoundingRectByCharRange(bounds, from, to);
    // Use the full line height even when the range mixes fonts and shapes.
    const float width = bounds[2];
    if (width > 0) {
      rects.emplace_back(bounds[0], line->GetLineTop(), width,
                         line->GetLineHeight());
    }
  }
  return rects;
}

void RenderParagraph::AddInlineAttachment(
    const std::shared_ptr<const MarkdownTextAttachment>& attachment) {
  auto lines = GetLineRects(attachment->start_index_, attachment->end_index_);
  if (lines.empty()) {
    return;
  }
  float width = 0;
  for (const auto& line : lines) {
    width += line.GetWidth();
  }
  inline_attachments_.push_back({attachment, std::move(lines), width});
}

void RenderParagraph::DrawAttachments(tttext::ICanvasHelper* canvas,
                                      MarkdownContext* context,
                                      AttachmentLayer layer,
                                      int32_t end) const {
  auto draw = [&](const MarkdownTextAttachment& style, Range range,
                  const std::vector<RectF>& lines, float width, float offset) {
    if (style.attachment_layer_ != layer || range.start_ >= end) {
      return;
    }
    if (end < range.end_) {
      // Clip the prefix without moving the right border or scaling gradients.
      auto visible = GetLineRects(range.start_, end);
      style.DrawOnMultiLines(canvas, visible, width, context, offset);
    } else if (lines.size() == 1 && lines.front().GetWidth() == width) {
      style.DrawOnRect(canvas, lines.front(), context);
    } else {
      style.DrawOnMultiLines(canvas, lines, width, context, offset);
    }
  };
  auto draw_inline = [&] {
    for (const auto& item : inline_attachments_) {
      const auto& style = *item.style_;
      draw(style, {style.start_index_, style.end_index_}, item.lines_,
           item.width_, 0);
    }
  };
  auto draw_global = [&](const std::vector<AttachmentFragment>& fragments) {
    for (const auto& item : fragments) {
      draw(*item.style_, item.range_, item.lines_, item.total_width_,
           item.offset_width_);
    }
  };

  if (layer == AttachmentLayer::kForeGround) {
    draw_inline();
  }
  draw_global(fixed_attachments_);
  draw_global(relative_attachments_);
  if (layer == AttachmentLayer::kBackground) {
    draw_inline();
  }
}

void RenderParagraph::DrawContent(tttext::ICanvasHelper* canvas,
                                  MarkdownContext* context,
                                  int32_t max_char_count) const {
  const auto range = GetCharRange();
  const int32_t end =
      max_char_count >= range.end_ ? kAllChars : max_char_count - range.start_;
  DrawAttachments(canvas, context, AttachmentLayer::kBackground, end);
  // Multiple render trees built from one layout share the Textra paragraph.
  if (!style_overrides_.empty()) {
    paragraph_->SaveStyle();
    for (const auto& item : style_overrides_) {
      const auto [from, to] = item.range_;
      paragraph_->ApplyStyleInRange(*item.style_, from, to - from);
    }
  }
  tttext::LayoutDrawer drawer(canvas);
  if (end == kAllChars) {
    drawer.DrawLayoutPage(region_.get());
  } else {
    const auto limit = static_cast<uint32_t>(end);
    for (uint32_t i = 0; i < region_->GetLineCount(); ++i) {
      auto* line = region_->GetLine(i);
      const auto start = line->GetStartCharPos();
      if (start >= limit) {
        break;
      }
      drawer.DrawTextLine(line, 0,
                          std::min(limit, line->GetEndCharPos()) - start);
    }
  }
  if (!style_overrides_.empty()) {
    paragraph_->RestoreStyle();
  }
  const auto origin = GetOrigin();
  for (const auto& view : block_views_) {
    if (view.char_index_ >= max_char_count) {
      break;
    }
    view.drawable_->Draw(canvas, view.rect_.GetLeft() - origin.x_,
                         view.rect_.GetTop() - origin.y_);
  }
  if (truncation_ && end == kAllChars) {
    const auto& rect = truncation_->rect_;
    truncation_->drawable_->Draw(canvas, rect.GetLeft(), rect.GetTop());
  }
  DrawAttachments(canvas, context, AttachmentLayer::kForeGround, end);
}

}  // namespace serval::markdown
