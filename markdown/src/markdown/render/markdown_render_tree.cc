// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_tree.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

#include "markdown/element/markdown_attachments.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/parser/embed/markdown_parser_embed.h"

namespace serval::markdown {
namespace {

enum class Boundary { kStart, kEnd };

int32_t MapOffset(const std::vector<SourceMapping>& mappings, int32_t offset,
                  CharIndexType from, Boundary boundary) {
  if (mappings.empty()) {
    return 0;
  }
  const auto input = [from](const SourceMapping& span) {
    return from == CharIndexType::kSource ? span.source_ : span.chars_;
  };
  const auto output = [from](const SourceMapping& span) {
    return from == CharIndexType::kSource ? span.chars_ : span.source_;
  };
  const auto it =
      std::upper_bound(mappings.begin(), mappings.end(), offset,
                       [input](int32_t pos, const SourceMapping& span) {
                         return pos < input(span).end_;
                       });
  if (it == mappings.end()) {
    return output(mappings.back()).end_;
  }
  const auto in = input(*it);
  const auto out = output(*it);
  if (offset <= in.start_) {
    if (boundary == Boundary::kEnd && it != mappings.begin()) {
      return output(*(it - 1)).end_;
    }
    return out.start_;
  }
  // An image, formula or entity can fold many source characters into one.
  return out.start_ + std::min(offset - in.start_, out.end_ - out.start_);
}

Range MapRange(const std::vector<SourceMapping>& mappings, Range range,
               CharIndexType from) {
  const auto start = MapOffset(mappings, range.start_, from, Boundary::kStart);
  const auto end = range.start_ == range.end_
                       ? start
                       : MapOffset(mappings, range.end_, from, Boundary::kEnd);
  return {start, end};
}

struct ParagraphViewport {
  PointF origin;
  std::optional<RectF> clip;
};

RectF Intersect(const RectF& a, const RectF& b) {
  const float left = std::max(a.GetLeft(), b.GetLeft());
  const float top = std::max(a.GetTop(), b.GetTop());
  const float right = std::min(a.GetRight(), b.GetRight());
  const float bottom = std::min(a.GetBottom(), b.GetBottom());
  if (left >= right || top >= bottom) {
    return {};
  }
  return RectF::MakeLTRB(left, top, right, bottom);
}

ParagraphViewport GetParagraphViewport(const RenderParagraph& paragraph) {
  ParagraphViewport viewport{paragraph.GetPageOrigin(), std::nullopt};
  for (auto* node = paragraph.GetParent(); node; node = node->GetParent()) {
    const auto& block = *static_cast<const RenderBlock*>(node);
    // Scrolling moves the paragraph and all inner clips before this block
    // applies its own stationary viewport.
    if (block.scroll_x_) {
      viewport.origin.x_ += block.scroll_x_offset_;
      if (viewport.clip) {
        viewport.clip->Offset(block.scroll_x_offset_, 0);
      }
    }
    if (block.scroll_x_ || block.clip_to_viewport_) {
      const auto origin = block.GetPageOrigin();
      auto clip = block.viewport_rect_;
      clip.Offset(origin.x_, origin.y_);
      viewport.clip = viewport.clip ? Intersect(*viewport.clip, clip) : clip;
      if (viewport.clip->IsEmpty()) {
        break;
      }
    }
  }
  return viewport;
}

}  // namespace

MarkdownRenderTree::MarkdownRenderTree(SizeF size)
    : MarkdownRenderTree(RectF::MakeWH(size.width_, size.height_)) {}

MarkdownRenderTree::MarkdownRenderTree(const RectF& root_rect, Range char_range,
                                       PointF origin,
                                       std::string_view source_content,
                                       std::string_view source_content_id)
    : source_content_(source_content), source_content_id_(source_content_id) {
  nodes_.push_back(
      std::make_unique<RenderBlock>(root_rect, char_range, origin));
}

void MarkdownRenderTree::AppendNode(RenderBlock& parent,
                                    std::unique_ptr<RenderNode> node) {
  node->id_ = nodes_.size();
  node->page_origin_ += parent.GetPageOrigin();
  if (node->GetType() == RenderNodeType::kParagraph) {
    auto* paragraph = static_cast<RenderParagraph*>(node.get());
    paragraphs_.push_back(paragraph);
    if (paragraph->GetTruncationView()) {
      truncation_paragraph_ = paragraph;
    }
  }
  parent.AppendChild(node.get());
  nodes_.push_back(std::move(node));
}

void MarkdownRenderTree::AppendSourceMappings(
    Range paragraph, const std::vector<SourceMapping>& mappings) {
  const auto count = paragraph.end_ - paragraph.start_;
  for (auto [source, chars] : mappings) {
    if (chars.start_ >= count) {
      break;
    }
    if (chars.end_ > count) {
      // Only a text run can be partially laid out. Keep its visible prefix.
      source.end_ = source.start_ + (count - chars.start_);
      chars.end_ = count;
    }
    source_mappings_.push_back(
        {source,
         {paragraph.start_ + chars.start_, paragraph.start_ + chars.end_}});
  }
}

int32_t MarkdownRenderTree::SourceOffsetToCharOffset(int32_t offset) const {
  return MapOffset(source_mappings_, offset, CharIndexType::kSource,
                   Boundary::kStart);
}

int32_t MarkdownRenderTree::CharOffsetToSourceOffset(int32_t offset) const {
  return MapOffset(source_mappings_, offset, CharIndexType::kParsedContent,
                   Boundary::kStart);
}

Range MarkdownRenderTree::SourceRangeToCharRange(Range source) const {
  return MapRange(source_mappings_, source, CharIndexType::kSource);
}

Range MarkdownRenderTree::CharRangeToSourceRange(Range chars) const {
  return MapRange(source_mappings_, chars, CharIndexType::kParsedContent);
}

void MarkdownRenderTree::UpdateTruncationBounds(int32_t max_char_count) const {
  if (!truncation_paragraph_) {
    return;
  }
  const auto& view = *truncation_paragraph_->GetTruncationView();
  RectF bounds;
  if (max_char_count >= truncation_paragraph_->GetCharRange().end_) {
    const auto origin = truncation_paragraph_->GetPageOrigin();
    bounds = view.rect_;
    bounds.Offset(origin.x_, origin.y_);
  }
  view.drawable_->SetBounds(bounds);
}

struct MarkdownRenderTree::TextBounds {
  struct Fragment {
    RenderParagraph* paragraph;
    Range range;
    float offset;
    std::vector<RectF> lines;
  };
  std::vector<Fragment> fragments;
  float width{0};
};

namespace {

template <typename Visitor>
void VisitParagraphs(const std::vector<RenderParagraph*>& paragraphs,
                     Range range, Visitor visit) {
  if (range.start_ >= range.end_) {
    return;
  }
  // Paragraphs are emitted in document order.
  auto it = std::upper_bound(paragraphs.begin(), paragraphs.end(), range.start_,
                             [](int32_t pos, const RenderParagraph* paragraph) {
                               return pos < paragraph->GetCharRange().end_;
                             });
  for (; it != paragraphs.end(); ++it) {
    auto* paragraph = *it;
    const auto chars = paragraph->GetCharRange();
    if (chars.start_ >= range.end_) {
      break;
    }
    const Range local{std::max(range.start_, chars.start_) - chars.start_,
                      std::min(range.end_, chars.end_) - chars.start_};
    if (local.start_ < local.end_) {
      visit(paragraph, local);
    }
  }
}

}  // namespace

std::string MarkdownRenderTree::GetText(Range range) const {
  std::string text;
  VisitParagraphs(
      paragraphs_, range, [&](const RenderParagraph* paragraph, Range local) {
        if (local.start_ == 0) {
          text += paragraph->text_prefix_;
        }
        const auto part = paragraph->GetText(local);
        text += part;
        // A truncated paragraph has a laid-out end before its actual text end.
        if (static_cast<uint32_t>(local.end_) ==
            paragraph->GetParagraph()->GetCharCount()) {
          const auto& suffix = paragraph->text_suffix_;
          // Plain text already includes each explicit line break.
          if (suffix != "\n" || part.empty() || part.back() != '\n') {
            text += suffix;
          }
        }
      });
  return text;
}

void MarkdownRenderTree::ApplyStyleInRange(const MarkdownBaseStylePart& style,
                                           Range range) {
  auto run_style = std::make_shared<tttext::Style>();
  // Font selection is already fixed by shaping.
  MarkdownParserEmbed::SetTextStyle(nullptr, style, run_style.get());
  VisitParagraphs(paragraphs_, range,
                  [&](RenderParagraph* paragraph, Range local) {
                    paragraph->style_overrides_.push_back({local, run_style});
                  });
}

MarkdownRenderTree::TextBounds MarkdownRenderTree::GetTextBounds(
    Range range) const {
  TextBounds bounds;
  VisitParagraphs(
      paragraphs_, range, [&](RenderParagraph* paragraph, Range local) {
        auto lines = paragraph->GetLineRects(local.start_, local.end_);
        if (lines.empty()) {
          return;
        }
        const float offset = bounds.width;
        for (const auto& line : lines) {
          bounds.width += line.GetWidth();
        }
        bounds.fragments.push_back(
            {paragraph, local, offset, std::move(lines)});
      });
  return bounds;
}

std::vector<RectF> MarkdownRenderTree::GetTextLineBoundingRect(
    Range range) const {
  const auto bounds = GetTextBounds(range);
  std::vector<RectF> rects;
  for (const auto& fragment : bounds.fragments) {
    const auto [origin, clip] = GetParagraphViewport(*fragment.paragraph);
    if (clip && clip->IsEmpty()) {
      continue;
    }
    for (auto rect : fragment.lines) {
      rect.Offset(origin.x_, origin.y_);
      if (clip) {
        rect = Intersect(rect, *clip);
      }
      if (!rect.IsEmpty()) {
        rects.push_back(rect);
      }
    }
  }
  return rects;
}

RectF MarkdownRenderTree::GetTextBoundingRect(Range range) const {
  const auto rects = GetTextLineBoundingRect(range);
  if (rects.empty()) {
    return {};
  }
  auto bounds = rects.front();
  for (size_t i = 1; i < rects.size(); ++i) {
    bounds.Union(rects[i]);
  }
  return bounds;
}

void MarkdownRenderTree::AddTextAttachments(
    std::vector<std::unique_ptr<MarkdownTextAttachment>> attachments) {
  for (auto& attachment : attachments) {
    if (attachment->index_type_ == CharIndexType::kSource) {
      // Negative endpoints are relative to the visible character prefix.
      auto& start = attachment->start_index_;
      auto& end = attachment->end_index_;
      const auto chars = SourceRangeToCharRange({start, end});
      if (start >= 0) {
        start = chars.start_;
      }
      if (end >= 0) {
        end = chars.end_;
      }
      attachment->index_type_ = CharIndexType::kParsedContent;
    }
    const auto index = attachments_.size();
    const Range range{attachment->start_index_, attachment->end_index_};
    attachments_.push_back(std::move(attachment));
    if (range.start_ < 0 || range.end_ < 0) {
      relative_attachment_indices_.push_back(index);
    } else {
      DistributeAttachment(index, range, nullptr);
    }
  }
}

void MarkdownRenderTree::ClearAttachments() {
  for (auto* paragraph : paragraphs_) {
    paragraph->fixed_attachments_.clear();
  }
  relative_attachment_indices_.clear();
  attachments_.clear();
}

void MarkdownRenderTree::DistributeAttachment(
    size_t index, Range range, std::vector<RenderParagraph*>* touched) const {
  auto bounds = GetTextBounds(range);
  for (auto& fragment : bounds.fragments) {
    auto* paragraph = fragment.paragraph;
    auto& target = touched ? paragraph->relative_attachments_
                           : paragraph->fixed_attachments_;
    if (touched && target.empty()) {
      touched->push_back(paragraph);
    }
    target.push_back({attachments_[index].get(), fragment.range,
                      std::move(fragment.lines), fragment.offset,
                      bounds.width});
  }
}

void MarkdownRenderTree::Draw(tttext::ICanvasHelper* canvas,
                              MarkdownContext* context,
                              int32_t max_char_count) const {
  UpdateTruncationBounds(max_char_count);
  const auto visible_end =
      std::min(max_char_count, GetRoot()->GetCharRange().end_);
  const auto resolve = [visible_end](int32_t index) {
    return index < 0 ? std::max(0, visible_end + index + 1) : index;
  };
  std::vector<RenderParagraph*> touched;
  for (const auto index : relative_attachment_indices_) {
    const auto& attachment = *attachments_[index];
    const Range range{resolve(attachment.start_index_),
                      resolve(attachment.end_index_)};
    if (range.start_ < visible_end) {
      DistributeAttachment(index, range, &touched);
    }
  }
  GetRoot()->Draw(canvas, context, max_char_count);
  // A mixed range can extend into paragraphs skipped by this prefix.
  for (auto* paragraph : touched) {
    paragraph->relative_attachments_.clear();
  }
}

}  // namespace serval::markdown
