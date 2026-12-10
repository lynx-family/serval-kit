// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/draw/markdown_typewriter_drawer.h"

#include "markdown/element/markdown_run_delegates.h"
#include "markdown/layout/markdown_selection.h"
namespace serval::markdown {

PointF MarkdownCharTypewriterDrawer::CalculateCursorPosition(
    const MarkdownLineMetrics* cursor_line,
    serval::markdown::PointF cursor_position, PointF region_offset,
    const MarkdownDrawable* cursor, float page_width,
    MarkdownVerticalAlign align) {
  auto cursor_width = cursor->GetAdvance();
  auto cursor_ascent = -cursor->GetAscent();
  auto cursor_descent = cursor->GetDescent();
  if (cursor_line != nullptr) {
    if (cursor_width + cursor_position.x_ + region_offset.x_ > page_width) {
      // cursor need move to next line
      cursor_position.x_ = 0;
      cursor_position.y_ = cursor_line->bottom + cursor_ascent;
    } else {
      // apply vertical align
      switch (align) {
        case MarkdownVerticalAlign::kTop:
          cursor_position.y_ = cursor_line->top + cursor_ascent;
          break;
        case MarkdownVerticalAlign::kBottom:
          cursor_position.y_ = cursor_line->bottom - cursor_descent;
          break;
        case MarkdownVerticalAlign::kCenter:
          cursor_position.y_ = (cursor_line->top + cursor_line->bottom -
                                cursor_descent + cursor_ascent) /
                               2;
          break;
        case MarkdownVerticalAlign::kBaseline:
        default:
          cursor_position.y_ = cursor_line->baseline;
          break;
      }
    }
  }
  cursor_position.y_ -= cursor_ascent;
  return cursor_position;
}

std::unique_ptr<MarkdownDrawable> MarkdownCharTypewriterDrawer::CreateEllipsis(
    float text_size, uint32_t color) {
  auto paragraph = std::make_unique<MarkdownTextParagraph>();
  auto style = NewMarkdownTextStyle();
  textra_style_set_text_size(style.get(), text_size);
  textra_style_set_foreground_color(style.get(), color);
  paragraph->AppendText(style.get(), "…");
  return std::make_unique<MarkdownTextDelegate>(context_, std::move(paragraph),
                                                -1, -1);
}

MarkdownCharTypewriterDrawer::MarkdownCharTypewriterDrawer(
    MarkdownContext* context, MarkdownCanvas* canvas, int32_t max_char_count,
    MarkdownResourceLoader* loader, const MarkdownTypewriterCursorStyle& style,
    bool draw_cursor_if_complete, MarkdownDrawable* custom_typewriter_cursor)
    : MarkdownDrawer(canvas, context),
      style_(&style),
      max_char_count_(max_char_count),
      draw_cursor_if_complete_(draw_cursor_if_complete),
      custom_typewriter_cursor_(custom_typewriter_cursor) {}

void MarkdownCharTypewriterDrawer::DrawPage(const MarkdownPage& page) {
  page_ = &page;
  MarkdownDrawer::DrawPage(page);
  DrawTypewriterCursor();
}

void MarkdownCharTypewriterDrawer::DrawTypewriterCursor() {
  cursor_position_ = CalculateCursorPosition(page_);
  bool typewriter_complete =
      max_char_count_ >= MarkdownSelection::GetPageCharCount(page_);
  if (typewriter_cursor_ != nullptr &&
      (!typewriter_complete || draw_cursor_if_complete_)) {
    canvas_->Save();
    typewriter_cursor_->Draw(canvas_, cursor_position_.x_, cursor_position_.y_);
    canvas_->Restore();
  }
}

void MarkdownCharTypewriterDrawer::DrawTextRegion(MarkdownTextRegion* page) {
  if (page == nullptr || terminated_)
    return;
  for (uint32_t i = 0; i < page->LineCount(); i++) {
    const auto line = page->Line(i);
    const auto char_count =
        std::min(max_char_count_ - draw_char_count_,
                 static_cast<int32_t>(line.end_char - line.start_char));
    const textra_text_range_t range{0, static_cast<uint32_t>(char_count)};
    canvas_->DrawLine(page->get(), i, &range);
    draw_char_count_ += char_count;
    if (draw_char_count_ == max_char_count_) {
      terminated_ = true;
      return;
    }
  }
}

void MarkdownCharTypewriterDrawer::DrawTable(const MarkdownTableRegion& table,
                                             const MarkdownElement& element,
                                             int32_t row_count) {
  row_count = GetVisibleTableRowCount(element);
  MarkdownDrawer::DrawTable(table, element, row_count);
}

void MarkdownCharTypewriterDrawer::DrawRegion(const MarkdownPage& page,
                                              uint32_t region_index) {
  if (region_index >= page.GetRegionCount())
    return;
  page_ = &page;
  const auto* region = page.GetRegion(region_index);
  const int32_t char_start = region->element_->GetCharStart();
  const int32_t char_end = char_start + region->element_->GetCharCount();
  if (char_start >= max_char_count_)
    return;
  draw_char_count_ = char_start;
  MarkdownDrawer::DrawRegion(page, region_index);
  if (char_end >= max_char_count_) {
    canvas_->Save();
    DrawTypewriterCursor();
    canvas_->Restore();
  }
}

PointF MarkdownCharTypewriterDrawer::CalculateCursorPosition(
    const MarkdownPage* page) {
  page_ = page;
  auto max_char_count = max_char_count_;
  if (page_ == nullptr || max_char_count_ <= 0) {
    max_draw_height_ = 0;
    return {0, 0};
  }
  auto page_char_count = MarkdownSelection::GetPageCharCount(page_);
  max_char_count = std::min(page_char_count, max_char_count) - 1;
  if (max_char_count < 0) {
    max_draw_height_ = 0;
    return {0, 0};
  }
  auto region_infos = MarkdownSelection::GetSelectionRegionsByCharRange(
      page, max_char_count, max_char_count + 1);
  if (region_infos.empty()) {
    return {0, 0};
  }
  auto& region_info = region_infos.back();
  auto* region = region_info.region_;
  if (region->LineCount() == 0) {
    max_draw_height_ = region_info.row_bottom_ >= 0 ? region_info.row_bottom_
                                                    : region_info.offset_.y_;
    return region_info.offset_;
  }
  auto char_index_in_region = max_char_count - region_info.char_pos_offset_;
  MarkdownLineMetrics line{};
  uint32_t line_index = 0;
  for (uint32_t i = 0; i < region->LineCount(); i++) {
    line = region->Line(i);
    line_index = i;
    if (static_cast<int32_t>(line.end_char) > char_index_in_region) {
      break;
    }
  }
  max_draw_height_ = region_info.row_bottom_ >= 0
                         ? region_info.row_bottom_
                         : region_info.offset_.y_ + line.bottom;
  textra_rect_t bounds{};
  const textra_text_range_t range{
      static_cast<uint32_t>(char_index_in_region),
      static_cast<uint32_t>(char_index_in_region + 1)};
  textra_text_line_get_bounds(region->get(), line_index, &range, TEXTRA_FALSE,
                              &bounds);
  const auto width = bounds.right - bounds.left;
  const auto height = bounds.bottom - bounds.top;
  const auto left = bounds.left;
  typewriter_cursor_ = LoadTypewriterCursor(
      (height > 0 ? height : (line.bottom - line.top)) / 1.2, 0xff000000u);
  auto cursor_x = left + width;
  auto cursor_y = line.baseline;
  auto cursor_position = CalculateCursorPosition(
      &line, {cursor_x, cursor_y}, region_info.offset_, typewriter_cursor_,
      page_->GetMaxWidth(),
      style_ != nullptr ? style_->typewriter_cursor_.vertical_align_
                        : MarkdownVerticalAlign::kBaseline);
  cursor_position += region_info.offset_;
  max_draw_height_ = std::max(
      max_draw_height_, cursor_position.y_ + typewriter_cursor_->GetDescent() -
                            typewriter_cursor_->GetAscent());
  return cursor_position;
}

int32_t MarkdownCharTypewriterDrawer::GetVisibleTableRowCount(
    const MarkdownElement& element) const {
  if (element.GetType() != MarkdownElementType::kTable) {
    return -1;
  }
  const auto* table_element =
      static_cast<const MarkdownTableElement*>(&element);
  const auto* table = table_element->GetTable();
  if (table == nullptr || table->Empty() || table->GetColumnCount() <= 0) {
    return 0;
  }
  const int32_t visible_char_count = max_char_count_ - element.GetCharStart();
  if (visible_char_count <= 0) {
    return 0;
  }
  int32_t row_count = 0;
  for (int row = 0; row < table->GetRowCount(); row++) {
    if (static_cast<int32_t>(table->GetCell(row, 0).char_start_) >=
        visible_char_count) {
      break;
    }
    row_count++;
  }
  return row_count;
}

MarkdownDrawable* MarkdownCharTypewriterDrawer::LoadTypewriterCursor(
    float size, uint32_t color) {
  if (custom_typewriter_cursor_ != nullptr) {
    return custom_typewriter_cursor_;
  }

  if (!style_->typewriter_cursor_.custom_cursor_.empty()) {
    default_typewriter_cursor_ =
        std::make_unique<MarkdownEmptySpaceDelegate>(0);
    return default_typewriter_cursor_.get();
  }
  default_typewriter_cursor_ = CreateEllipsis(size, color);
  default_typewriter_cursor_->Measure(
      {.width_ = page_->GetMaxWidth(),
       .width_mode_ = TEXTRA_LAYOUT_MODE_AT_MOST});
  return default_typewriter_cursor_.get();
}

int32_t MarkdownCharTypewriterDrawer::GetAttachmentMaxCharCount(
    const MarkdownPage&) const {
  return max_char_count_;
}

}  // namespace serval::markdown
