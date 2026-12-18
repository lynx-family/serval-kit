// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_tree.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <utility>

#include "markdown/element/markdown_attachments.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/element/markdown_run_delegates.h"
#include "markdown/layout/markdown_layout_block.h"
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

Range ResolveAttachmentRange(const MarkdownTextAttachment& attachment,
                             int32_t visible_end) {
  const auto resolve = [visible_end](int32_t index) {
    return index < 0 ? std::max(0, visible_end + index + 1) : index;
  };
  return {resolve(attachment.start_index_), resolve(attachment.end_index_)};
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

void MarkdownRenderTree::ApplyRootStyle(const LayoutBlock& root) {
  auto* block = GetRoot();
  root.ApplyRenderStyle(*block);
  // The root viewport is finalized after its children report page clipping.
  if (block->scroll_x_) {
    scrollable_regions_.insert(scrollable_regions_.begin(), block);
  }
}

void MarkdownRenderTree::AppendNode(RenderBlock& parent,
                                    std::unique_ptr<RenderNode> node) {
  node->id_ = nodes_.size();
  if (node->GetType() == RenderNodeType::kParagraph) {
    auto* paragraph = static_cast<RenderParagraph*>(node.get());
    if (paragraph->GetTruncationView()) {
      truncation_paragraph_ = paragraph;
    }
  } else {
    auto* block = static_cast<const RenderBlock*>(node.get());
    if (block->scroll_x_) {
      scrollable_regions_.push_back(block);
    }
  }
  parent.AppendChild(node.get());
  nodes_.push_back(std::move(node));
}

const RenderBlock* MarkdownRenderTree::GetScrollableRegionByPoint(
    PointF point) const {
  // Reverse paint order puts nested viewports ahead of their ancestors.
  for (auto it = scrollable_regions_.rbegin(); it != scrollable_regions_.rend();
       ++it) {
    if ((*it)->IsPointInViewport(point)) {
      return *it;
    }
  }
  return nullptr;
}

bool MarkdownRenderTree::CanScroll(PointF point, PointF motion) const {
  if (motion.x_ == 0 || std::abs(motion.x_) < std::abs(motion.y_)) {
    return false;
  }
  const auto* region = GetScrollableRegionByPoint(point);
  return region && region->CanScrollX(motion.x_);
}

void MarkdownRenderTree::InheritScrollState(
    const MarkdownRenderTree& previous) {
  if (scrollable_regions_.empty() || previous.scrollable_regions_.empty()) {
    return;
  }
  // A width change can add or remove entries anywhere in the scroll list.
  std::unordered_map<size_t, const RenderBlock*> old;
  old.reserve(previous.scrollable_regions_.size());
  for (const auto* block : previous.scrollable_regions_) {
    old.emplace(block->layout_block_id_, block);
  }
  for (const auto* block : scrollable_regions_) {
    const auto it = old.find(block->layout_block_id_);
    if (it != old.end() &&
        it->second->layout_block_type_ == block->layout_block_type_) {
      MutableBlock(*block)->SetScrollXOffset(it->second->GetScrollXOffset());
    }
  }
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
  truncation_paragraph_->truncation_visible_ =
      max_char_count >= truncation_paragraph_->GetCharRange().end_;
  truncation_paragraph_->UpdateTruncationBounds();
}

std::string MarkdownRenderTree::GetText(Range range) const {
  std::string text;
  GetRoot()->AppendText(range, text, '\n');
  return text;
}

void MarkdownRenderTree::ApplyStyleInRange(const MarkdownBaseStylePart& style,
                                           Range range) {
  auto run_style = std::make_shared<tttext::Style>();
  // Font selection is already fixed by shaping.
  MarkdownParserEmbed::SetTextStyle(nullptr, style, run_style.get());
  GetRoot()->VisitParagraphs(range, [&](const RenderParagraph& paragraph,
                                        Range local) {
    MutableParagraph(paragraph)->style_overrides_.push_back({local, run_style});
  });
}

int32_t MarkdownRenderTree::GetCharIndexByPoint(PointF point) const {
  const auto range = GetCharRangeByPoint(point);
  return range.start_ == range.end_ ? -1 : range.start_;
}

Range MarkdownRenderTree::GetCharRangeByPoint(PointF point,
                                              CharRangeType type) const {
  return GetRoot()->HitTest(point, type);
}

std::vector<RectF> MarkdownRenderTree::GetTextCharBoundingRect(
    Range range) const {
  return GetTextRects(range, MarkdownSelection::RectType::kCharBounding);
}

std::vector<RectF> MarkdownRenderTree::GetTextLineBoundingRect(
    Range range) const {
  return GetTextRects(range, MarkdownSelection::RectType::kSelection);
}

std::vector<RectF> MarkdownRenderTree::GetTextRects(
    Range range, MarkdownSelection::RectType type) const {
  std::vector<RectF> rects;
  GetRoot()->VisitTextBounds(range, {type},
                             [&](const RectF& rect) { rects.push_back(rect); });
  return rects;
}

RectF MarkdownRenderTree::GetTextBoundingRect(Range range) const {
  RectF bounds;
  GetRoot()->VisitTextBounds(range, {}, [&](const RectF& rect) {
    if (rect.IsEmpty()) {
      return;
    }
    if (bounds.IsEmpty()) {
      bounds = rect;
    } else {
      bounds.Union(rect);
    }
  });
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
      DistributeAttachment(index, range, /*relative=*/false,
                           fixed_attachment_paragraphs_);
    }
  }
}

void MarkdownRenderTree::ClearAttachments() {
  for (auto* paragraph : fixed_attachment_paragraphs_) {
    paragraph->fixed_attachments_.clear();
  }
  fixed_attachment_paragraphs_.clear();
  relative_attachment_indices_.clear();
  attachments_.clear();
}

void MarkdownRenderTree::DistributeAttachment(
    size_t index, Range range, bool relative,
    std::vector<RenderParagraph*>& touched) const {
  std::vector<RenderParagraph::AttachmentFragment*> fragments;
  float width = 0;
  GetRoot()->VisitParagraphs(
      range, [&](const RenderParagraph& paragraph, Range local) {
        // Attachment geometry stays local and unclipped across scroll changes.
        auto lines = paragraph.GetLineRects(local.start_, local.end_);
        if (lines.empty()) {
          return;
        }
        auto* owner = MutableParagraph(paragraph);
        auto& target =
            relative ? owner->relative_attachments_ : owner->fixed_attachments_;
        if (target.empty()) {
          touched.push_back(owner);
        }
        const float offset = width;
        for (const auto& line : lines) {
          width += line.GetWidth();
        }
        target.push_back(
            {attachments_[index].get(), local, std::move(lines), offset, 0});
        // This attachment visits each paragraph once.
        fragments.push_back(&target.back());
      });
  for (auto* fragment : fragments) {
    fragment->total_width_ = width;
  }
}

void MarkdownRenderTree::UpdateDrawableBounds(
    const TypewriterFrame& frame) const {
  GetRoot()->UpdateDrawableBounds(/*scrolled=*/false);
  UpdateFrameBounds(frame);
}

void MarkdownRenderTree::UpdateFrameBounds(const TypewriterFrame& frame) const {
  UpdateTruncationBounds(frame.max_char_count_);
  if (!use_default_cursor_ && cursor_) {
    cursor_->SetBounds(frame.cursor_rect_);
  }
}

void MarkdownRenderTree::Draw(tttext::ICanvasHelper* canvas,
                              MarkdownContext* context,
                              int32_t max_char_count) const {
  Draw(canvas, context, TypewriterFrame{max_char_count});
}

void MarkdownRenderTree::Draw(tttext::ICanvasHelper* canvas,
                              MarkdownContext* context,
                              const TypewriterFrame& frame) const {
  const auto max_char_count = frame.max_char_count_;
  UpdateFrameBounds(frame);
  const auto visible_end =
      std::min(max_char_count, GetRoot()->GetCharRange().end_);
  std::vector<RenderParagraph*> touched;
  for (const auto index : relative_attachment_indices_) {
    const auto range =
        ResolveAttachmentRange(*attachments_[index], visible_end);
    if (range.start_ < visible_end) {
      DistributeAttachment(index, range, /*relative=*/true, touched);
    }
  }
  GetRoot()->Draw(canvas, context, max_char_count);
  // A mixed range can extend into paragraphs skipped by this prefix.
  for (auto* paragraph : touched) {
    paragraph->relative_attachments_.clear();
  }
  if (frame.cursor_) {
    canvas->Save();
    if (frame.clip_) {
      const auto& clip = *frame.clip_;
      canvas->ClipRect(clip.GetLeft(), clip.GetTop(), clip.GetRight(),
                       clip.GetBottom(), true);
    }
    frame.cursor_->Draw(canvas, frame.cursor_rect_.GetLeft(),
                        frame.cursor_rect_.GetTop());
    canvas->Restore();
  }
}

std::string MarkdownRenderTree::Link::GetContent() const {
  const auto start = paragraph_->GetCharRange().start_;
  return paragraph_->GetText({range_.start_ - start, range_.end_ - start});
}

std::vector<const MarkdownRenderTree::Link*>
MarkdownRenderTree::GetLinksByViewRect(RectF view_rect) const {
  if (view_rect.IsEmpty()) {
    return {};
  }
  std::vector<const Link*> result;
  for (const auto& link : links_) {
    const auto* paragraph = link.paragraph_;
    const auto top = paragraph->GetGlobalOffset().y_;
    if (top >= view_rect.GetBottom() ||
        top + paragraph->GetRect().GetHeight() <= view_rect.GetTop()) {
      continue;
    }
    RenderNode::TextViewport viewport{.clip = view_rect};
    for (auto* block = paragraph->GetParent(); block;
         block = block->GetParent()) {
      block->ApplyViewport(viewport);
    }
    // A wrapped link's bounding box can contain gaps between its fragments.
    bool visible = false;
    paragraph->VisitTextBounds(link.range_, viewport, [&](const RectF& rect) {
      visible = visible || !rect.IsEmpty();
    });
    if (visible) {
      result.push_back(&link);
    }
  }
  return result;
}

RectF MarkdownRenderTree::GetImageBounds(const MarkdownImage& image) const {
  RenderNode::TextViewport viewport;
  const auto* paragraph = GetRoot()->FindParagraph(image.char_index_, viewport);
  const auto object = paragraph->FirstPlaceholder(
      image.char_index_ - paragraph->GetCharRange().start_);
  return viewport.Clip(paragraph->ToPageRect(object->bounds_));
}

std::vector<const MarkdownImage*> MarkdownRenderTree::GetImageByViewRect(
    RectF view_rect) const {
  if (view_rect.IsEmpty()) {
    return {};
  }
  std::vector<const MarkdownImage*> result;
  for (const auto& image : images_) {
    if (!view_rect.Intersection(GetImageBounds(image)).IsEmpty()) {
      result.push_back(&image);
    }
  }
  return result;
}

MarkdownRenderTree::ClickTarget MarkdownRenderTree::GetClickTargetByPoint(
    PointF point, int32_t max_char_count) const {
  if (links_.empty() && images_.empty() && attachments_.empty()) {
    return {};
  }
  const auto visible_end =
      std::min(max_char_count, GetRoot()->GetCharRange().end_);
  const auto index = GetCharIndexByPoint(point);
  if (index < 0 || index >= visible_end) {
    return {};
  }

  // Selection snaps to the nearest character even in whitespace or offscreen.
  const auto image =
      std::lower_bound(images_.begin(), images_.end(), index,
                       [](const MarkdownImage& item, int32_t pos) {
                         return item.char_index_ < pos;
                       });
  const bool is_image = image != images_.end() && image->char_index_ == index;
  const auto bounds = is_image ? GetImageBounds(*image)
                               : GetTextBoundingRect({index, index + 1});
  if (!bounds.Contains(point.x_, point.y_)) {
    return {};
  }

  for (const auto& link : links_) {
    if (index >= link.range_.start_ && index < link.range_.end_) {
      return {.link_ = &link};
    }
  }
  if (is_image && !image->url_.empty()) {
    return {.image_ = &*image};
  }
  for (const auto& attachment : attachments_) {
    const auto range = ResolveAttachmentRange(*attachment, visible_end);
    if (!attachment->id_.empty() && index >= range.start_ &&
        index < range.end_) {
      return {.attachment_ = attachment.get()};
    }
  }
  return {};
}

void MarkdownRenderTree::SetTypewriterCursor(
    const MarkdownTypewriterCursorStylePart& style,
    std::shared_ptr<MarkdownDrawable> custom_cursor) {
  cursor_align_ = style.vertical_align_;
  use_default_cursor_ = style.custom_cursor_.empty();
  cursor_ = std::move(custom_cursor);
}

void MarkdownRenderTree::PrepareDefaultCursor(MarkdownContext* context,
                                              float text_size) {
  if (cursor_ && cursor_text_size_ == text_size) {
    return;
  }
  tttext::Style style;
  style.SetFontDescriptor(
      tttext::FontDescriptor{{}, tttext::FontStyle::Normal(), 0});
  style.SetTextSize(text_size);
  style.SetForegroundColor(tttext::TTColor(tttext::TTColor::BLACK));
  cursor_ = MarkdownTextDelegate::FromText(context, "…", style);
  cursor_->Measure({.width_mode_ = tttext::LayoutMode::kAtMost});
  cursor_text_size_ = text_size;
}

MarkdownRenderTree::TypewriterFrame MarkdownRenderTree::PrepareTypewriterFrame(
    MarkdownContext* context, int32_t max_char_count, bool content_complete) {
  TypewriterFrame frame{max_char_count};
  const auto end = GetRoot()->GetCharRange().end_;
  const bool at_end = max_char_count >= end;
  if (max_char_count <= 0 || end == 0 || (at_end && content_complete) ||
      (!use_default_cursor_ && !cursor_)) {
    return frame;
  }

  // The next character already accounts for wrapping and paragraph changes.
  const auto index = at_end ? end - 1 : max_char_count;
  RenderNode::TextViewport viewport;
  const auto* paragraph = GetRoot()->FindParagraph(index, viewport);
  const auto local = index - paragraph->GetCharRange().start_;
  const auto object = paragraph->FirstPlaceholder(local);
  if (object != paragraph->placeholders_.end() &&
      object->char_index_ == local && object->is_block_view_) {
    return frame;
  }
  const auto* line =
      paragraph->GetRegion()->GetLine(paragraph->FirstLineForChar(local));
  float bounds[4];
  line->GetCharBoundingRect(bounds, local);
  const auto [left, top, width, height] = bounds;
  if (use_default_cursor_) {
    // Textra includes the previous run's end in QueryStyle. Query the
    // character's trailing boundary so a style change applies immediately.
    tttext::Style style;
    line->GetParagraph()->QueryStyle(local + 1, &style);
    PrepareDefaultCursor(context, style.GetTextSize());
  }
  const auto cursor_height = cursor_->GetDescent() - cursor_->GetAscent();
  float y = line->GetLineBaseLine() + cursor_->GetAscent();
  switch (cursor_align_) {
    case MarkdownVerticalAlign::kTop:
      y = line->GetLineTop();
      break;
    case MarkdownVerticalAlign::kBottom:
      y = line->GetLineBottom() - cursor_height;
      break;
    case MarkdownVerticalAlign::kCenter:
      y = line->GetLineTop() + (line->GetLineHeight() - cursor_height) / 2;
      break;
    default:
      break;
  }
  const auto rect = paragraph->ToPageRect(
      {left + (at_end ? width : 0), y, cursor_->GetAdvance(), cursor_height});
  if (!viewport.Clip(rect).IsEmpty()) {
    frame.cursor_ = cursor_;
    frame.cursor_rect_ = rect;
    frame.clip_ = viewport.clip;
  }
  return frame;
}

RectF MarkdownRenderTree::GetRegionRect(size_t index) const {
  const auto* region = GetRegion(index);
  const auto offset = region->GetGlobalOffset();
  auto rect = region->GetRect();
  rect.OffsetTo(offset.x_, offset.y_);
  return rect;
}

int32_t MarkdownRenderTree::GetRegionIndexByNode(const RenderNode& node) const {
  for (auto* child = &node; child->GetParent(); child = child->GetParent()) {
    if (child->GetParent() == GetRoot()) {
      return child->index_in_parent_;
    }
  }
  return -1;
}

int32_t MarkdownRenderTree::GetRegionIndexByCharIndex(
    int32_t char_index) const {
  const auto it = GetRoot()->FirstChildAtOrAfter(char_index);
  if (it == GetRegions().end() || char_index < (*it)->GetCharRange().start_) {
    return -1;
  }
  return (*it)->index_in_parent_;
}

Range MarkdownRenderTree::GetShowedRegions(float top, float bottom) const {
  const auto& regions = GetRegions();
  if (regions.empty()) {
    return {-1, -1};
  }
  if (top > bottom) {
    std::swap(top, bottom);
  }
  const float root_y = GetRoot()->GetGlobalOffset().y_;
  top -= root_y;
  bottom -= root_y;
  const auto at = [&](float y) {
    const auto it = std::lower_bound(regions.begin(), regions.end(), y,
                                     [](const RenderNode* node, float y) {
                                       return node->GetRect().GetBottom() < y;
                                     });
    return it == regions.end() ? GetRegionCount() - 1 : (*it)->index_in_parent_;
  };
  auto first = at(top);
  if (first > 0 && GetRegion(first)->GetRect().GetTop() > top) {
    --first;
  }
  return {first, at(bottom)};
}

Range MarkdownRenderTree::GetChangedRegionsWhenAnimationUpdated(
    int32_t from_step, int32_t to_step) const {
  const auto end = GetRoot()->GetCharRange().end_;
  if (end == 0) {
    return {-1, -1};
  }
  if (from_step > to_step) {
    std::swap(from_step, to_step);
  }
  // Relative attachments move with the visible prefix, including on rewind.
  int32_t offset = 0;
  for (const auto index : relative_attachment_indices_) {
    const auto& attachment = *attachments_[index];
    offset = std::min({offset, attachment.start_index_, attachment.end_index_});
  }
  return {GetRegionIndexByCharIndex(std::clamp(from_step + offset, 0, end - 1)),
          GetRegionIndexByCharIndex(std::clamp(to_step, 0, end - 1))};
}

}  // namespace serval::markdown
