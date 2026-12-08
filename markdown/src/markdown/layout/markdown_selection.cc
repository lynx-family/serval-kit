// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_selection.h"

#include <limits>

#include "markdown/element/markdown_table.h"
#include "markdown/utils/markdown_string_utils.h"
namespace serval::markdown {
Range MarkdownSelection::GetCharRangeByPoint(
    const serval::markdown::MarkdownPage* page, PointF point,
    CharRangeType type) {
  const int index = FindClosestRegionIndex(page, point.y_);
  if (index < 0)
    return {};
  const auto* body = page->GetRegion(index);
  const auto* region = body;
  if (const auto& marker = body->list_marker_;
      marker && marker->element_->GetCharCount() &&
      marker->rect_.Contains(point.x_, point.y_)) {
    region = marker;
  }

  point -= PointF{region->rect_.GetLeft(), region->rect_.GetTop()};
  if (region->scroll_x_)
    point.x_ -= region->scroll_x_offset_;
  int start = region->element_->GetCharStart();
  int paragraph_start = body->GetCharStart();
  int end = body->GetCharEnd();
  const tttext::LayoutRegion* text;
  tttext::Paragraph* paragraph;
  if (region->element_->GetType() == MarkdownElementType::kTable) {
    const auto& table = *static_cast<const MarkdownPageTableRegion*>(region);
    const int row = FindTableRowIndex(table.table_.get(), point.y_);
    const int column = FindTableColumnIndex(table.table_.get(), point.x_);
    const auto& cell =
        static_cast<const MarkdownTableElement&>(*region->element_)
            .GetTable()
            ->GetCell(row, column);
    const auto& cell_region = table.table_->GetCell(row, column);
    text = cell_region.region_.get();
    if (!cell.element_ || !text) {
      const int offset = cell.char_start_;
      return {offset, offset + 1};
    }
    start += cell.char_start_;
    paragraph_start = start;
    end = start + cell.char_count_;
    paragraph = cell.GetParagraph();
    point -= PointF{cell_region.cell_rect_.GetLeft(),
                    cell_region.cell_rect_.GetTop()} +
             cell_region.region_offset_;
  } else if (region->element_->GetType() == MarkdownElementType::kParagraph) {
    text =
        static_cast<const MarkdownPageParagraphRegion*>(region)->region_.get();
    paragraph = static_cast<const MarkdownParagraphElement&>(*region->element_)
                    .GetParagraph();
  } else {
    return {};
  }

  if (type == CharRangeType::kParagraph)
    return {paragraph_start, end};
  const auto* line = text->GetLine(FindRegionLineIndex(text, point.y_));
  int position = line->GetStartCharPos() + GetCharPosInLineByX(line, point.x_);
  if (type != CharRangeType::kSentence)
    return {start + position, start + position + 1};
  if (region != body) {
    paragraph = static_cast<const MarkdownParagraphElement&>(*body->element_)
                    .GetParagraph();
    start = body->element_->GetCharStart();
    position = 0;
  }
  const auto sentence = GetSentenceOfChar(paragraph, position);
  return {sentence.start_ == 0 ? paragraph_start : start + sentence.start_,
          start + sentence.end_};
}

int MarkdownSelection::FindClosestRegionIndex(
    const serval::markdown::MarkdownPage* page, float y) {
  if (page == nullptr || page->regions_.empty()) {
    return -1;
  }
  auto lower_iter =
      std::lower_bound(page->regions_.begin(), page->regions_.end(), y,
                       [](const MarkdownPageRegion* region, float y) -> bool {
                         return region->GetContentRect().GetTop() < y;
                       });
  int index =
      std::max(0, static_cast<int>(lower_iter - page->regions_.begin()) - 1);
  const int last = static_cast<int>(page->GetRegionCount()) - 1;
  const auto selectable = [&](int i) {
    const auto type = page->GetRegion(i)->element_->GetType();
    return type == MarkdownElementType::kParagraph ||
           type == MarkdownElementType::kTable;
  };
  while (index < last && !selectable(index))
    ++index;
  const float bottom = page->GetRegion(index)->GetContentRect().GetBottom();
  if (index == last || y <= bottom || !selectable(index + 1))
    return index;
  const float next_top = page->GetRegion(index + 1)->GetContentRect().GetTop();
  return y - bottom < next_top - y ? index : index + 1;
}

int MarkdownSelection::FindRegionLineIndex(const tttext::LayoutRegion* region,
                                           float y) {
  int start = 0, len = region->GetLineCount(), mid = 0;
  while (len != 0) {
    int half_len = len / 2;
    mid = start + half_len;
    auto* line = region->GetLine(mid);
    float line_top = line->GetLineTop();
    float line_bottom = line->GetLineBottom();
    if (line_bottom < y) {
      start = ++mid;
      len -= half_len + 1;
    } else if (line_top > y) {
      len = half_len;
    } else {
      return mid;
    }
  }
  if (mid > 0) {
    mid -= 1;
  }
  if (mid == static_cast<int32_t>(region->GetLineCount()) - 1) {
    return mid;
  } else {
    auto line_bottom = region->GetLine(mid)->GetLineBottom();
    auto next_top = region->GetLine(mid + 1)->GetLineTop();
    if ((y - line_bottom) < (next_top - y)) {
      return mid;
    } else {
      return mid + 1;
    }
  }
}

int MarkdownSelection::FindTableRowIndex(
    serval::markdown::MarkdownTableRegion* table, float y) {
  auto iter = std::lower_bound(
      table->cells_.begin(), table->cells_.end(), y,
      [](const std::vector<MarkdownTableRegionCell>& var, float y) -> bool {
        return var.front().cell_rect_.GetTop() < y;
      });
  auto index = static_cast<int>(iter - table->cells_.begin());
  return index == 0 ? 0 : index - 1;
}

int MarkdownSelection::FindTableColumnIndex(MarkdownTableRegion* table,
                                            float x) {
  auto iter = std::lower_bound(
      table->cells_.front().begin(), table->cells_.front().end(), x,
      [](const MarkdownTableRegionCell& var, float x) -> bool {
        return var.cell_rect_.GetLeft() < x;
      });
  auto index = static_cast<int>(iter - table->cells_.front().begin());
  return index == 0 ? 0 : index - 1;
}

std::vector<RectF> MarkdownSelection::GetSelectionRectByCharPos(
    const MarkdownPage* page, int32_t char_pos_start, int32_t char_pos_end,
    RectType type, RectCoordinate coordinate) {
  std::vector<RectF> rect_vec;
  for (auto& region : page->regions_) {
    if (static_cast<int32_t>(region->GetCharEnd()) < char_pos_start) {
      continue;
    } else if (static_cast<int32_t>(region->GetCharStart()) >= char_pos_end) {
      break;
    } else {
      GetPageRegionSelectionRectByCharPos(
          region, char_pos_start, char_pos_end, &rect_vec,
          PointF{region->rect_.GetLeft(), region->rect_.GetTop()}, type,
          coordinate);
    }
  }
  return rect_vec;
}

RectF MarkdownSelection::GetSelectionClosedRectByCharPos(
    const MarkdownPage* page, int32_t char_pos_start, int32_t char_pos_end,
    RectType type, RectCoordinate coordinate) {
  std::vector<RectF> rect_vec = GetSelectionRectByCharPos(
      page, char_pos_start, char_pos_end, type, coordinate);
  RectF ret;
  if (rect_vec.empty()) {
    return ret;
  }
  ret = rect_vec[0];
  for (size_t i = 1; i < rect_vec.size(); i++) {
    ret.SetLeft(std::min(ret.GetLeft(), rect_vec[i].GetLeft()));
    ret.SetTop(std::min(ret.GetTop(), rect_vec[i].GetTop()));
    ret.SetRight(std::max(ret.GetRight(), rect_vec[i].GetRight()));
    ret.SetBottom(std::max(ret.GetBottom(), rect_vec[i].GetBottom()));
  }

  return ret;
}

int MarkdownSelection::GetLineCount(const MarkdownPage* page) {
  return page ? page->GetLineCount() : 0;
}

namespace {
// Each paragraph line or table row contributes one end offset in document order.
class RegionLines {
 public:
  explicit RegionLines(const MarkdownPageRegion& region) {
    if (!region.element_)
      return;
    start_ = region.element_->GetCharStart();
    if (region.element_->GetType() == MarkdownElementType::kParagraph) {
      paragraph_ =
          static_cast<const MarkdownPageParagraphRegion&>(region).region_.get();
      if (paragraph_)
        count_ = paragraph_->GetLineCount();
    } else if (region.element_->GetType() == MarkdownElementType::kTable) {
      const auto& table = static_cast<const MarkdownPageTableRegion&>(region);
      row_ends_ = &table.visible_row_ends_;
      count_ = static_cast<int>(row_ends_->size());
    }
  }

  int Count() const { return count_; }
  bool Reaches(int char_index) const {
    return count_ > 0 && char_index <= End(count_ - 1);
  }
  int End(int line) const {
    return row_ends_ ? (*row_ends_)[line]
                     : start_ + paragraph_->GetLine(line)->GetEndCharPos();
  }

 private:
  const tttext::LayoutRegion* paragraph_{nullptr};
  const std::vector<int32_t>* row_ends_{nullptr};
  int start_{0};
  int count_{0};
};

int LastLineEnd(const MarkdownPageRegion& region) {
  const RegionLines lines(region);
  return lines.Count() ? lines.End(lines.Count() - 1) : region.GetCharEnd();
}
}  // namespace

int MarkdownSelection::GetPageCharCount(const MarkdownPage* page) {
  if (page->regions_.empty())
    return 0;
  const auto& last = *page->regions_.back();
  return last.element_->GetType() == MarkdownElementType::kParagraph
             ? LastLineEnd(last)
             : last.GetCharEnd();
}

std::vector<int32_t> MarkdownSelection::GetLineEndCharIndices(
    const MarkdownPage* page) {
  std::vector<int32_t> ends;
  if (!page)
    return ends;
  ends.reserve(page->GetLineCount());
  for (const auto& region : page->regions_) {
    const RegionLines lines(*region);
    for (int i = 0; i < lines.Count(); ++i)
      ends.push_back(lines.End(i));
  }
  return ends;
}

int MarkdownSelection::GetCharIndexByLineIndex(const MarkdownPage* page,
                                               int32_t line_index) {
  if (!page || page->regions_.empty() || line_index < 0)
    return 0;
  if (line_index < page->GetLineCount()) {
    for (const auto& region : page->regions_) {
      const RegionLines lines(*region);
      if (line_index < lines.Count())
        return lines.End(line_index);
      line_index -= lines.Count();
    }
  }
  return LastLineEnd(*page->regions_.back());
}

int MarkdownSelection::GetLineIndexByCharIndex(const MarkdownPage* page,
                                               int32_t char_index) {
  if (!page || page->regions_.empty() || char_index < 0)
    return 0;
  if (char_index < LastLineEnd(*page->regions_.back())) {
    int first_line = 0;
    for (const auto& region : page->regions_) {
      const RegionLines lines(*region);
      if (lines.Reaches(char_index)) {
        for (int i = 0; i < lines.Count(); ++i) {
          if (char_index <= lines.End(i))
            return first_line + i;
        }
      }
      first_line += lines.Count();
    }
  }
  return page->GetLineCount();
}

void MarkdownSelection::GetPageRegionSelectionRectByCharPos(
    serval::markdown::MarkdownPageRegion* region, int32_t char_pos_start,
    int32_t char_pos_end, std::vector<RectF>* rect_ptr, PointF offset,
    RectType type, RectCoordinate coordinate) {
  auto clip_rect = RectF::MakeLTRB(
      -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
      std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
  if (const auto& marker = region->list_marker_;
      marker && marker->element_->GetCharCount() &&
      char_pos_start < static_cast<int32_t>(marker->GetCharEnd())) {
    PointF marker_offset{marker->rect_.GetLeft(), marker->rect_.GetTop()};
    if (coordinate == RectCoordinate::kRelative)
      marker_offset -= offset;
    GetPageRegionSelectionRectByCharPos(marker, char_pos_start, char_pos_end,
                                        rect_ptr, marker_offset, type,
                                        RectCoordinate::kAbsolute);
  }
  const int32_t start = region->element_->GetCharStart();
  if (char_pos_end <= start)
    return;
  char_pos_start -= start;
  char_pos_end -= start;
  if (region->scroll_x_) {
    offset.x_ += region->scroll_x_offset_;
    if (type == RectType::kSelection) {
      clip_rect = region->scroll_x_view_rect_;
    }
  }
  if (region->element_->GetType() == MarkdownElementType::kParagraph) {
    GetLayoutRegionSelectionRectByCharPos(
        reinterpret_cast<MarkdownPageParagraphRegion*>(region)->region_.get(),
        char_pos_start, char_pos_end, rect_ptr, offset, type, coordinate,
        clip_rect);
  } else if (region->element_->GetType() == MarkdownElementType::kTable) {
    auto table = reinterpret_cast<MarkdownPageTableRegion*>(region);
    GetTableSelectionRectByCharPos(
        reinterpret_cast<MarkdownTableElement*>(table->element_.get())
            ->GetTable(),
        table->table_.get(), char_pos_start, char_pos_end, rect_ptr, offset,
        type, coordinate, clip_rect);
  }
}

void MarkdownSelection::GetLayoutRegionSelectionRectByCharPos(
    tttext::LayoutRegion* region, int32_t char_pos_start, int32_t char_pos_end,
    std::vector<RectF>* rect_ptr, PointF offset, RectType type,
    RectCoordinate coordinate, RectF clip_rect) {
  if (region == nullptr || region->IsEmpty())
    return;
  auto& rect_vec = *rect_ptr;
  if (coordinate == RectCoordinate::kRelative) {
    clip_rect = RectF::MakeLTWH(clip_rect.GetLeft() - offset.x_,
                                clip_rect.GetTop() - offset.y_,
                                clip_rect.GetWidth(), clip_rect.GetHeight());
    offset = {0, 0};
  }
  for (uint32_t i = 0; i < region->GetLineCount(); i++) {
    auto* line = region->GetLine(i);
    if (static_cast<int32_t>(line->GetStartCharPos()) >= char_pos_end) {
      break;
    } else if (static_cast<int32_t>(line->GetEndCharPos()) <= char_pos_start) {
      continue;
    } else {
      float rect[4]{0, 0, 0, 0};
      auto& [left, top, width, height] = rect;
      int32_t char_start =
          std::max(char_pos_start, (int32_t)line->GetStartCharPos());
      int32_t char_end = std::min(char_pos_end, (int32_t)line->GetEndCharPos());
      line->GetBoundingRectByCharRange(rect, char_start, char_end);
      if (width > 0 && height > 0) {
        if (type == RectType::kSelection || type == RectType::kLineBounding) {
          rect_vec.emplace_back(ClipRect(
              RectF::MakeLTRB(left + offset.x_, line->GetLineTop() + offset.y_,
                              left + width + offset.x_,
                              line->GetLineBottom() + offset.y_),
              clip_rect));
        } else if (type == RectType::kCharBounding) {
          rect_vec.emplace_back(ClipRect(
              RectF::MakeLTWH(left + offset.x_, top + offset.y_, width, height),
              clip_rect));
        }
      }
    }
  }
}

void MarkdownSelection::GetTableSelectionRectByCharPos(
    serval::markdown::MarkdownTable* content,
    serval::markdown::MarkdownTableRegion* table, int32_t char_pos_start,
    int32_t char_pos_end, std::vector<RectF>* rect_ptr, PointF offset,
    RectType type, RectCoordinate coordinate, RectF clip_rect) {
  for (int row = 0; row < table->GetRowCount(); row++) {
    for (int col = 0; col < table->GetColumnCount(); col++) {
      auto& cell = content->GetCell(row, col);
      auto& region_cell = table->GetCell(row, col);
      if (cell.element_) {
        if (static_cast<int32_t>(cell.char_start_) >= char_pos_end) {
          break;
        } else if (static_cast<int32_t>(cell.char_start_ + cell.char_count_) <
                   char_pos_start) {
          continue;
        } else {
          GetLayoutRegionSelectionRectByCharPos(
              region_cell.region_.get(), char_pos_start - cell.char_start_,
              char_pos_end - cell.char_start_, rect_ptr,
              offset +
                  PointF{region_cell.cell_rect_.GetLeft(),
                         region_cell.cell_rect_.GetTop()} +
                  region_cell.region_offset_,
              type, coordinate, clip_rect);
        }
      }
    }
  }
}

std::string MarkdownSelection::GetContentByCharPos(
    const serval::markdown::MarkdownPage* page, int32_t char_pos_start,
    int32_t char_pos_end) {
  std::string content;
  for (auto& region : page->regions_) {
    if (static_cast<int32_t>(region->GetCharEnd()) < char_pos_start) {
      continue;
    } else if (static_cast<int32_t>(region->GetCharStart()) >= char_pos_end) {
      break;
    } else {
      if (const auto& marker = region->list_marker_) {
        const int start = marker->element_->GetCharStart();
        const int from = std::max(0, char_pos_start - start);
        const int to =
            std::min(static_cast<int>(marker->element_->GetCharCount()),
                     char_pos_end - start);
        if (from < to)
          marker->element_->AppendParagraphText(
              *marker->region_->GetLine(0)->GetParagraph(), 0, from, to,
              content);
      }
      GetPageRegionContentByCharPos(
          region, char_pos_start - region->element_->GetCharStart(),
          char_pos_end - region->element_->GetCharStart(), &content);
    }
  }
  return content;
}

void MarkdownSelection::GetPageRegionContentByCharPos(
    serval::markdown::MarkdownPageRegion* region, int32_t char_pos_start,
    int32_t char_pos_end, std::string* content) {
  if (region->element_->GetType() == MarkdownElementType::kParagraph) {
    GetLayoutRegionContentByCharPos(
        reinterpret_cast<MarkdownPageParagraphRegion*>(region)->region_.get(),
        char_pos_start, char_pos_end, content, *region->element_, 0, false);
  } else if (region->element_->GetType() == MarkdownElementType::kTable) {
    auto table = reinterpret_cast<MarkdownPageTableRegion*>(region);
    GetTableContentByCharPos(
        static_cast<const MarkdownTableElement&>(*table->element_),
        table->table_.get(), char_pos_start, char_pos_end, content);
  }
}

void MarkdownSelection::GetLayoutRegionContentByCharPos(
    tttext::LayoutRegion* region, int32_t char_pos_start, int32_t char_pos_end,
    std::string* content, const MarkdownElement& element,
    int32_t offset_in_element, bool need_add_space) {
  if (region != nullptr && !region->IsEmpty()) {
    auto& para = *(region->GetLine(0)->GetParagraph());
    auto last_char_index =
        region->GetLine(region->GetLineCount() - 1)->GetEndCharPos();
    char_pos_start = std::max(0, char_pos_start);
    char_pos_end =
        std::min(char_pos_end, static_cast<int32_t>(last_char_index));
    if (char_pos_start < char_pos_end) {
      element.AppendParagraphText(para, offset_in_element, char_pos_start,
                                  char_pos_end, *content);
    }

    if (char_pos_end >= static_cast<int32_t>(para.GetCharCount())) {
      content->append(need_add_space ? " " : "\n");
    }
  }
}

void MarkdownSelection::GetTableContentByCharPos(
    const MarkdownTableElement& element, MarkdownTableRegion* region,
    int32_t char_pos_start, int32_t char_pos_end, std::string* content) {
  auto* table = element.GetTable();
  for (int row = 0; row < table->GetRowCount(); row++) {
    for (int col = 0; col < table->GetColumnCount(); col++) {
      auto& cell = table->GetCell(row, col);
      auto& region_cell = region->GetCell(row, col);
      if (region_cell.region_ != nullptr) {
        if (static_cast<int32_t>(cell.char_start_) >= char_pos_end) {
          break;
        } else if (static_cast<int32_t>(cell.char_start_ + cell.char_count_) <
                   char_pos_start) {
          continue;
        } else {
          GetLayoutRegionContentByCharPos(
              region_cell.region_.get(), char_pos_start - cell.char_start_,
              char_pos_end - cell.char_start_, content, *cell.element_, 0,
              col + 1 != table->GetColumnCount());
        }
      }
    }
  }
}

std::vector<MarkdownSelectionRegion>
MarkdownSelection::GetSelectionRegionsByCharRange(
    const serval::markdown::MarkdownPage* page, int32_t char_pos_start,
    int32_t char_pos_end) {
  auto iter_begin = std::lower_bound(
      page->regions_.begin(), page->regions_.end(), char_pos_start,
      [](const MarkdownPageRegion* region_l, int32_t char_pos) -> bool {
        return static_cast<int32_t>(region_l->element_->GetCharStart() +
                                    region_l->element_->GetCharCount()) <
               char_pos;
      });
  if (iter_begin == page->regions_.end()) {
    return {};
  }
  std::vector<MarkdownSelectionRegion> selection_regions;
  for (; iter_begin != page->regions_.end(); iter_begin++) {
    auto& page_region = *iter_begin;
    if (static_cast<int32_t>(page_region->GetCharStart()) >= char_pos_end) {
      break;
    }
    float x_offset = 0;
    if (page_region->scroll_x_) {
      x_offset = page_region->scroll_x_offset_;
    }
    if (page_region->element_->GetType() == MarkdownElementType::kParagraph) {
      if (const auto& marker = page_region->list_marker_;
          marker && marker->element_->GetCharCount()) {
        const int start = static_cast<int>(marker->element_->GetCharStart());
        const int count = static_cast<int>(marker->element_->GetCharCount());
        if (char_pos_start < start + count) {
          selection_regions.push_back(
              {marker->region_.get(),
               start,
               count,
               {marker->rect_.GetLeft(), marker->rect_.GetTop()}});
        }
        if (char_pos_end <= start + count)
          continue;
      }
      MarkdownSelectionRegion region;
      region.region_ =
          reinterpret_cast<MarkdownPageParagraphRegion*>(page_region)
              ->region_.get();
      region.char_pos_offset_ = page_region->element_->GetCharStart();
      region.char_count_ = page_region->element_->GetCharCount();
      region.offset_ = PointF{page_region->rect_.GetLeft() + x_offset,
                              page_region->rect_.GetTop()};
      selection_regions.emplace_back(std::move(region));
    } else if (page_region->element_->GetType() ==
               MarkdownElementType::kTable) {
      auto* table =
          reinterpret_cast<MarkdownPageTableRegion*>(page_region)->table_.get();
      auto* content =
          reinterpret_cast<MarkdownTableElement*>(page_region->element_.get())
              ->GetTable();
      auto table_char_start = page_region->element_->GetCharStart();
      int32_t pos_start_in_table = char_pos_start - table_char_start;
      int32_t pos_end_in_table = char_pos_end - table_char_start;
      for (int row = 0; row < table->GetRowCount(); row++) {
        for (int col = 0; col < table->GetColumnCount(); col++) {
          auto& cell = content->GetCell(row, col);
          auto& region_cell = table->GetCell(row, col);
          if (region_cell.region_ != nullptr) {
            if (static_cast<int32_t>(cell.char_start_) >= pos_end_in_table) {
              break;
            } else if (static_cast<int32_t>(cell.char_start_ +
                                            cell.char_count_) <=
                       pos_start_in_table) {
              continue;
            } else {
              MarkdownSelectionRegion region;
              region.region_ = region_cell.region_.get();
              region.char_pos_offset_ = cell.char_start_ + table_char_start;
              region.char_count_ = cell.char_count_;
              region.offset_ = PointF{region_cell.cell_rect_.GetLeft(),
                                      region_cell.cell_rect_.GetTop()} +
                               region_cell.region_offset_ +
                               PointF{page_region->rect_.GetLeft() + x_offset,
                                      page_region->rect_.GetTop()};
              region.row_bottom_ =
                  page_region->rect_.GetTop() +
                  table->GetCell(row, col).cell_rect_.GetBottom();
              selection_regions.emplace_back(std::move(region));
            }
          }
        }
      }
    }
  }
  return selection_regions;
}

Range MarkdownSelection::GetSentenceOfChar(tttext::Paragraph* paragraph,
                                           int32_t char_pos) {
  const int32_t char_count = paragraph->GetCharCount();
  if (char_count <= 0) {
    return {0, 0};
  }
  if (char_pos >= char_count) {
    char_pos = char_count - 1;
  }
  auto content_string =
      paragraph->GetContentString(0, paragraph->GetCharCount());
  auto byte_pos_start =
      UTF8IndexToCIndex(content_string.data(), content_string.length(),
                        static_cast<size_t>(char_pos));
  size_t sentence_start = std::string::npos, sentence_end = std::string::npos,
         sentence_end_length = 0;
  for (auto& patten : SentenceEndPattens()) {
    // match before
    auto sentence_before_end = content_string.rfind(patten, byte_pos_start);
    if (sentence_before_end != std::string::npos) {
      if (sentence_before_end + patten.length() >= byte_pos_start) {
        // current patten range contains char pos, matched current sentence end
        sentence_end = sentence_before_end;
        sentence_end_length = patten.length();
      } else {
        // sentence before matched
        sentence_start = sentence_before_end + patten.length();
      }
      break;
    }
  }
  if (sentence_start == std::string::npos &&
      sentence_end == std::string::npos) {
    // no patten matched before char pos, sentence starts at pos 0
    sentence_start = 0;
  }
  if (sentence_start == std::string::npos) {
    if (sentence_end == 0) {
      sentence_start = 0;
    } else {
      for (auto& patten : SentenceEndPattens()) {
        // match before
        auto sentence_before_end =
            content_string.rfind(patten, sentence_end - 1);
        if (sentence_before_end != std::string::npos) {
          // sentence before matched
          sentence_start = sentence_before_end + patten.length();
          break;
        }
      }
    }
    if (sentence_start == std::string::npos) {
      // no patten matched before sentence end
      sentence_start = 0;
    }
  } else {
    for (auto& patten : SentenceEndPattens()) {
      // match after
      auto current_sentence_end = content_string.find(patten, byte_pos_start);
      if (current_sentence_end != std::string::npos) {
        // sentence end matched
        sentence_end = current_sentence_end;
        sentence_end_length = patten.length();
        break;
      }
    }
    if (sentence_end == std::string::npos) {
      // no sentence end matched
      sentence_end = content_string.length();
      sentence_end_length = 0;
    }
  }
  return {.start_ = static_cast<int32_t>(CIndexToUTF8Index(
              content_string.data(), content_string.length(), sentence_start)),
          .end_ = static_cast<int32_t>(
              CIndexToUTF8Index(content_string.data(), content_string.length(),
                                sentence_end + sentence_end_length))};
}

}  // namespace serval::markdown
