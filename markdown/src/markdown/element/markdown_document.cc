// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/element/markdown_document.h"

#include "markdown/element/markdown_list_item.h"
#include "markdown/element/markdown_run_delegates.h"
#include "markdown/layout/markdown_selection.h"
#include "markdown/parser/embed/markdown_parser_embed.h"
#include "markdown/utils/markdown_string_utils.h"

namespace {

void TrimLineBreaks(std::string* text) {
  const auto first_content = text->find_first_not_of("\r\n");
  if (first_content == std::string::npos) {
    text->clear();
    return;
  }
  text->erase(0, first_content);
  while (!text->empty() && (text->back() == '\n' || text->back() == '\r')) {
    text->pop_back();
  }
}

}  // namespace

namespace serval::markdown {
std::string MarkdownLink::GetContent() const {
  std::string content;
  const auto paragraph_offset =
      char_start_ - char_start_in_paragraph_ - element_->GetCharStart();
  element_->AppendParagraphText(
      *attached_paragraph_, paragraph_offset, char_start_in_paragraph_,
      char_start_in_paragraph_ + char_count_, content);
  return content;
}

const MarkdownLink* MarkdownDocument::GetLinkByTouchPosition(PointF point) {
  if (links_.empty()) {
    return nullptr;
  }
  auto page = GetPage();
  if (page == nullptr || page->regions_.empty()) {
    return nullptr;
  }
  auto touch_range = MarkdownSelection::GetCharRangeByPoint(
      page.get(), point, MarkdownSelection::CharRangeType::kChar);
  for (const auto& link : links_) {
    if (touch_range.start_ >= static_cast<int32_t>(link.char_start_) &&
        touch_range.start_ <
            static_cast<int32_t>(link.char_start_ + link.char_count_)) {
      return &link;
    }
  }
  return nullptr;
}

Range MarkdownDocument::GetCharRangeByViewRect(RectF view_rect) {
  auto page = GetPage();
  if (page == nullptr || page->regions_.empty()) {
    return {};
  }
  PointF start{view_rect.GetLeft(), view_rect.GetTop()};
  PointF end{view_rect.GetRight(), view_rect.GetBottom()};

  auto touch_start = MarkdownSelection::GetCharRangeByPoint(
      page.get(), start, MarkdownSelection::CharRangeType::kChar);
  auto touch_end = MarkdownSelection::GetCharRangeByPoint(
      page.get(), end, MarkdownSelection::CharRangeType::kChar);
  auto touch_range = Range{touch_start.start_, touch_end.end_};
  return touch_range;
}

std::vector<MarkdownLink*> MarkdownDocument::GetLinksByViewRect(
    RectF view_rect) {
  if (links_.empty()) {
    return {};
  }
  auto touch_range = GetCharRangeByViewRect(view_rect);
  if (touch_range.start_ == touch_range.end_)
    return {};
  std::vector<MarkdownLink*> result;
  for (auto& link : links_) {
    if (touch_range.start_ >=
            static_cast<int32_t>(link.char_start_ + link.char_count_) ||
        touch_range.end_ <= static_cast<int32_t>(link.char_start_)) {
      continue;
    }
    result.emplace_back(&link);
  }
  return result;
}

std::vector<MarkdownImage*> MarkdownDocument::GetImageByViewRect(
    RectF view_rect) {
  if (images_.empty()) {
    return {};
  }
  auto touch_range = GetCharRangeByViewRect(view_rect);
  std::vector<MarkdownImage*> result;
  for (auto& image : images_) {
    if (image.char_index_ >= touch_range.start_ &&
        image.char_index_ < touch_range.end_) {
      result.emplace_back(&image);
    }
  }
  return result;
}

PointF MarkdownDocument::GetElementOrigin(int32_t char_index, bool is_block) {
  auto page = GetPage();
  if (page == nullptr || page->regions_.empty()) {
    return PointF{0.f, 0.f};
  }
  if (is_block) {
    const auto it = std::find_if(inline_views_.begin(), inline_views_.end(),
                                 [char_index](const auto& view) {
                                   return view.char_index_ == char_index &&
                                          view.is_block_view_;
                                 });
    if (it != inline_views_.end())
      return GetInlineViewOrigin(*it);
  }
  std::vector<RectF> rects = MarkdownSelection::GetSelectionRectByCharPos(
      page.get(), char_index, char_index + 1,
      MarkdownSelection::RectType::kCharBounding);
  if (!rects.empty()) {
    float x = is_block ? 0 : rects[0].GetLeft();
    return PointF{x, rects[0].GetTop()};
  }
  return PointF{0.f, 0.f};
}

PointF MarkdownDocument::GetInlineViewOrigin(const MarkdownInlineView& view) {
  if (!view.is_block_view_)
    return GetElementOrigin(view.char_index_);
  const auto page = GetPage();
  const auto index = GetRegionIndexByCharIndex(view.char_index_);
  if (index < 0)
    return {};
  const auto rects = MarkdownSelection::GetSelectionRectByCharPos(
      page.get(), view.char_index_, view.char_index_ + 1,
      MarkdownSelection::RectType::kCharBounding);
  if (rects.empty())
    return {};
  const auto& rect = rects.front();
  const float left =
      page->GetRegion(index)->in_list_item_
          ? rect.GetLeft() + (rect.GetWidth() - view.view_->GetAdvance()) / 2
          : 0.f;
  return {left, rect.GetTop()};
}

PointF MarkdownDocument::GetTruncationOrigin() {
  auto page = GetPage();
  if (!truncation_delegate_ || page == nullptr || page->regions_.empty()) {
    return PointF{0.f, 0.f};
  }
  auto char_count = MarkdownSelection::GetPageCharCount(page.get());
  if (static_cast<uint32_t>(char_count) >=
      para_vec_.back()->GetCharStart() + para_vec_.back()->GetCharCount()) {
    return {0.f, 0.f};
  }
  auto last_region = page->regions_.back();
  auto last_element = last_region->element_.get();
  if (last_element->GetType() == MarkdownElementType::kParagraph) {
    auto left_offset = last_region->rect_.GetLeft();
    auto top_offset = last_region->rect_.GetTop();
    return {truncation_delegate_->GetXOffset() + left_offset,
            top_offset + truncation_delegate_->GetYOffset()};
  }
  return {0.f, 0.f};
}

std::pair<float, float> MarkdownDocument::GetInlineViewOrigin(
    const char* idSelector) {
  if (idSelector == nullptr) {
    return std::make_pair(0.f, 0.f);
  }
  for (auto& inline_view : inline_views_) {
    if (idSelector == inline_view.id_) {
      auto pos = GetInlineViewOrigin(inline_view);
      return std::make_pair(pos.x_, pos.y_);
    }
  }

  if (truncation_delegate_ != nullptr &&
      style_.truncation_.truncation_.content_ == idSelector) {
    // is truncation view
    auto pos = GetTruncationOrigin();
    return std::make_pair(pos.x_, pos.y_);
  }

  return std::make_pair(0.f, 0.f);
}

std::vector<std::pair<std::string, PointF>>
MarkdownDocument::GetAllInlineViewOrigin() {
  std::vector<std::pair<std::string, PointF>> inline_views;
  inline_views.reserve(inline_views_.size() + 1);
  for (auto& item : inline_views_) {
    inline_views.emplace_back(item.id_, GetInlineViewOrigin(item));
  }
  if (truncation_delegate_ != nullptr) {
    // is truncation view
    auto pos = GetTruncationOrigin();
    if (pos != PointF{0, 0}) {
      inline_views.emplace_back(style_.truncation_.truncation_.content_, pos);
    }
  }
  return inline_views;
}

std::vector<std::string> MarkdownDocument::GetAllInlineViewId() {
  std::vector<std::string> inline_views;
  inline_views.reserve(inline_views_.size() + 1);
  for (auto& item : inline_views_) {
    inline_views.emplace_back(item.id_);
  }
  if (truncation_delegate_ != nullptr) {
    // is truncation view
    inline_views.emplace_back(style_.truncation_.truncation_.content_);
  }
  return inline_views;
}

std::string MarkdownDocument::GetContentByCharPos(int32_t char_pos_start,
                                                  int32_t char_pos_end) {
  auto page = GetPage();
  if (page == nullptr || page->regions_.empty()) {
    return "";
  }
  return MarkdownSelection::GetContentByCharPos(page.get(), char_pos_start,
                                                char_pos_end);
}

int32_t MarkdownDocument::GetLineCount() {
  return MarkdownSelection::GetLineCount(GetPage().get());
}

std::vector<int32_t> MarkdownDocument::GetLineEndCharIndices() {
  return MarkdownSelection::GetLineEndCharIndices(GetPage().get());
}

std::vector<std::string> MarkdownDocument::GetLineTexts() {
  const auto page = GetPage();
  if (page == nullptr) {
    return {};
  }
  const auto line_ends = MarkdownSelection::GetLineEndCharIndices(page.get());
  std::vector<std::string> lines;
  lines.reserve(line_ends.size());
  int32_t line_start = 0;
  for (const auto line_end : line_ends) {
    auto text = MarkdownSelection::GetContentByCharPos(page.get(), line_start,
                                                       line_end);
    TrimLineBreaks(&text);
    lines.emplace_back(std::move(text));
    line_start = line_end;
  }
  return lines;
}

int32_t MarkdownDocument::GetCharIndexByLineIndex(int32_t line_index) {
  return MarkdownSelection::GetCharIndexByLineIndex(GetPage().get(),
                                                    line_index);
}

int32_t MarkdownDocument::GetLineIndexByCharIndex(int32_t char_index) {
  return MarkdownSelection::GetLineIndexByCharIndex(GetPage().get(),
                                                    char_index);
}

namespace {
void CollectParagraphs(
    const std::shared_ptr<MarkdownElement>& element,
    std::vector<std::shared_ptr<MarkdownElement>>& paragraphs) {
  if (!element->IsBlock()) {
    paragraphs.push_back(element);
    return;
  }
  const auto& block = static_cast<const MarkdownBlockElement&>(*element);
  const auto start = paragraphs.size();
  if (block.GetType() == MarkdownElementType::kListItem) {
    const auto& item = static_cast<const MarkdownListItem&>(block);
    if (item.HasVisibleMarker())
      paragraphs.push_back(item.GetMarker());
  }
  for (const auto& child : block.GetChildren()) {
    CollectParagraphs(child, paragraphs);
  }
  if (paragraphs.size() > start &&
      block.GetMarkdownSourceType() == MarkdownSyntaxType::kQuote) {
    paragraphs.back()->SetSpaceAfter(0);
  }
}
}  // namespace

void MarkdownDocument::AddElement(std::shared_ptr<MarkdownElement> element) {
  CollectParagraphs(element, para_vec_);
  root_.AddChild(std::move(element));
}

void MarkdownDocument::ClearForParse() {
  markdown_index_to_char_index_.clear();
  inline_views_.clear();
  links_.clear();
  para_vec_.clear();
  border_attachments_.clear();
  root_.GetChildren().clear();
  images_.clear();

  truncation_text_.clear();
  truncation_delegate_.reset();
  truncation_placeholder_.reset();
  truncation_pending_ = false;
  if (style_.truncation_.truncation_.truncation_type_ ==
      MarkdownTruncationType::kView) {
    // Paragraph styles are copied during parsing. Mark the styles that use the
    // custom ellipsis, then give TTText the platform view itself during layout.
    truncation_placeholder_ = std::make_shared<MarkdownEmptySpaceDelegate>(0);
    truncation_pending_ = true;
  } else {
    UpdateTruncation(0);
  }
}

void MarkdownDocument::MeasureParagraphDelegates(
    MarkdownParagraphElement& paragraph, float width, float height) {
  paragraph.MeasureDelegates({.width_ = width,
                              .width_mode_ = tttext::LayoutMode::kAtMost,
                              .height_ = height});
  ResolveParagraphTruncation(paragraph.GetParagraph()->GetParagraphStyle(),
                             width);
}

void MarkdownDocument::ResolveParagraphTruncation(tttext::ParagraphStyle& style,
                                                  float width) {
  if (truncation_placeholder_ &&
      style.GetEllipsisDelegate() == truncation_placeholder_) {
    if (truncation_pending_) {
      UpdateTruncation(width);
    }
    style.SetEllipsis(truncation_delegate_);
  }
  if (truncation_delegate_ &&
      style.GetEllipsisDelegate() == truncation_delegate_) {
    truncation_delegate_->Measure(
        {.width_ = width, .width_mode_ = tttext::LayoutMode::kAtMost});
  }
}

void MarkdownDocument::UpdateTruncation(float width) {
  truncation_pending_ = false;
  const auto& truncation = style_.truncation_.truncation_;
  truncation_delegate_.reset();
  truncation_text_.clear();
  if (truncation.truncation_type_ == MarkdownTruncationType::kText) {
    truncation_text_ = U8StringToU16(truncation.content_);
  } else if (truncation.truncation_type_ == MarkdownTruncationType::kView &&
             loader_) {
    truncation_delegate_ = loader_->LoadInlineView(
        truncation.content_.c_str(), width, MeasureSpec::LAYOUT_MAX_SIZE);
  }
}

std::vector<Range> MarkdownDocument::GetSyntaxSourceRanges(
    std::string_view tag) {
  std::vector<Range> ranges;
  auto type = TagToSyntaxType(tag);
  if (type == MarkdownSyntaxType::kUndefined)
    return ranges;
  for (auto& para : para_vec_) {
    if (para->GetMarkdownSourceType() == type) {
      ranges.emplace_back(para->GetMarkdownSourceRange());
    }
  }
  return ranges;
}

MarkdownSyntaxType MarkdownDocument::TagToSyntaxType(std::string_view tag) {
  static const std::vector<std::pair<std::string_view, MarkdownSyntaxType>>
      tags_map = {{"codeBlock", MarkdownSyntaxType::kCodeBlock},
                  {"quote", MarkdownSyntaxType::kQuote},
                  {"unorderedList", MarkdownSyntaxType::kUnorderedList},
                  {"orderedList", MarkdownSyntaxType::kOrderedList},
                  {"table", MarkdownSyntaxType::kTable}};
  for (auto& [str, type] : tags_map) {
    if (tag == str) {
      return type;
    }
  }
  return MarkdownSyntaxType::kUndefined;
}

std::vector<std::string> MarkdownDocument::GetAllImageUrl() {
  std::vector<std::string> images;
  images.reserve(images_.size());
  for (auto& image : images_) {
    images.emplace_back(image.url_);
  }
  return images;
}

std::string MarkdownDocument::GetImageByTouchPosition(
    serval::markdown::PointF point) {
  if (images_.empty()) {
    return "";
  }
  auto page = GetPage();
  if (page == nullptr || page->regions_.empty()) {
    return "";
  }
  auto touch_range = MarkdownSelection::GetCharRangeByPoint(
      page.get(), point, MarkdownSelection::CharRangeType::kChar);
  for (const auto& image : images_) {
    if (touch_range.start_ == static_cast<int32_t>(image.char_index_)) {
      return image.url_;
    }
  }
  return "";
}

bool MarkdownDocument::TouchPointCanScroll(PointF point, float safe_offset) {
  auto page = GetPage();
  if (page == nullptr || page->regions_.empty()) {
    return false;
  }
  auto region_index =
      MarkdownSelection::FindClosestRegionIndex(page.get(), point.y_);
  auto* region = page->regions_[region_index];
  if (region->scroll_x_) {
    auto view_rect = region->scroll_x_view_rect_;
    auto rect = RectF::MakeLTWH(
        view_rect.GetLeft() + safe_offset, view_rect.GetTop(),
        view_rect.GetWidth() - 2 * safe_offset, view_rect.GetHeight());
    if (rect.Contains(point.x_, point.y_)) {
      return true;
    }
  }
  return false;
}

bool MarkdownDocument::GetScrollXRegionOffset(uint32_t region_index,
                                              float* scroll_offset) {
  auto page = GetPage();
  if (page == nullptr) {
    return false;
  }
  auto* region = page->GetRegion(region_index);
  if (region == nullptr || !region->scroll_x_) {
    return false;
  }
  if (scroll_offset != nullptr) {
    *scroll_offset = region->scroll_x_offset_;
  }
  return true;
}

bool MarkdownDocument::SetScrollXRegionOffset(uint32_t region_index,
                                              float scroll_offset) {
  auto page = GetPage();
  if (page == nullptr) {
    return false;
  }
  auto* region = page->GetRegion(region_index);
  if (region == nullptr || !region->scroll_x_) {
    return false;
  }
  const auto outer_rect =
      region->border_ == nullptr ? region->rect_ : region->border_->rect_;
  const float min_offset =
      region->scroll_x_view_rect_.GetRight() - outer_rect.GetRight();
  const float max_offset =
      region->scroll_x_view_rect_.GetLeft() - outer_rect.GetLeft();
  scroll_offset = std::min(max_offset, scroll_offset);
  scroll_offset = std::max(min_offset, scroll_offset);
  if (scroll_offset == region->scroll_x_offset_) {
    return false;
  }
  region->scroll_x_offset_ = scroll_offset;
  return true;
}

void MarkdownDocument::UpdateInlineViewBoundsInRegion(uint32_t region_index) {
  auto page = GetPage();
  if (page == nullptr) {
    return;
  }
  auto* region = page->GetRegion(region_index);
  if (region == nullptr || region->element_ == nullptr) {
    return;
  }
  const int32_t region_start =
      static_cast<int32_t>(region->element_->GetCharStart());
  const int32_t region_end =
      region_start + static_cast<int32_t>(region->element_->GetCharCount());
  for (const auto& inline_view : inline_views_) {
    if (inline_view.view_ == nullptr ||
        inline_view.char_index_ < region_start ||
        inline_view.char_index_ >= region_end) {
      continue;
    }
    auto pos = GetInlineViewOrigin(inline_view);
    inline_view.view_->SetBounds(RectF::MakeLTWH(
        pos.x_, pos.y_, inline_view.view_->GetAdvance(),
        inline_view.view_->GetDescent() - inline_view.view_->GetAscent()));
  }
}

MarkdownTouchState MarkdownDocument::OnTouchEvent(
    serval::markdown::MarkdownTouchEventType type,
    serval::markdown::PointF point) {
  auto page = GetPage();
  if (page == nullptr || page->regions_.empty()) {
    touch_state_ = MarkdownTouchState::kNone;
    return touch_state_;
  }
  if (type == MarkdownTouchEventType::kDown) {
    touch_state_ = MarkdownTouchState::kNone;
    touch_down_ = true;
    touch_down_point_ = point;
    auto region_index =
        MarkdownSelection::FindClosestRegionIndex(page.get(), point.y_);
    auto* region = page->regions_[region_index];
    if (region->scroll_x_ &&
        region->scroll_x_view_rect_.Contains(point.x_, point.y_)) {
      touch_down_region_index_ = region_index;
      touch_down_region_origin_scroll_offset_ = region->scroll_x_offset_;
    } else {
      touch_down_region_index_ = -1;
    }
  } else if (type == MarkdownTouchEventType::kMove) {
    if (touch_down_ && touch_down_region_index_ >= 0 &&
        static_cast<uint32_t>(touch_down_region_index_) <
            page->regions_.size()) {
      auto* touch_down_region = page->regions_[touch_down_region_index_];
      float x_offset = point.x_ - touch_down_point_.x_;
      if (touch_down_region->scroll_x_ &&
          (touch_state_ == MarkdownTouchState::kOnScroll ||
           std::abs(x_offset) > 1)) {
        x_offset += touch_down_region_origin_scroll_offset_;
        auto outer_rect = touch_down_region->border_ == nullptr
                              ? touch_down_region->rect_
                              : touch_down_region->border_->rect_;
        float min_offset = touch_down_region->scroll_x_view_rect_.GetRight() -
                           outer_rect.GetRight();
        float max_offset = touch_down_region->scroll_x_view_rect_.GetLeft() -
                           outer_rect.GetLeft();
        x_offset = std::min(max_offset, x_offset);
        x_offset = std::max(min_offset, x_offset);
        if (x_offset != touch_down_region->scroll_x_offset_) {
          touch_down_region->scroll_x_offset_ = x_offset;
          touch_state_ = MarkdownTouchState::kOnScroll;
        }
      }
    }
  } else {
    touch_down_ = false;
    touch_down_region_index_ = -1;
    touch_state_ = MarkdownTouchState::kNone;
  }
  return touch_state_;
}

void MarkdownDocument::ApplyStyleInRange(const MarkdownBaseStylePart& style,
                                         Range range) {
  tttext::Style run_style;
  MarkdownParserEmbed::SetTTStyleByMarkdownBaseStyle(this, style, &run_style);
  for (const auto& element : para_vec_) {
    const int32_t start = element->GetCharStart();
    if (start >= range.end_)
      break;
    const int32_t from = std::max(start, range.start_);
    const int32_t to = std::min(
        start + static_cast<int32_t>(element->GetCharCount()), range.end_);
    if (from < to && element->GetType() == MarkdownElementType::kParagraph) {
      static_cast<MarkdownParagraphElement*>(element.get())
          ->GetParagraph()
          ->ApplyStyleInRange(run_style, from - start, to - from);
    }
  }
}

int32_t MarkdownDocument::MarkdownOffsetToCharOffset(
    int32_t markdown_offset, MarkdownOffsetBoundaryType boundary_type) {
  if (markdown_index_to_char_index_.empty()) {
    return 0;
  }
  auto iter =
      std::lower_bound(markdown_index_to_char_index_.begin(),
                       markdown_index_to_char_index_.end(), markdown_offset,
                       [](const std::pair<Range, Range>& pair, int32_t offset) {
                         return pair.first.end_ <= offset;
                       });
  if (iter == markdown_index_to_char_index_.end()) {
    return markdown_index_to_char_index_.back().second.end_;
  }
  if (markdown_offset < iter->first.start_) {
    if (boundary_type == MarkdownOffsetBoundaryType::kExclusive &&
        iter != markdown_index_to_char_index_.begin()) {
      return (iter - 1)->second.end_;
    }
    return iter->second.start_;
  }
  if (markdown_offset > iter->first.end_) {
    return iter->second.end_;
  }
  return std::min(iter->second.start_ + (markdown_offset - iter->first.start_),
                  iter->second.end_);
}

int32_t MarkdownDocument::CharOffsetToMarkdownOffset(
    int32_t char_offset, MarkdownOffsetBoundaryType boundary_type) {
  if (markdown_index_to_char_index_.empty()) {
    return 0;
  }
  auto iter =
      std::lower_bound(markdown_index_to_char_index_.begin(),
                       markdown_index_to_char_index_.end(), char_offset,
                       [](const std::pair<Range, Range>& pair, int32_t offset) {
                         return pair.second.end_ <= offset;
                       });
  if (iter == markdown_index_to_char_index_.end()) {
    return markdown_index_to_char_index_.back().first.end_;
  }
  if (char_offset < iter->second.start_) {
    if (boundary_type == MarkdownOffsetBoundaryType::kExclusive &&
        iter != markdown_index_to_char_index_.begin()) {
      return (iter - 1)->first.end_;
    }
    return iter->first.start_;
  }
  if (char_offset > iter->second.end_) {
    return iter->first.end_;
  }
  return iter->first.start_ + (char_offset - iter->second.start_);
}

int32_t MarkdownDocument::GetCharIndexByTouchPosition(
    serval::markdown::PointF point) {
  auto page = GetPage();
  if (page == nullptr || page->regions_.empty()) {
    return -1;
  }
  auto touch_range = MarkdownSelection::GetCharRangeByPoint(
      page.get(), point, MarkdownSelection::CharRangeType::kChar);
  return touch_range.start_;
}

const MarkdownTextAttachment*
MarkdownDocument::GetTextClickRangeByTouchPosition(
    serval::markdown::PointF position) {
  auto page = GetPage();
  const auto& attachments = page->GetTextAttachments();
  if (attachments.empty())
    return nullptr;
  auto index = GetCharIndexByTouchPosition(position);
  for (const auto& range : attachments) {
    if (!range->id_.empty() && index >= range->start_index_ &&
        index < range->end_index_) {
      return range.get();
    }
  }
  return nullptr;
}

int32_t MarkdownDocument::GetRegionIndexByCharIndex(int32_t char_index) {
  auto page = GetPage();
  if (page == nullptr || char_index < 0) {
    return -1;
  }
  for (uint32_t i = 0; i < page->regions_.size(); i++) {
    auto& region = page->regions_[i];
    if (region->GetCharStart() <= static_cast<uint32_t>(char_index) &&
        region->GetCharEnd() > static_cast<uint32_t>(char_index)) {
      return i;
    }
  }
  return -1;
}

std::vector<std::string> MarkdownDocument::GetVisibleInlineViews(
    int32_t animation_step, bool content_complete) {
  std::vector<std::string> result;
  auto page = GetPage();
  if (page == nullptr || page->regions_.empty()) {
    return result;
  }
  int32_t char_count = MarkdownSelection::GetPageCharCount(page.get());
  animation_step = std::min(animation_step, char_count);
  for (auto& inline_view : inline_views_) {
    auto& id = inline_view.id_;
    int32_t index = inline_view.char_index_;
    if (index < animation_step) {
      result.emplace_back(id);
    }
  }
  auto& cursor_id = style_.typewriter_cursor_.typewriter_cursor_.custom_cursor_;
  if (!cursor_id.empty()) {
    if (!content_complete || animation_step < char_count) {
      result.emplace_back(cursor_id);
    }
  }
  if (animation_step >= char_count && !para_vec_.empty() &&
      (static_cast<uint32_t>(char_count) <
       para_vec_.back()->GetCharStart() + para_vec_.back()->GetCharCount()) &&
      (truncation_delegate_ != nullptr)) {
    result.emplace_back(style_.truncation_.truncation_.content_);
  }
  return result;
}

Range MarkdownDocument::GetChangedRegionsWhenAnimationUpdated(int32_t from_step,
                                                              int32_t to_step) {
  auto page = GetPage();
  if (page == nullptr || page->regions_.empty()) {
    return {0, 0};
  }
  if (from_step > to_step) {
    std::swap(from_step, to_step);
  }
  int32_t min_attachment_index = 0;
  for (const auto& attachment : page->GetTextAttachments()) {
    min_attachment_index =
        std::min(attachment->start_index_, min_attachment_index);
    min_attachment_index =
        std::min(attachment->end_index_, min_attachment_index);
  }
  from_step += min_attachment_index;
  const int32_t page_char_count =
      MarkdownSelection::GetPageCharCount(page.get());
  if (page_char_count <= 0) {
    return {-1, -1};
  }
  from_step = std::max(0, std::min(from_step, page_char_count - 1));
  to_step = std::max(0, std::min(to_step, page_char_count - 1));
  auto start = GetRegionIndexByCharIndex(from_step);
  auto end = GetRegionIndexByCharIndex(to_step);
  return {.start_ = start, .end_ = end};
}

Range MarkdownDocument::GetShowedRegions(float top, float bottom) {
  auto page = GetPage();
  if (page == nullptr || page->regions_.empty()) {
    return {0, 0};
  }
  if (top > bottom) {
    std::swap(top, bottom);
  }
  int32_t start = MarkdownSelection::FindClosestRegionIndex(page.get(), top);
  if (start > 0) {
    auto start_rect = page->GetRegionRect(start);
    if (start_rect.GetTop() > top) {
      start -= 1;
    }
  }
  int32_t end = MarkdownSelection::FindClosestRegionIndex(page.get(), bottom);
  if (end + 1 < static_cast<int32_t>(page->GetRegionCount())) {
    auto end_rect = page->GetRegionRect(end);
    if (end_rect.GetBottom() < bottom) {
      end += 1;
    }
  }
  return {start, end};
}

Range MarkdownDocument::GetShowedExtraContents(float top, float bottom) {
  auto page = GetPage();
  if (page == nullptr) {
    return {-1, -1};
  }
  const auto count = static_cast<int32_t>(page->GetExtraBorderCount());
  Range visible{-1, -1};
  for (int32_t i = 0; i < count; ++i) {
    const auto& rect = page->GetExtraBorder(i)->rect_;
    if (rect.GetBottom() > top && rect.GetTop() <= bottom) {
      if (visible.start_ < 0)
        visible.start_ = i;
      visible.end_ = i;
    }
  }
  return visible;
}

void MarkdownDocument::InheritState(
    serval::markdown::MarkdownDocument* old_document) {
  if (old_document != nullptr) {
    auto old_page = old_document->GetPage();
    if (old_page != nullptr) {
      inherited_scroll_state_ = old_page->GetScrollState();
    }
  }
}

void MarkdownDocument::TrimParagraphSpaces() const {
  for (bool first : {true, false}) {
    const MarkdownBlockElement* block = &root_;
    while (!block->GetChildren().empty()) {
      const auto& children = block->GetChildren();
      auto* element = (first ? children.front() : children.back()).get();
      auto style = element->GetBlockStyle();
      if (first) {
        style.margin_top_ = style.padding_top_ = 0;
      } else {
        style.margin_bottom_ = style.padding_bottom_ = 0;
        element->SetSpaceAfter(0);
      }
      element->SetBlockStyle(style);
      if (!element->IsBlock())
        break;
      block = static_cast<MarkdownBlockElement*>(element);
    }
  }
}

}  // namespace serval::markdown
