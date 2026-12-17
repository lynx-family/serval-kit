// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_paragraph.h"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>

#include "markdown/element/markdown_attachments.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/utils/markdown_string_utils.h"

namespace serval::markdown {

void RenderParagraph::UpdateContentPosition() const {
  for (const auto& placeholder : placeholders_) {
    placeholder.drawable_->SetBounds(ToPageRect(placeholder.bounds_));
  }
  if (truncation_ && truncation_visible_) {
    UpdateTruncationBounds();
  }
}

void RenderParagraph::UpdateTruncationBounds() const {
  truncation_->drawable_->SetBounds(
      truncation_visible_ ? ToPageRect(truncation_->rect_) : RectF{});
}

Range RenderParagraph::HitTestPagePoint(PointF point,
                                        CharRangeType type) const {
  const auto chars = GetCharRange();
  if (type == CharRangeType::kParagraph) {
    return chars;
  }
  const auto index = GetCharIndexByPoint(point - GetGlobalOffset());
  if (type == CharRangeType::kSentence) {
    return GetSentenceRange(index);
  }
  // Match MarkdownSelection, where kWord currently selects one character.
  const auto start = chars.start_ + index;
  return {start, start + 1};
}

int32_t RenderParagraph::GetCharIndexByPoint(PointF local) const {
  // The midpoint of a line gap separates the two lines' hit areas.
  uint32_t first = 0, last = region_->GetLineCount() - 1;
  while (first < last) {
    const auto mid = first + (last - first) / 2;
    const float bottom = region_->GetLine(mid)->GetLineBottom();
    const float top = region_->GetLine(mid + 1)->GetLineTop();
    if (local.y_ < (bottom + top) / 2) {
      last = mid;
    } else {
      first = mid + 1;
    }
  }
  const auto* line = region_->GetLine(first);
  const auto index =
      line->GetStartCharPos() + line->GetCharPosByCoordinateX(local.x_);
  // Textra can return the exclusive end for a point past the last glyph.
  return static_cast<int32_t>(std::min(index, line->GetEndCharPos() - 1));
}

Range RenderParagraph::GetSentenceRange(int32_t index) const {
  const auto chars = GetCharRange();
  // Keep placeholders as one character and omit any truncated suffix.
  const auto text = paragraph_->GetContentString(0, chars.end_ - chars.start_);
  const std::string_view content(text);
  const auto pos = UTF8IndexToCIndex(text.data(), text.size(), index);
  size_t start = 0, end = text.size();
  for (auto separator : MarkdownSelection::kSentenceEndPatterns) {
    const auto before = content.substr(0, pos).rfind(separator);
    if (before != std::string_view::npos) {
      start = std::max(start, before + separator.size());
    }
    // A hit inside a multi-character separator belongs to the sentence it ends.
    const auto from = std::max(pos + 1, separator.size()) - separator.size();
    const auto after = content.find(separator, from);
    if (after != std::string_view::npos) {
      end = std::min(end, after + separator.size());
    }
  }
  const auto global_index = [&](size_t byte) {
    return chars.start_ + static_cast<int32_t>(CIndexToUTF8Index(
                              text.data(), text.size(), byte));
  };
  return {global_index(start), global_index(end)};
}

std::vector<RenderParagraph::Placeholder>::const_iterator
RenderParagraph::FirstPlaceholder(int32_t start) const {
  return std::lower_bound(placeholders_.begin(), placeholders_.end(), start,
                          [](const Placeholder& item, int32_t index) {
                            return item.char_index_ < index;
                          });
}

std::string RenderParagraph::GetText(Range range) const {
  const auto chars = GetCharRange();
  const auto end = std::min(range.end_, chars.end_ - chars.start_);
  auto next = range.start_;
  if (next >= end) {
    return {};
  }
  auto it = FirstPlaceholder(next);
  if (it == placeholders_.end() || it->char_index_ >= end) {
    return paragraph_->GetContentString(next, end - next);
  }
  std::string text;
  for (; it != placeholders_.end() && it->char_index_ < end; ++it) {
    if (next < it->char_index_) {
      text += paragraph_->GetContentString(next, it->char_index_ - next);
    }
    text += it->alt_text_;
    next = it->char_index_ + 1;
  }
  if (next < end) {
    text += paragraph_->GetContentString(next, end - next);
  }
  return text;
}

void RenderParagraph::VisitParagraphs(Range range,
                                      const ParagraphVisitor& visit) const {
  const auto start = GetCharRange().start_;
  visit(*this, {range.start_ - start, range.end_ - start});
}

void RenderParagraph::AppendText(Range range, std::string& text,
                                 char separator) const {
  const auto start = GetCharRange().start_;
  const Range local{range.start_ - start, range.end_ - start};
  const auto part = GetText(local);
  text += part;
  // A truncated paragraph ends before its actual text end. Plain text can
  // already contain the final line break.
  if (static_cast<uint32_t>(local.end_) == paragraph_->GetCharCount() &&
      (separator != '\n' || part.empty() || part.back() != '\n')) {
    text += separator;
  }
}

uint32_t RenderParagraph::FirstLineForChar(uint32_t index) const {
  uint32_t first = 0, last = region_->GetLineCount();
  while (first < last) {
    const auto mid = first + (last - first) / 2;
    if (region_->GetLine(mid)->GetEndCharPos() <= index) {
      first = mid + 1;
    } else {
      last = mid;
    }
  }
  return first;
}

template <typename Visitor>
void RenderParagraph::VisitLineRects(uint32_t start, uint32_t end,
                                     RectType type, Visitor visit) const {
  const auto first = FirstLineForChar(start);
  auto object = FirstPlaceholder(start);
  for (uint32_t i = first; i < region_->GetLineCount(); ++i) {
    const auto* line = region_->GetLine(i);
    if (line->GetStartCharPos() >= end) {
      break;
    }
    int32_t from = std::max(start, line->GetStartCharPos());
    const int32_t to = std::min(end, line->GetEndCharPos());
    const auto visit_span = [&](int32_t limit) {
      if (from >= limit) {
        return;
      }
      float bounds[4];
      line->GetBoundingRectByCharRange(bounds, from, limit);
      const auto [left, top, width, height] = bounds;
      if (width > 0) {
        visit(type == RectType::kCharBounding
                  ? RectF{left, top, width, height}
                  : RectF{left, line->GetLineTop(), width,
                          line->GetLineHeight()});
      }
    };
    // A scrolling line can contain text on both sides of a block view.
    for (; object != placeholders_.end() && object->char_index_ < to;
         ++object) {
      if (object->is_block_view_) {
        visit_span(object->char_index_);
        from = object->char_index_ + 1;
      }
    }
    visit_span(to);
  }
}

std::vector<RectF> RenderParagraph::GetLineRects(uint32_t start,
                                                 uint32_t end) const {
  std::vector<RectF> rects;
  VisitLineRects(start, end, RectType::kLineBounding,
                 [&](RectF rect) { rects.push_back(rect); });
  return rects;
}

void RenderParagraph::VisitTextBounds(Range range, TextViewport viewport,
                                      const LineVisitor& visit) const {
  const auto start = GetCharRange().start_;
  VisitLineRects(range.start_ - start, range.end_ - start, viewport.type,
                 [&](RectF rect) {
                   if (!rect.IsEmpty()) {
                     visit(viewport.Clip(ToPageRect(rect)));
                   }
                 });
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
