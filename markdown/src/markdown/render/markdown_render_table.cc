// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_table.h"
#include "markdown/draw/markdown_canvas.h"
#include "markdown/draw/markdown_path.h"

#include <string>
#include <vector>

namespace serval::markdown {
void MarkdownRenderTableCell::GetContentByCharPos(std::string* result,
                                                  int32_t char_pos_start,
                                                  int32_t char_pos_end) {
  auto length_before = result->length();
  MarkdownRenderNode::GetContentByCharPos(result, char_pos_start, char_pos_end);
  if (result->length() > length_before && result->back() == '\n') {
    result->pop_back();
    if (GetNext() != nullptr) {
      result->push_back(' ');
    }
  }
}
void MarkdownRenderTableRow::GetLineEndCharIndices(
    std::vector<int32_t>* result) {
  result->emplace_back(absolute_char_pos_ + geometry_.char_count);
}
void MarkdownRenderTableRow::GetContentByCharPos(std::string* result,
                                                 int32_t char_pos_start,
                                                 int32_t char_pos_end) {
  MarkdownRenderNode::GetContentByCharPos(result, char_pos_start, char_pos_end);
  result->push_back('\n');
}
void MarkdownRenderTable::OnRender(RenderParams params) {
  if (params.canvas == nullptr || GetChildCount() <= 0) {
    return;
  }
  params.canvas->Save();
  auto* extend_canvas = params.canvas_extend;
  const float radius = borders_.left_.radius_top_;
  float height = ComputeRenderBottom(params);
  if (extend_canvas != nullptr && radius > 0) {
    MarkdownPath path;
    path.AddRoundRect({.rect_ = RectF::MakeLTWH(0, 0, geometry_.width, height),
                       .radius_x_ = radius,
                       .radius_y_ = radius});
    extend_canvas->ClipPath(&path);
  } else {
    params.canvas->ClipRect(0, 0, geometry_.width, height, true);
  }

  DrawTableBackground(params, height);
  DrawTableBorder(params, height);
  DrawChildren(params);
  params.canvas->Restore();
}
float MarkdownRenderTable::ComputeRenderBottom(
    const RenderParams& params) const {
  int32_t char_count = params.max_char_count +
                       (params.cursor != nullptr && !params.cursor_after_char);
  float inner_bottom = inner_bottom_;
  for (auto* render_child : render_children_) {
    const auto* row = static_cast<MarkdownRenderTableRow*>(render_child);
    if (char_count <= row->GetCharCount()) {
      return row->GetRect().GetBottom() + inner_bottom;
    }
    char_count -= row->GetCharCount();
  }
  return geometry_.height;
}
void MarkdownRenderTable::DrawTableBackground(const RenderParams& params,
                                              float height) const {
  if (table_background_ == MarkdownTableBackground::kNone ||
      params.canvas == nullptr || GetChildCount() <= 0) {
    return;
  }
  auto painter = params.canvas->CreatePainter();
  painter->SetFillColor(table_background_color_);
  const float radius = borders_.left_.radius_top_;
  if (radius > 0) {
    params.canvas->DrawRoundRect(0, 0, geometry_.width, height, radius,
                                 painter.get());
  } else {
    params.canvas->DrawRect(0, 0, geometry_.width, height, painter.get());
  }

  if (table_background_ != MarkdownTableBackground::kChessBoard) {
    return;
  }
  painter->SetFillColor(table_alternate_background_color_);
  int32_t offset = 1;
  for (auto* render_child : render_children_) {
    const auto* row = static_cast<MarkdownRenderTableRow*>(render_child);
    int32_t column_index = 0;
    auto row_rect = row->GetRect();
    for (auto row_child = row->GetFirstChild(); row_child != nullptr;
         row_child = row_child->GetNext()) {
      const auto* cell = reinterpret_cast<MarkdownRenderTableCell*>(row_child);
      if (cell == nullptr || column_index % 2 == offset) {
        column_index++;
        continue;
      }
      auto cell_rect = cell->GetRect();
      params.canvas->DrawRect(row_rect.GetLeft() + cell_rect.GetLeft(),
                              row_rect.GetTop() + cell_rect.GetTop(),
                              row_rect.GetLeft() + cell_rect.GetRight(),
                              row_rect.GetTop() + cell_rect.GetBottom(),
                              painter.get());
      column_index++;
    }
    offset = offset == 1 ? 0 : 1;
  }
}
void MarkdownRenderTable::DrawTableBorder(const RenderParams& params,
                                          float height) const {
  if (table_border_ == MarkdownTableBorder::kNone || params.canvas == nullptr ||
      GetChildCount() <= 0) {
    return;
  }
  const float line_width = borders_.left_.width_;
  if (line_width <= 0) {
    return;
  }
  auto painter = params.canvas->CreatePainter();
  painter->SetStrokeColor(borders_.left_.color_);
  painter->SetStrokeWidth(line_width);
  const float half_line_width = line_width / 2;

  if (table_border_ == MarkdownTableBorder::kFullRect) {
    const float radius = borders_.left_.radius_top_;
    if (radius > 0) {
      params.canvas->DrawRoundRect(
          half_line_width, half_line_width, geometry_.width - half_line_width,
          height - half_line_width, radius, painter.get());
    } else {
      params.canvas->DrawLine(half_line_width, half_line_width,
                              geometry_.width - half_line_width,
                              half_line_width, painter.get());
      params.canvas->DrawLine(half_line_width, half_line_width, half_line_width,
                              height - half_line_width, painter.get());
      params.canvas->DrawLine(geometry_.width - half_line_width,
                              half_line_width,
                              geometry_.width - half_line_width,
                              height - half_line_width, painter.get());
      params.canvas->DrawLine(half_line_width, height - half_line_width,
                              geometry_.width - half_line_width,
                              height - half_line_width, painter.get());
    }
  }

  if (table_border_ == MarkdownTableBorder::kUnderline) {
    for (auto* render_child : render_children_) {
      const auto* row = static_cast<MarkdownRenderTableRow*>(render_child);
      const float y = row->GetRect().GetBottom() - half_line_width;
      params.canvas->DrawLine(0, y, geometry_.width, y, painter.get());
    }
    return;
  }

  if (table_split_ == MarkdownTableSplit::kAll ||
      table_split_ == MarkdownTableSplit::kHorizontal) {
    for (auto* render_child : render_children_) {
      if (render_child->GetNext() == nullptr) {
        break;
      }
      const auto* row = static_cast<MarkdownRenderTableRow*>(render_child);
      const float y = row->GetRect().GetBottom();
      params.canvas->DrawLine(0, y, geometry_.width, y, painter.get());
    }
  }
  if (table_split_ == MarkdownTableSplit::kAll ||
      table_split_ == MarkdownTableSplit::kVertical) {
    if (render_children_.empty()) {
      return;
    }
    auto* first_row =
        static_cast<MarkdownRenderTableRow*>(render_children_.front());
    auto row_rect = first_row->GetRect();
    for (auto row_child = first_row->GetFirstChild();
         row_child != nullptr && row_child->GetNext() != nullptr;
         row_child = row_child->GetNext()) {
      const auto* cell = reinterpret_cast<MarkdownRenderTableCell*>(row_child);
      if (cell == nullptr) {
        continue;
      }
      const float x = row_rect.GetLeft() + cell->GetRect().GetRight();
      params.canvas->DrawLine(x, 0, x, height, painter.get());
    }
  }
}

}  // namespace serval::markdown
