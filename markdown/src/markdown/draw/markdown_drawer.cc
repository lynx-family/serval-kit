// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/draw/markdown_drawer.h"

#include <limits>

#include "markdown/draw/markdown_path.h"
#include "markdown/element/markdown_attachments.h"
#include "markdown/element/markdown_context.h"
#include "markdown/element/markdown_table.h"
#include "markdown/layout/markdown_selection.h"
#include "markdown/utils/markdown_platform.h"
namespace serval::markdown {

void MarkdownDrawer::DrawPage(const serval::markdown::MarkdownPage& page) {
  tttext::LayoutDrawer drawer(canvas_);
  canvas_->Save();
  canvas_->ClipRect(0, 0, std::min(page.GetLayoutWidth(), page.max_width_),
                    std::min(page.GetLayoutHeight(), page.max_height_), true);
  const auto& attachments = page.GetTextAttachments();
  for (const auto& attachment : attachments) {
    if (attachment->attachment_layer_ == AttachmentLayer::kBackground) {
      DrawAttachment(page, attachment.get());
    }
  }
  for (const auto& attachment : page.GetBorderAttachments()) {
    DrawAttachment(page, attachment.get());
  }
  DrawBlock(page, page.GetRoot(), &drawer);
  for (const auto& attachment : attachments) {
    if (attachment->attachment_layer_ == AttachmentLayer::kForeGround) {
      DrawAttachment(page, attachment.get());
    }
  }
  canvas_->Restore();
}

void MarkdownDrawer::DrawBlock(const MarkdownPage& page,
                               const MarkdownPageBlockRegion& block,
                               tttext::LayoutDrawer* drawer) {
  if (block.border_)
    DrawBlockBorder(*block.border_);
  if (block.standalone_marker_)
    DrawLeaf(page, *block.marker_, drawer);
  for (const auto& child : block.children_) {
    if (terminated_)
      break;
    if (child->IsBlock())
      DrawBlock(page, static_cast<const MarkdownPageBlockRegion&>(*child),
                drawer);
    else
      DrawLeaf(page, *child, drawer);
  }
}

void MarkdownDrawer::DrawLeaf(const MarkdownPage& page,
                              const MarkdownPageRegion& region,
                              tttext::LayoutDrawer* drawer, bool clip_scroll) {
  DrawListMarker(page, region, drawer);
  canvas_->Save();
  if (region.scroll_x_) {
    if (clip_scroll) {
      const auto& clip = region.scroll_x_view_rect_;
      canvas_->ClipRect(clip.GetLeft(), clip.GetTop(), clip.GetRight(),
                        clip.GetBottom(), true);
    }
    canvas_->Translate(region.scroll_x_offset_, 0);
  }
  if (region.border_)
    DrawBorder(*region.border_);
  DrawRegion(region, drawer);
  canvas_->Restore();
}

void MarkdownDrawer::DrawRegion(const MarkdownPage& page,
                                uint32_t region_index) {
  if (region_index >= page.regions_.size())
    return;
  tttext::LayoutDrawer drawer(canvas_);
  canvas_->Save();
  const auto* region = page.regions_[region_index];
  auto region_rect = page.GetRegionRect(region_index);
  canvas_->ClipRect(region_rect.GetLeft(), region_rect.GetTop(),
                    region_rect.GetRight(), region_rect.GetBottom(), false);
  if (region->scroll_x_) {
    auto visible = region->scroll_x_view_rect_;
    if (region->list_marker_)
      visible.Union(region->list_marker_->rect_);
    canvas_->ClipRect(visible.GetLeft(), visible.GetTop(), visible.GetRight(),
                      visible.GetBottom(), true);
  }
  int32_t region_start = region->GetCharStart();
  int32_t region_end = region->GetCharEnd();
  const auto& attachments = page.GetTextAttachments();
  for (const auto& attachment : attachments) {
    if (attachment->attachment_layer_ == AttachmentLayer::kBackground) {
      DrawAttachmentOnRegion(page, attachment.get(), region_start, region_end);
    }
  }
  for (const auto& attachment : page.GetBorderAttachments()) {
    DrawAttachmentOnRegion(page, attachment.get(), region_start, region_end);
  }
  // The outer clip already covers the viewport unless it also includes a marker.
  DrawLeaf(page, *region, &drawer, region->list_marker_ != nullptr);
  for (const auto& attachment : attachments) {
    if (attachment->attachment_layer_ == AttachmentLayer::kForeGround) {
      DrawAttachmentOnRegion(page, attachment.get(), region_start, region_end);
    }
  }
  canvas_->Restore();
}

void MarkdownDrawer::DrawBlockBorder(const MarkdownPage& page,
                                     uint32_t border_index) {
  auto* border = page.GetExtraBorder(border_index);
  if (border == nullptr)
    return;
  canvas_->Save();
  auto border_rect = border->rect_;
  canvas_->Translate(-border_rect.GetLeft(), -border_rect.GetTop());
  DrawBlockBorder(*border);
  canvas_->Restore();
}

void MarkdownDrawer::DrawBlockBorder(const MarkdownBlockBorder& border) {
  if (!border.quote_line_) {
    DrawBorder(border);
    return;
  }
  const auto& line = *border.quote_line_;
  canvas_->Save();
  auto painter = canvas_->CreatePainter();
  painter->SetFillColor(line.color_);
  const auto rect = RectF::MakeLTWH(
      border.rect_.GetLeft(), border.rect_.GetTop() + line.shrink_, line.width_,
      border.rect_.GetHeight() - line.shrink_ * 2);
  if (line.line_type_ == MarkdownLineType::kSolid) {
    if (line.radius_ > 0) {
      canvas_->DrawRoundRect(rect.GetLeft(), rect.GetTop(), rect.GetRight(),
                             rect.GetBottom(), line.radius_, painter.get());
    } else {
      canvas_->DrawRect(rect.GetLeft(), rect.GetTop(), rect.GetRight(),
                        rect.GetBottom(), painter.get());
    }
  } else if (line.line_type_ == MarkdownLineType::kDashed) {
    constexpr float kDefaultDashLength = 2.5f;
    constexpr float kDefaultGapLength = 1.5f;
    auto nums = static_cast<int>(std::floor(
        rect.GetHeight() / (kDefaultDashLength + kDefaultGapLength)));
    const int num_dashes = std::max(nums, 1);
    float gap_len = kDefaultDashLength;
    float dash_len = kDefaultDashLength;
    if (num_dashes > 1) {
      const int num_gaps = num_dashes - 1;
      gap_len = (rect.GetHeight() - dash_len * nums) / num_gaps;
    }
    for (int i = 0; i < num_dashes; i++) {
      const float top = rect.GetTop() + i * (dash_len + gap_len);
      const float bottom = std::min(top + dash_len, rect.GetBottom());
      if (line.radius_ > 0) {
        canvas_->DrawRoundRect(rect.GetLeft(), top, rect.GetRight(), bottom,
                               line.radius_, painter.get());
      } else {
        canvas_->DrawRect(rect.GetLeft(), top, rect.GetRight(), bottom,
                          painter.get());
      }
    }
  }
}

void MarkdownDrawer::DrawBorder(
    const serval::markdown::MarkdownPageRegionBorder& border) {
  if (border.border_style_.border_color_ == 0)
    return;
  canvas_->Save();
  auto painter = canvas_->CreatePainter();
  painter->SetStrokeWidth(border.border_style_.border_width_);
  painter->SetStrokeColor(border.border_style_.border_color_);
  auto rect = border.rect_;
  const auto half_width = border.border_style_.border_width_ * 0.5;
  rect.SetLeft(rect.GetLeft() + half_width);
  rect.SetTop(rect.GetTop() + half_width);
  rect.SetWidth(rect.GetWidth() - half_width * 2);
  rect.SetHeight(rect.GetHeight() - half_width * 2);
  if (border.border_ == MarkdownBorder::kLeft) {
    canvas_->DrawLine(rect.GetLeft(), rect.GetTop(), rect.GetLeft(),
                      rect.GetBottom(), painter.get());
  } else if (border.border_ == MarkdownBorder::kRect) {
    if (border.border_style_.border_radius_ > 0) {
      canvas_->DrawRoundRect(
          rect.GetLeft(), rect.GetTop(), rect.GetRight(), rect.GetBottom(),
          border.border_style_.border_radius_, painter.get());
    } else {
      canvas_->DrawRect(rect.GetLeft(), rect.GetTop(), rect.GetRight(),
                        rect.GetBottom(), painter.get());
    }
  } else if (border.border_ == MarkdownBorder::kTop) {
    canvas_->DrawLine(rect.GetLeft(), rect.GetTop(), rect.GetRight(),
                      rect.GetTop(), painter.get());
  }
  canvas_->Restore();
}

void MarkdownDrawer::DrawListMarker(const MarkdownPage& page,
                                    const MarkdownPageRegion& region,
                                    tttext::LayoutDrawer* drawer) {
  if (!region.list_marker_ || terminated_)
    return;
  const auto& marker = *region.list_marker_;
  if (GetAttachmentMaxCharCount(page) <=
      static_cast<int32_t>(marker.element_->GetCharStart()))
    return;
  canvas_->Save();
  canvas_->Translate(marker.rect_.GetLeft(), marker.rect_.GetTop());
  if (marker.element_->GetCharCount()) {
    DrawTextRegion(marker.region_.get(), drawer);
  } else {
    auto* line = marker.region_->GetLine(0);
    drawer->DrawTextLine(line, 0, line->GetCharCount());
  }
  canvas_->Restore();
}

void MarkdownDrawer::DrawRegion(
    const serval::markdown::MarkdownPageRegion& region,
    tttext::LayoutDrawer* drawer) {
  if (terminated_)
    return;
  canvas_->Save();
  canvas_->Translate(region.rect_.GetLeft(), region.rect_.GetTop());
  auto type = region.element_->GetType();
  if (type == MarkdownElementType::kParagraph) {
    auto* para_region =
        reinterpret_cast<const MarkdownPageParagraphRegion*>(&region);
    DrawTextRegion(para_region->region_.get(), drawer);
  } else if (type == MarkdownElementType::kTable) {
    auto* table_region =
        reinterpret_cast<const MarkdownPageTableRegion*>(&region);
    DrawTable(*table_region->table_, *table_region->element_, drawer,
              table_region->table_->GetRowCount());
  }
  canvas_->Restore();
}

void MarkdownDrawer::DrawTableBackground(const MarkdownTableRegion& table,
                                         const MarkdownElement& element,
                                         int32_t row_count) {
  if (row_count <= 0) {
    return;
  }
  auto& table_style = static_cast<const MarkdownTableElement*>(&element)
                          ->GetTable()
                          ->GetTableStyle();
  if (table_style.table_background_ == MarkdownTableBackground::kNone)
    return;

  auto painter = canvas_->CreatePainter();
  painter->SetFillColor(table_style.background_color_);
  const auto visible_height =
      table.GetCell(row_count - 1, 0).cell_rect_.GetBottom();
  auto radius = element.GetBorderStyle().border_radius_;
  if (radius > 0) {
    canvas_->DrawRoundRect(0, 0, table.total_width_, visible_height, radius,
                           painter.get());
  } else {
    canvas_->DrawRect(0, 0, table.total_width_, visible_height, painter.get());
  }
  if (table_style.table_background_ == MarkdownTableBackground::kChessBoard) {
    painter->SetFillColor(table_style.alt_color_);
    int32_t offset = 1;
    for (int32_t row = 0; row < row_count; row++) {
      for (int32_t column = offset; column < table.GetColumnCount();
           column += 2) {
        auto rect = table.GetCell(row, column).cell_rect_;
        canvas_->DrawRect(rect.GetLeft(), rect.GetTop(), rect.GetRight(),
                          rect.GetBottom(), painter.get());
      }
      offset = offset == 1 ? 0 : 1;
    }
  }
}

void MarkdownDrawer::DrawTableBorder(const MarkdownTableRegion& table,
                                     const MarkdownElement& element,
                                     int32_t row_count) {
  if (row_count <= 0) {
    return;
  }
  auto& table_style = static_cast<const MarkdownTableElement*>(&element)
                          ->GetTable()
                          ->GetTableStyle();
  if (table_style.table_border_ == MarkdownTableBorder::kNone)
    return;
  // draw cell border
  auto painter = canvas_->CreatePainter();
  painter->SetStrokeColor(element.GetBorderStyle().border_color_);
  auto line_width = element.GetBorderStyle().border_width_;
  painter->SetStrokeWidth(line_width);
  const auto visible_height =
      table.GetCell(row_count - 1, 0).cell_rect_.GetBottom();

  if (table_style.table_border_ == MarkdownTableBorder::kFullRect) {
    auto radius = element.GetBorderStyle().border_radius_;
    if (radius > 0) {
      canvas_->DrawRoundRect(
          line_width / 2, line_width / 2, table.total_width_ - line_width / 2,
          visible_height - line_width / 2, radius, painter.get());
    } else {
      const float left = line_width / 2;
      const float top = line_width / 2;
      const float right = table.total_width_ - line_width / 2;
      const float bottom = visible_height - line_width / 2;
      canvas_->DrawLine(left, top, right, top, painter.get());
      canvas_->DrawLine(left, top, left, bottom, painter.get());
      canvas_->DrawLine(right, top, right, bottom, painter.get());
      canvas_->DrawLine(left, bottom, right, bottom, painter.get());
    }
    if (table_style.table_split_ == MarkdownTableSplit::kAll ||
        table_style.table_split_ == MarkdownTableSplit::kHorizontal) {
      for (int row = 0; row < row_count - 1; row++) {
        auto& cell = table.GetCell(row, 0);
        canvas_->DrawLine(0, cell.cell_rect_.GetBottom(), table.total_width_,
                          cell.cell_rect_.GetBottom(), painter.get());
      }
    }
    if (table_style.table_split_ == MarkdownTableSplit::kAll ||
        table_style.table_split_ == MarkdownTableSplit::kVertical) {
      for (int col = 0; col < table.GetColumnCount() - 1; col++) {
        auto& cell = table.GetCell(0, col);
        canvas_->DrawLine(cell.cell_rect_.GetRight(), 0,
                          cell.cell_rect_.GetRight(), visible_height,
                          painter.get());
      }
    }
  } else if (table_style.table_border_ == MarkdownTableBorder::kUnderline) {
    for (int row = 0; row < row_count; row++) {
      auto& cell = table.GetCell(row, 0);
      canvas_->DrawLine(
          0, cell.cell_rect_.GetBottom() - line_width / 2, table.total_width_,
          cell.cell_rect_.GetBottom() - line_width / 2, painter.get());
    }
  }
}

void MarkdownDrawer::DrawCellBackground(const MarkdownTableRegion& table,
                                        const MarkdownElement& element,
                                        int32_t row_count) {
  if (row_count <= 0) {
    return;
  }
  auto* markdown_table =
      static_cast<const MarkdownTableElement*>(&element)->GetTable();
  auto header_background = markdown_table->GetHeaderBackground();
  auto cell_background = markdown_table->GetCellBackground();
  auto painter = canvas_->CreatePainter();
  if (header_background != 0) {
    painter->SetFillColor(header_background);
    float bottom = table.GetCell(0, 0).cell_rect_.GetBottom();
    canvas_->DrawRect(0, 0, table.total_width_, bottom, painter.get());
  }
  if (cell_background != 0) {
    painter->SetFillColor(cell_background);
    for (auto index = 1; index < row_count; index++) {
      float top = table.GetCell(index, 0).cell_rect_.GetTop();
      float bottom = table.GetCell(index, 0).cell_rect_.GetBottom();
      canvas_->DrawRect(0, top, table.total_width_, bottom, painter.get());
    }
  }
}

void MarkdownDrawer::DrawTable(
    const serval::markdown::MarkdownTableRegion& table,
    const MarkdownElement& element, tttext::LayoutDrawer* drawer,
    int32_t row_count) {
  if (table.Empty() || terminated_) {
    return;
  }
  if (row_count <= 0) {
    return;
  }
  canvas_->Save();
  auto extend_canvas = context_ == nullptr
                           ? nullptr
                           : context_->GetMarkdownCanvasExtend(canvas_);
  float radius = element.GetBorderStyle().border_radius_;
  if (extend_canvas != nullptr && radius > 0) {
    MarkdownPath path;
    path.AddRoundRect({.rect_ = RectF::MakeLTWH(0, 0, table.total_width_,
                                                table.total_height_),
                       .radius_x_ = radius,
                       .radius_y_ = radius});
    extend_canvas->ClipPath(&path);
  }
  DrawTableBackground(table, element, row_count);
  DrawCellBackground(table, element, row_count);
  DrawTableBorder(table, element, row_count);

  // draw cells
  for (int row = 0; row < row_count; row++) {
    for (int col = 0; col < table.GetColumnCount(); col++) {
      auto& cell = table.GetCell(row, col);
      canvas_->Save();
      canvas_->Translate(cell.cell_rect_.GetLeft() + cell.region_offset_.x_,
                         cell.cell_rect_.GetTop() + cell.region_offset_.y_);
      if (cell.region_ != nullptr) {
        DrawTextRegion(cell.region_.get(), drawer);
      }
      canvas_->Restore();
    }
  }
  canvas_->Restore();
}

void MarkdownDrawer::DrawTextRegion(tttext::LayoutRegion* page,
                                    tttext::LayoutDrawer* drawer) {
  if (page != nullptr) {
    drawer->DrawLayoutPage(page);
  }
}

void MarkdownDrawer::DrawAttachment(const MarkdownPage& page,
                                    MarkdownTextAttachment* attachment) {
  DrawAttachmentOnRegion(page, attachment, 0,
                         std::numeric_limits<int32_t>::max());
}

void MarkdownDrawer::DrawAttachmentOnRegion(const MarkdownPage& page,
                                            MarkdownTextAttachment* attachment,
                                            int32_t region_char_start,
                                            int32_t region_char_end) {
  const int32_t max_char_count = GetAttachmentMaxCharCount(page);
  int32_t start_index = attachment->start_index_;
  int32_t end_index = attachment->end_index_;
  if (start_index < 0) {
    start_index = std::max(0, max_char_count + start_index + 1);
  }
  if (end_index < 0) {
    end_index = std::max(0, max_char_count + end_index + 1);
  }
  if (start_index >= end_index) {
    return;
  }
  if (region_char_start > end_index || region_char_end <= start_index) {
    return;
  }
  if (max_char_count <= start_index) {
    return;
  }
  const auto rects_origin = MarkdownSelection::GetSelectionRectByCharPos(
      &page, start_index, end_index,
      MarkdownSelection::RectType::kLineBounding);
  float total_width = 0;
  for (const auto& rect : rects_origin) {
    total_width += rect.GetWidth();
  }
  if (max_char_count < end_index) {
    end_index = max_char_count;
    const auto rects = MarkdownSelection::GetSelectionRectByCharPos(
        &page, start_index, end_index,
        MarkdownSelection::RectType::kLineBounding);
    attachment->DrawOnMultiLines(canvas_, rects, total_width, context_);
  } else {
    attachment->DrawOnMultiLines(canvas_, rects_origin, total_width, context_);
  }
}

int32_t MarkdownDrawer::GetAttachmentMaxCharCount(
    const MarkdownPage& page) const {
  return MarkdownSelection::GetPageCharCount(&page);
}

}  // namespace serval::markdown
