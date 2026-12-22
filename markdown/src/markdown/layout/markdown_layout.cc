// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout.h"

#include <algorithm>
#include <memory>

#include "markdown/element/markdown_context.h"
#include "markdown/element/markdown_run_delegates.h"
#include "markdown/element/markdown_table.h"
#include "markdown/layout/markdown_selection.h"
#include "markdown/parser/embed/markdown_parser_embed.h"
#include "markdown/utils/markdown_platform.h"
namespace serval::markdown {
MarkdownLayout::MarkdownLayout(MarkdownDocument* document)
    : document_(document),
      context_(document == nullptr ? nullptr : document->GetContextPtr()) {
  serval::text::CreateHandle(text_context_, textra_text_context_create);
}
std::pair<float, float> MarkdownLayout::Layout(float width, float height,
                                               int text_max_lines) {
  if (document_ == nullptr)
    return {0, 0};
  width = std::min(width, MaxLayoutSize);
  height = std::min(height, MaxLayoutSize);
  current_layout_bottom_ = paddings_.bottom_;
  max_width_ = width;
  max_height_ = height - paddings_.top_ - paddings_.bottom_;
  page_ = std::make_shared<MarkdownPage>();
  page_->max_width_ = width;
  page_->max_height_ = height;
  for (auto& para : document_->para_vec_) {
    if (page_->FullFilled() ||
        (text_max_lines > 0 && text_max_lines <= page_->GetLineCount())) {
      break;
    }
    Layout(para,
           text_max_lines > 0 ? (text_max_lines - page_->GetLineCount()) : -1,
           &para == &(document_->para_vec_.back()));
  }
  page_->layout_height_ =
      std::min(page_->layout_height_ + paddings_.bottom_, MaxLayoutSize);
  if (page_->FullFilled() && document_->event_ != nullptr &&
      !page_->regions_.empty()) {
    document_->event_->OnTextOverflow(
        page_->regions_.back()->element_->GetTextOverflow());
  }
  page_->SetElements(document_->para_vec_);
  auto& attachments = document_->border_attachments_;
  page_->SetBorderAttachments(std::move(attachments));
  if (document_->loader_ != nullptr &&
      !document_->GetStyle()
           .typewriter_cursor_.typewriter_cursor_.custom_cursor_.empty()) {
    auto custom_typewriter_cursor = document_->loader_->LoadInlineView(
        document_->style_.typewriter_cursor_.typewriter_cursor_.custom_cursor_
            .c_str(),
        width, height);
    if (custom_typewriter_cursor != nullptr) {
      custom_typewriter_cursor->Measure(
          {.width_ = width, .width_mode_ = TEXTRA_LAYOUT_MODE_AT_MOST});
      page_->SetCustomTypewriterCursor(std::move(custom_typewriter_cursor));
    }
  }

  for (auto quote_range : document_->quote_range_) {
    if (quote_range.start_ < 0 ||
        quote_range.start_ >= static_cast<int>(page_->regions_.size()))
      continue;
    auto& start_para = page_->regions_[quote_range.start_];
    float top = 0;
    if (start_para->border_ == nullptr) {
      top = start_para->rect_.GetTop();
    } else {
      top = start_para->border_->rect_.GetTop();
    }
    if (quote_range.end_ < 1 ||
        quote_range.end_ > static_cast<int>(page_->regions_.size()))
      continue;
    auto& end_para = page_->regions_[quote_range.end_ - 1];
    float bottom = 0;
    if (end_para->border_ == nullptr) {
      bottom = end_para->rect_.GetBottom();
    } else {
      bottom = end_para->border_->rect_.GetBottom();
    }
    auto border_left = document_->style_.quote_.block_.margin_left_ +
                       document_->style_.quote_.border_.border_width_ / 2;
    auto border_right = max_width_ -
                        document_->style_.quote_.block_.margin_right_ -
                        document_->style_.quote_.border_.border_width_ / 2;
    auto border = std::make_unique<MarkdownQuoteBorder>();
    border->rect_ =
        RectF(border_left, top, border_right - border_left, bottom - top);
    border->line_style_ = document_->style_.quote_border_line_;
    page_->quote_borders_.emplace_back(std::move(border));
  }
  if (!document_->inherited_scroll_state_.empty()) {
    page_->ApplyScrollState(document_->inherited_scroll_state_);
    document_->inherited_scroll_state_.clear();
  }
  document_->SetPage(page_);
  return std::make_pair(page_->GetLayoutWidth(), page_->GetLayoutHeight());
}

void MarkdownLayout::Layout(
    const std::shared_ptr<MarkdownElement>& paragraph_ptr, int max_lines,
    bool last) {
  auto& paragraph = *paragraph_ptr;
  MarkdownBorder border = paragraph.GetBorderType();
  if (paragraph.GetBorderStyle().border_type_ == MarkdownBorderType::kNone) {
    border = MarkdownBorder::kNone;
  }
  float region_left = paddings_.left_ + paragraph.GetBlockStyle().margin_left_ +
                      paragraph.GetBlockStyle().padding_left_;
  float region_width = max_width_ - paragraph.GetBlockStyle().margin_left_ -
                       paragraph.GetBlockStyle().margin_right_ -
                       paragraph.GetBlockStyle().padding_left_ -
                       paragraph.GetBlockStyle().padding_right_ -
                       paddings_.left_ - paddings_.right_;
  float region_top =
      current_layout_bottom_ +
      std::max(current_margin_bottom_, paragraph.GetBlockStyle().margin_top_) +
      paragraph.GetBlockStyle().padding_top_;
  float region_max_height =
      max_height_ - region_top - paragraph.GetBlockStyle().padding_bottom_;
  float border_width = paragraph.GetBorderStyle().border_width_;
  float border_right_width = 0, border_bottom_width = 0, border_top_width = 0;
  if (border == MarkdownBorder::kLeft) {
    region_width -= border_width;
    region_left += border_width;
  } else if (border == MarkdownBorder::kRect) {
    region_width -= border_width * 2;
    region_left += border_width;
    region_top += border_width;
    region_max_height -= border_width * 2;
    border_right_width = border_width;
    border_bottom_width = border_width;
    border_top_width = border_width;
  } else if (border == MarkdownBorder::kTop) {
    region_top += border_width;
    region_max_height -= border_width;
    border_top_width = border_width;
  }
  if (paragraph.GetBlockStyle().max_width_ > 0) {
    region_width = std::min(region_width, paragraph.GetBlockStyle().max_width_);
  }
  auto page_region =
      LayoutElement(paragraph, max_lines, region_width, region_max_height,
                    region_left, region_top, last);
  if (page_region == nullptr) {
    if (page_->full_filled_ && !page_->regions_.empty()) {
      auto& region = page_->regions_.back();
      if (region->element_->GetTextOverflow() ==
          MarkdownTextOverflow::kEllipsis) {
        ForceAppendEllipsis(region.get());
        page_->layout_width_ = std::min(
            max_width_, std::max(page_->layout_width_,
                                 (region->border_ == nullptr
                                      ? region->rect_.GetRight()
                                      : region->border_->rect_.GetRight()) +
                                     paragraph.GetBlockStyle().margin_right_));
      }
    }
  } else {
    auto region_right = page_region->rect_.GetRight();
    auto region_bottom = page_region->rect_.GetBottom();

    float view_left = paragraph.GetBlockStyle().margin_left_;
    float view_right = max_width_ - paragraph.GetBlockStyle().margin_right_;
    float view_top = current_layout_bottom_;

    if (border != MarkdownBorder::kNone) {
      float border_left = paragraph.GetBlockStyle().margin_left_;
      float border_right = view_right;
      if (paragraph_ptr->ScrollX()) {
        float content_right = region_right +
                              paragraph.GetBlockStyle().padding_right_ +
                              border_right_width;
        border_right = std::max(content_right, view_right);
      }
      float border_top = region_top - paragraph.GetBlockStyle().padding_top_ -
                         border_top_width;
      float border_bottom = region_bottom +
                            paragraph.GetBlockStyle().padding_bottom_ +
                            border_bottom_width;
      page_region->border_ = std::make_unique<MarkdownPageRegionBorder>();
      page_region->border_->rect_ =
          RectF::MakeLTRB(border_left, border_top, border_right, border_bottom);
      page_region->border_->border_style_ = paragraph.GetBorderStyle();
      page_region->border_->border_ = border;
      region_right = border_right;
    }

    current_layout_bottom_ = region_bottom;
    if (!page_->full_filled_ ||
        paragraph.GetTextOverflow() != MarkdownTextOverflow::kClip) {
      current_layout_bottom_ +=
          paragraph.GetBlockStyle().padding_bottom_ + border_bottom_width;
    }
    current_margin_bottom_ = paragraph.GetBlockStyle().margin_bottom_;
    page_->layout_height_ = std::min(
        max_height_, std::max(page_->layout_height_, current_layout_bottom_));
    if (paragraph_ptr->ScrollX() && region_right > view_right) {
      page_region->scroll_x_ = true;
      page_region->scroll_x_offset_ = 0;
      page_region->scroll_x_view_rect_ = RectF::MakeLTRB(
          view_left, view_top, view_right, current_layout_bottom_);
      page_->layout_width_ = max_width_;
    } else {
      page_->layout_width_ = std::min(
          max_width_,
          std::max(page_->layout_width_,
                   region_right + paragraph.GetBlockStyle().margin_right_) +
              paddings_.right_);
    }
    current_layout_bottom_ += paragraph.GetSpaceAfter();
    page_region->element_ = paragraph_ptr;
    page_->regions_.emplace_back(std::move(page_region));
  }
}

std::unique_ptr<MarkdownPageRegion> MarkdownLayout::LayoutElement(
    MarkdownElement& paragraph, int max_lines, float region_width,
    float region_max_height, float region_left, float region_top, bool last) {
  if (region_max_height <= 0 || max_lines == 0) {
    page_->full_filled_ = true;
    return nullptr;
  }
  // A horizontally scrolling region measures its text at its intrinsic width.
  // Use the available content width to size delegates before this first pass.
  const float delegate_width = std::max(0.f, region_width);
  if (paragraph.ScrollX()) {
    region_width = paragraph.GetBlockStyle().max_width_ > 0
                       ? paragraph.GetBlockStyle().max_width_
                       : MaxLayoutSize;
  }
  float region_bottom = 0;
  float region_right = 0;
  std::unique_ptr<MarkdownPageRegion> page_region = nullptr;
  if (paragraph.GetType() == MarkdownElementType::kParagraph) {
    auto* para_element = static_cast<MarkdownParagraphElement*>(&paragraph);
    document_->MeasureParagraphDelegates(*para_element, delegate_width,
                                         page_->GetMaxHeight());
    textra_horizontal_alignment_t horizontal_align =
        TEXTRA_HORIZONTAL_ALIGNMENT_LEFT;
    textra_paragraph_style_get_horizontal_alignment(
        para_element->GetParagraph()->style(), &horizontal_align);
    auto width_mode = (horizontal_align == TEXTRA_HORIZONTAL_ALIGNMENT_LEFT ||
                       horizontal_align == TEXTRA_HORIZONTAL_ALIGNMENT_START)
                          ? TEXTRA_LAYOUT_MODE_AT_MOST
                          : TEXTRA_LAYOUT_MODE_DEFINITE;
    auto region = LayoutParagraph(context_, para_element->GetParagraph(),
                                  region_width, width_mode, region_max_height,
                                  max_lines, paragraph.GetTextOverflow(),
                                  &page_->full_filled_, last);
    if (region != nullptr) {
      if (para_element->GetLastLineAlign() != MarkdownTextAlign::kUndefined) {
        const auto align = MarkdownParserEmbed::ConvertTextAlign(
            para_element->GetLastLineAlign());
        for (uint32_t i = 0; i < region->LineCount(); i++) {
          if (region->Line(i).last_line_in_paragraph)
            textra_text_line_set_horizontal_alignment(region->get(), i, align);
        }
      }
      region_bottom =
          region_top + MarkdownPlatform::GetMdLayoutRegionHeight(region.get());
      region_right =
          region_left + MarkdownPlatform::GetMdLayoutRegionWidth(region.get());
      page_->line_count_ += region->LineCount();
      if (max_lines > 0 &&
          (static_cast<int32_t>(region->LineCount()) > max_lines)) {
        page_->full_filled_ = true;
        if (paragraph.GetTextOverflow() == MarkdownTextOverflow::kClip) {
          region_bottom = region_top + region->Line(max_lines - 1).bottom;
        }
      }
      auto para_region = std::make_unique<MarkdownPageParagraphRegion>();
      para_region->region_ = std::move(region);
      page_region = std::move(para_region);
    }
  } else if (paragraph.GetType() == MarkdownElementType::kTable) {
    auto table_element =
        reinterpret_cast<const MarkdownTableElement*>(&paragraph);
    auto table = LayoutTable(
        context_, table_element->GetTable(), region_width, region_max_height,
        table_element->GetBlockStyle().min_width_, delegate_width, max_lines,
        paragraph.GetTextOverflow(), &page_->full_filled_);
    region_bottom = region_top + table->total_height_;
    region_right = region_left + table->total_width_;
    page_->line_count_ += table->GetRowCount();
    if (max_lines > 0 && table->GetRowCount() > max_lines) {
      page_->full_filled_ = true;
      region_bottom =
          region_top + table->GetCell(max_lines - 1, 0).cell_rect_.GetBottom();
    }
    auto table_region = std::make_unique<MarkdownPageTableRegion>();
    table_region->table_ = std::move(table);
    page_region = std::move(table_region);
  } else if (paragraph.GetType() == MarkdownElementType::kNone ||
             paragraph.GetType() == MarkdownElementType::kBlock) {
    page_region = std::make_unique<MarkdownPageRegion>();
    region_right = region_left + region_width;
    region_bottom = region_top;
  }
  if (page_region == nullptr) {
    return nullptr;
  }
  page_region->rect_ =
      RectF::MakeLTRB(region_left, region_top, region_right, region_bottom);
  return page_region;
}

std::unique_ptr<MarkdownTableRegion> MarkdownLayout::LayoutTable(
    MarkdownContext* context, serval::markdown::MarkdownTable* table,
    float width, float height, float min_width, float delegate_width,
    int max_lines, MarkdownTextOverflow overflow, bool* full_filled) {
  if (table->Empty()) {
    return nullptr;
  }
  int rows = table->GetRowCount(), columns = table->GetColumnCount();
  auto table_region = std::make_unique<MarkdownTableRegion>(rows, columns);
  float cell_max_width = table->cell_block_style_.max_width_;
  if (cell_max_width <= 0) {
    cell_max_width = MaxLayoutSize;
  }
  const float cell_width = std::min(delegate_width, cell_max_width);
  // pre-layout
  for (int row = 0; row < rows; row++) {
    for (int column = 0; column < columns; column++) {
      auto& cell = table->GetCell(row, column);
      if (cell.element_) {
        document_->MeasureParagraphDelegates(*cell.element_, cell_width,
                                             page_->GetMaxHeight());
      }
      table_region->SetCell(
          row, column,
          MarkdownTableRegionCell{
              LayoutParagraph(context, cell.GetParagraph(), width,
                              TEXTRA_LAYOUT_MODE_AT_MOST, MaxLayoutSize, -1,
                              overflow, nullptr, false),
              {},
              {}});
    }
  }

  // pre-calc column max width
  std::vector<float> column_max_width(table->GetColumnCount());
  for (int column = 0; column < columns; column++) {
    float max_width = 0;
    for (int row = 0; row < rows; row++) {
      auto& cell = table_region->GetCell(row, column);
      max_width = std::max(max_width, cell.GetRegionWidth());
    }
    column_max_width[column] = max_width;
  }
  auto column_max_width_copy = column_max_width;
  std::sort(column_max_width.begin(), column_max_width.end());

  // calc max region width
  uint32_t large_column_start_index = 0;
  auto& cell_block = table->cell_block_style_;
  float row_empty_space =
      (cell_block.padding_left_ + cell_block.padding_right_) * columns;
  float rest_width = width - row_empty_space;
  for (; large_column_start_index < column_max_width.size();
       large_column_start_index++) {
    if (column_max_width[large_column_start_index] >
        (rest_width / (column_max_width.size() - large_column_start_index))) {
      break;
    } else {
      rest_width -= column_max_width[large_column_start_index];
    }
  }
  float max_region_width = MaxLayoutSize;
  if (large_column_start_index < column_max_width.size()) {
    max_region_width =
        rest_width / (column_max_width.size() - large_column_start_index);
  }
  max_region_width = std::min(max_region_width, cell_max_width);

  // cal cell position and align region
  float total_width = 0;
  column_max_width.swap(column_max_width_copy);
  for (int column = 0; column < columns; column++) {
    column_max_width[column] =
        std::min(max_region_width, column_max_width[column]);
    total_width += column_max_width[column];
  }

  // apply min width
  min_width -= row_empty_space;
  min_width = std::min(min_width, width - row_empty_space);
  if (min_width > 0 && total_width < min_width) {
    const float extra = (min_width - total_width) / columns;
    for (int column = 0; column < columns; column++) {
      column_max_width[column] += extra;
    }
  }
  // re-layout regions which width larger than max region width
  for (int row = 0; row < rows; row++) {
    for (int column = 0; column < columns; column++) {
      float column_width = std::ceil(column_max_width[column]);
      auto& cell = table_region->GetCell(row, column);
      auto& content = table->GetCell(row, column);
      if (content.element_) {
        document_->MeasureParagraphDelegates(*content.element_, column_width,
                                             page_->GetMaxHeight());
      }
      cell.region_ =
          LayoutParagraph(context, content.GetParagraph(), column_width,
                          TEXTRA_LAYOUT_MODE_DEFINITE, MaxLayoutSize, -1,
                          overflow, nullptr, false);
    }
  }

  float row_y_offset = 0;
  float column_x_offset = 0;
  for (int row = 0; row < rows; row++) {
    float row_height = 0;
    for (int column = 0; column < columns; column++) {
      auto& cell = table_region->GetCell(row, column);
      row_height = std::max(row_height, cell.GetRegionHeight());
    }
    column_x_offset = 0;
    for (int column = 0; column < columns; column++) {
      float column_width = column_max_width[column];
      auto& cell = table_region->GetCell(row, column);
      auto& content = table->GetCell(row, column);
      cell.cell_rect_ = RectF::MakeLTWH(
          column_x_offset, row_y_offset,
          column_width + cell_block.padding_left_ + cell_block.padding_right_,
          row_height + cell_block.padding_top_ + cell_block.padding_bottom_);
      float x_offset = 0;
      if (content.alignment_ == TEXTRA_HORIZONTAL_ALIGNMENT_CENTER) {
        x_offset = (column_width - cell.GetRegionWidth()) / 2;
      } else if (content.alignment_ == TEXTRA_HORIZONTAL_ALIGNMENT_RIGHT) {
        x_offset = (column_width - cell.GetRegionWidth());
      }
      float y_offset = 0;
      if (content.vertical_alignment_ == MarkdownVerticalAlign::kCenter) {
        y_offset = (row_height - cell.GetRegionHeight()) / 2;
      } else if (content.vertical_alignment_ ==
                 MarkdownVerticalAlign::kBottom) {
        y_offset = (row_height - cell.GetRegionHeight());
      }
      cell.region_offset_ = cell.region_ == nullptr
                                ? PointF{}
                                : PointF{cell_block.padding_left_ + x_offset,
                                         cell_block.padding_top_ + y_offset};
      column_x_offset +=
          column_width + cell_block.padding_left_ + cell_block.padding_right_;
    }
    row_y_offset +=
        row_height + cell_block.padding_top_ + cell_block.padding_bottom_;
  }
  table_region->total_width_ =
      table_region->GetCell(0, columns - 1).cell_rect_.GetRight();
  table_region->total_height_ =
      table_region->GetCell(rows - 1, 0).cell_rect_.GetBottom();
  if (table_region->total_height_ > height && full_filled != nullptr) {
    *full_filled = true;
  }
  return table_region;
}

std::unique_ptr<MarkdownTextRegion> MarkdownLayout::LayoutParagraph(
    MarkdownContext* context, MarkdownTextParagraph* paragraph, float width,
    textra_layout_mode_t width_mode, float height, int max_lines,
    MarkdownTextOverflow overflow, bool* full_filled, bool last) {
  if (!context || !paragraph || paragraph->CharCount() == 0 || max_lines == 0)
    return nullptr;
  auto engine = context->GetTextLayout();
  if (!engine || paragraph->PrepareLayout() != TEXTRA_STATUS_OK) {
    if (full_filled)
      *full_filled = true;
    return nullptr;
  }
  textra_text_context_reset(text_context_.get());
  textra_text_context_set_feature(
      text_context_.get(), TEXTRA_FEATURE_HARMONY_SHAPER_FORCE_LOW_API,
      context && context->IsHarmonyShaperForceLowAPI());
  textra_text_context_set_feature(text_context_.get(),
                                  TEXTRA_FEATURE_LAST_LINE_CAN_OVERFLOW,
                                  overflow == MarkdownTextOverflow::kClip);
  auto region = std::make_unique<MarkdownTextRegion>();
  region->engine = std::move(engine);
  region->paragraph = paragraph;
  region->width = std::clamp(width, 0.f, MaxLayoutSize);
  region->height = std::clamp(height, 0.f, MaxLayoutSize);
  region->width_mode = width_mode;
  region->height_mode = TEXTRA_LAYOUT_MODE_AT_MOST;
  textra_layout_region_options_t options{};
  options.struct_size = sizeof(options);
  options.width = region->width;
  options.height = region->height;
  options.width_mode = region->width_mode;
  options.height_mode = region->height_mode;
  options.max_lines = max_lines > 0 ? max_lines : 0;
  auto status = serval::text::CreateHandle(
      region->handle, textra_layout_region_create, &options);
  textra_layout_flow_t flow = TEXTRA_LAYOUT_FLOW_NORMAL;
  if (status == TEXTRA_STATUS_OK)
    status = paragraph->Layout(region->engine, region->get(),
                               text_context_.get(), &flow);
  if (status != TEXTRA_STATUS_OK) {
    if (full_filled)
      *full_filled = true;
    return nullptr;
  }
  uint32_t configured_max_lines = 0;
  textra_paragraph_style_get_max_lines(paragraph->style(),
                                       &configured_max_lines);
  const auto line_count = region->LineCount();
  const bool break_page = flow == TEXTRA_LAYOUT_FLOW_BREAK_REGION;
  const bool para_full_layout =
      !break_page ||
      (line_count != 0 &&
       region->Line(line_count - 1).end_char >= paragraph->CharCount());
  if (break_page &&
      (configured_max_lines == 0 || line_count < configured_max_lines)) {
    if ((!para_full_layout || !last) && full_filled)
      *full_filled = true;
    if (!last && line_count > 0 && para_full_layout)
      textra_layout_region_apply_ellipsis(region->get(), line_count - 1);
  }
  if (line_count == 0 || (region->Height() > height &&
                          overflow == MarkdownTextOverflow::kEllipsis)) {
    if (full_filled)
      *full_filled = true;
    return nullptr;
  }
  return region;
}

std::pair<float, float> MarkdownLayout::MeasureParagraph(
    MarkdownContext* context, MarkdownTextParagraph* paragraph_ptr, float width,
    float height, int max_lines) {
  MarkdownLayout layout(nullptr);
  auto region = layout.LayoutParagraph(
      context, paragraph_ptr, width, TEXTRA_LAYOUT_MODE_AT_MOST, height,
      max_lines, MarkdownTextOverflow::kClip, nullptr, false);
  return {MarkdownPlatform::GetMdLayoutRegionWidth(region.get()),
          MarkdownPlatform::GetMdLayoutRegionHeight(region.get())};
}

void MarkdownLayout::ForceAppendEllipsis(MarkdownPageRegion* region) {
  if (region->element_->GetTextOverflow() == MarkdownTextOverflow::kEllipsis) {
    if (region->element_->GetType() == MarkdownElementType::kParagraph) {
      auto* para_region =
          reinterpret_cast<MarkdownPageParagraphRegion*>(region);
      if (para_region->region_->LineCount() != 0) {
        auto width_before = MarkdownPlatform::GetMdLayoutRegionWidth(
            para_region->region_.get());
        textra_layout_region_apply_ellipsis(
            para_region->region_->get(), para_region->region_->LineCount() - 1);
        auto width_delta = MarkdownPlatform::GetMdLayoutRegionWidth(
                               para_region->region_.get()) -
                           width_before;
        if (width_delta > 0) {
          para_region->rect_.SetRight(para_region->rect_.GetRight() +
                                      width_delta);
          if (para_region->border_ != nullptr) {
            para_region->border_->rect_.SetRight(
                para_region->border_->rect_.GetRight() + width_delta);
          }
        }
      }
    }
  }
}

void MarkdownLayout::SetPaddings(Paddings paddings) {
  paddings_ = paddings;
}

}  // namespace serval::markdown
