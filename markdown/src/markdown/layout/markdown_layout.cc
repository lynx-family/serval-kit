// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout.h"

#include <algorithm>
#include <memory>
#include <numeric>

#include "markdown/element/markdown_context.h"
#include "markdown/element/markdown_list_item.h"
#include "markdown/element/markdown_table.h"
#include "markdown/parser/embed/markdown_parser_embed.h"
#include "markdown/utils/markdown_platform.h"
namespace serval::markdown {

namespace {
using tttext::LayoutMode;
constexpr float kUnbounded = std::numeric_limits<float>::max();

template <typename Alignment>
float AlignmentOffset(float space, Alignment align, Alignment end) {
  if (align == Alignment::kCenter)
    return space / 2;
  return align == end ? space : 0;
}

float MarkerAlignmentY(const tttext::TextLine& line,
                       tttext::CharacterVerticalAlignment alignment) {
  using Alignment = tttext::CharacterVerticalAlignment;
  switch (alignment) {
    case Alignment::kTop:
      return line.GetLineTop();
    case Alignment::kBottom:
      return line.GetLineBottom();
    case Alignment::kMiddle:
      return (line.GetLineTop() + line.GetLineBottom()) / 2;
    case Alignment::kTextTop:
      return line.GetLineTop() + line.GetContentTop();
    case Alignment::kTextBottom:
      return line.GetLineTop() + line.GetContentBottom();
    default:
      return line.GetLineBaseLine();
  }
}
}  // namespace

MarkdownLayout::MarkdownLayout(MarkdownDocument* document)
    : document_(document),
      context_(document ? document->GetContextPtr() : nullptr) {}
std::pair<float, float> MarkdownLayout::Layout(float width, float height,
                                               int text_max_lines) {
  if (document_ == nullptr)
    return {0, 0};
  BlockFlow flow{paddings_.top_};
  last_leaf_ = nullptr;
  max_lines_ = text_max_lines;
  page_ = std::make_shared<MarkdownPage>();
  page_->max_width_ = width;
  page_->max_height_ = height;
  const auto content =
      RectF::MakeLTRB(paddings_.left_, paddings_.top_, width - paddings_.right_,
                      height - paddings_.bottom_);
  auto& root = page_->root_;
  root.content_offset_ = {content.GetLeft(), content.GetTop()};
  const float right =
      LayoutChildren(document_->GetRoot(), content, flow, root).GetRight();
  page_->layout_width_ = std::min(width, right + paddings_.right_);
  page_->layout_height_ = std::min(height, flow.bottom + paddings_.bottom_);
  root.rect_ = RectF::MakeWH(page_->layout_width_, page_->layout_height_);
  page_->IndexRegion(root, {});
  if (page_->FullFilled() && document_->event_ && last_leaf_)
    document_->event_->OnTextOverflow(last_leaf_->element_->GetTextOverflow());
  page_->SetElements(document_->para_vec_);
  page_->SetBorderAttachments(std::move(document_->border_attachments_));
  const auto& cursor =
      document_->GetStyle()
          .typewriter_cursor_.typewriter_cursor_.custom_cursor_;
  if (document_->loader_ && !cursor.empty()) {
    page_->SetCustomTypewriterCursor(
        document_->loader_->LoadInlineView(cursor.c_str(), width, height));
  }
  page_->ApplyScrollState(document_->inherited_scroll_state_);
  document_->inherited_scroll_state_.clear();
  document_->SetPage(page_);
  return {page_->GetLayoutWidth(), page_->GetLayoutHeight()};
}

struct MarkdownLayout::BlockBox {
  BlockBox(const MarkdownElement& element, const RectF& parent, float top) {
    const auto& style = element.GetBlockStyle();
    const auto& border_style = element.GetBorderStyle();
    border = border_style.border_type_ == MarkdownBorderType::kNone
                 ? MarkdownBorder::kNone
                 : element.GetBorderType();
    const float stroke = border_style.border_width_;
    const float side = border == MarkdownBorder::kRect ? stroke : 0;
    insets = {
        style.padding_left_ + (border == MarkdownBorder::kLeft ? stroke : side),
        style.padding_top_ + (border == MarkdownBorder::kTop ? stroke : side),
        style.padding_right_ + side, style.padding_bottom_ + side};

    const float left = parent.GetLeft() + style.margin_left_;
    float width = std::max(0.f, parent.GetRight() - style.margin_right_ - left -
                                    insets.left_ - insets.right_);
    if (style.max_width_ > 0)
      width = std::min(width, style.max_width_);
    if (element.IsBlock())
      width = std::max(width, style.min_width_);
    const float right = left + insets.left_ + width;
    bounds =
        RectF::MakeLTRB(left, top, right + insets.right_, parent.GetBottom());
    content = RectF::MakeLTRB(left + insets.left_, top + insets.top_, right,
                              parent.GetBottom() - insets.bottom_);
  }
  MarkdownBorder border;
  Paddings insets;
  RectF bounds;
  RectF content;
};

struct MarkdownLayout::ListItemLayout {
  using Direction = tttext::WriteDirection;
  ListItemLayout(const MarkdownListItem& item, const ListItemLayout* parent,
                 float top)
      : top(top) {
    const auto* first = item.GetFirstBodyParagraph();
    marker_body = item.HasVisibleMarker() ? first : nullptr;
    direction_source = first ? first->GetParagraph() : nullptr;
    // The DOM parser represents an empty ordinary item with a selectable space.
    if (direction_source &&
        direction_source->GetParagraphStyle().GetWriteDirection() ==
            Direction::kAuto &&
        direction_source->GetCharCount() == 1 &&
        direction_source->GetContentString(0, 1) == " ")
      direction_source = nullptr;
    const auto direction = item.GetDirection();
    fallback_rtl = direction == Direction::kRTL ||
                   (direction == Direction::kAuto && parent && parent->IsRtl());
  }
  bool IsRtl() const {
    if (!direction_source)
      return fallback_rtl;
    return direction_source->GetResolvedWriteDirection() == Direction::kRTL;
  }
  const MarkdownParagraphElement* marker_body;
  const tttext::TextLine* marker_line{};
  tttext::Paragraph* direction_source;
  bool fallback_rtl;
  float top;
  float gutter{};
  float marker_offset_y{};
  MarkdownPageParagraphRegion* body_region{};

  float MarkerTop(const tttext::TextLine& first_line) const {
    const auto& style = marker_line->GetParagraph()->GetParagraphStyle();
    const auto alignment = style.GetDefaultStyle().GetVerticalAlignment();
    return MarkerAlignmentY(first_line, alignment) -
           MarkerAlignmentY(*marker_line, alignment);
  }

  RectF ChildSpace(const MarkdownElement& child, RectF content,
                   const MarkdownStyle& style) const {
    if (!child.IsBlock())
      return content;
    // Nested list indents are measured from the parent's marker.
    float indent = 0;
    if (child.GetMarkdownSourceType() == MarkdownSyntaxType::kOrderedList)
      indent = style.ordered_list_.indent_.indent_;
    if (child.GetMarkdownSourceType() == MarkdownSyntaxType::kUnorderedList)
      indent = style.unordered_list_.indent_.indent_;
    return Indent(content,
                  std::clamp(indent - gutter, 0.f, content.GetWidth()));
  }
  RectF Indent(RectF content, float amount) const {
    content.SetWidth(std::max(0.f, content.GetWidth() - amount));
    if (!IsRtl())
      content.Offset(amount, 0);
    return content;
  }
};

struct MarkdownLayout::ChildLayout {
  RectF bounds;
  std::unique_ptr<MarkdownPageRegion> region;
};

RectF MarkdownLayout::LayoutChildren(const MarkdownBlockElement& block,
                                     const RectF& content, BlockFlow& flow,
                                     MarkdownPageBlockRegion& output,
                                     const ListItemLayout* list) {
  float top = content.GetTop();
  float right = content.GetLeft();
  for (size_t i = 0; i < block.GetChildren().size(); ++i) {
    const auto& child = block.GetChildren()[i];
    if (page_->FullFilled())
      break;
    if (max_lines_ > 0 && page_->GetLineCount() >= max_lines_) {
      page_->full_filled_ = true;
      ForceAppendEllipsis(last_leaf_);
      right = std::max(right, LastLeafRight());
      break;
    }
    BlockFlow child_flow{flow.bottom + flow.paragraph_space, flow.margin};
    const auto space =
        list ? list->ChildSpace(*child, content, document_->GetStyle())
             : content;
    auto [bounds, region] = LayoutChild(child, space, child_flow);
    if (page_->FullFilled() && !child_flow.has_region) {
      if (last_leaf_)
        right = std::max(right, LastLeafRight());
      break;
    }
    if (region) {
      region->SetOffsetFrom(content);
      output.children_.push_back(std::move(region));
    }
    child_flow.has_region = child_flow.has_region || flow.has_region;
    flow = child_flow;
    if (i == 0)
      top = bounds.GetTop();
    right = std::max(right,
                     bounds.GetRight() + child->GetBlockStyle().margin_right_);
  }
  return RectF::MakeLTRB(content.GetLeft(), top, right, flow.bottom);
}

RectF MarkdownLayout::LayoutListItem(const MarkdownListItem& item,
                                     const RectF& content, BlockFlow& flow,
                                     MarkdownPageBlockRegion& output) {
  const auto& marker = item.GetMarker();
  const auto& margins = marker->GetBlockStyle();
  ListItemLayout list(item, list_item_, content.GetTop());
  std::unique_ptr<tttext::LayoutRegion> paired;
  if (item.HasVisibleMarker() && !list.marker_body) {
    auto placed =
        LayoutChild(marker, content, flow, /*standalone_marker=*/true);
    if (!placed.region)
      return LayoutChildren(item, content, flow, output);
    output.marker_.reset(
        static_cast<MarkdownPageParagraphRegion*>(placed.region.release()));
    output.standalone_marker_ = true;
    list.marker_line = output.marker_->region_->GetLine(0);
    if (list.IsRtl())
      output.marker_->rect_.SetLeft(content.GetRight() - margins.margin_left_ -
                                    output.marker_->rect_.GetWidth());
  } else {
    marker->MeasureDelegates({});
    paired = LayoutParagraph(context_, marker->GetParagraph(),
                             MeasureSpec::LAYOUT_MAX_SIZE, LayoutMode::kAtMost,
                             MeasureSpec::LAYOUT_MAX_SIZE, -1,
                             MarkdownTextOverflow::kClip, nullptr, true);
    if (!paired)
      return LayoutChildren(item, content, flow, output);
    list.marker_line = paired->GetLine(0);
  }
  const float width = list.marker_line->GetLineWidth();
  list.gutter = width + margins.margin_left_ + margins.margin_right_;
  auto* parent = std::exchange(list_item_, &list);
  const auto body = list.Indent(content, list.gutter);
  auto children = LayoutChildren(item, body, flow, output, &list);
  list_item_ = parent;

  // The body width is independent of direction. Resolve its origin once shaping finishes.
  const bool rtl = list.IsRtl();
  const auto resolved_body = list.Indent(content, list.gutter);
  output.content_offset_.x_ = resolved_body.GetLeft() - content.GetLeft();
  const float dx = resolved_body.GetLeft() - body.GetLeft();
  children.Offset(dx, 0);
  if (flow.has_region)
    last_leaf_shift_x_ += dx;
  if (output.standalone_marker_ && !output.marker_->rect_.IsEmpty()) {
    children.SetTop(output.marker_->rect_.GetTop());
    children.SetRight(
        std::max(children.GetRight(), output.marker_->rect_.GetRight()));
  }
  if (list.body_region) {
    const float y = list.body_region->rect_.GetTop() + list.marker_offset_y;
    const float x = rtl ? content.GetRight() - margins.margin_left_ - width
                        : content.GetLeft() + margins.margin_left_;
    output.marker_ = std::make_unique<MarkdownPageParagraphRegion>();
    list.body_region->list_marker_ = output.marker_.get();
    auto& region = *output.marker_;
    region.element_ = marker;
    region.region_ = std::move(paired);
    region.rect_ = {x, y, width, list.marker_line->GetLineHeight()};
    flow.bottom = std::max(flow.bottom, region.rect_.GetBottom());
    children.SetBottom(flow.bottom);
    if (rtl)
      children.SetRight(content.GetRight());
  }
  if (output.marker_)
    output.marker_->SetOffsetFrom(resolved_body);
  return children;
}

RectF MarkdownLayout::LayoutBlock(const MarkdownBlockElement& block,
                                  const BlockBox& box, BlockFlow& flow,
                                  MarkdownPageBlockRegion& output) {
  if (box.insets.top_ != 0) {
    flow.bottom = box.content.GetTop();
    flow.margin = {};
  }
  const auto children =
      block.GetType() == MarkdownElementType::kListItem
          ? LayoutListItem(static_cast<const MarkdownListItem&>(block),
                           box.content, flow, output)
          : LayoutChildren(block, box.content, flow, output);
  const float top =
      box.insets.top_ == 0 ? children.GetTop() : box.bounds.GetTop();
  const auto& style = block.GetBlockStyle();
  if (box.insets.bottom_ != 0 || style.min_height_ > 0) {
    flow.bottom = std::max(flow.bottom + flow.margin.Value(),
                           top + box.insets.top_ + style.min_height_) +
                  box.insets.bottom_;
    flow.margin = {};
  }
  flow.margin.Add(style.margin_bottom_);
  auto bounds = box.bounds;
  bounds.SetTop(top);
  bounds.SetBottom(
      std::max(top, std::min(flow.bottom, box.bounds.GetBottom())));
  output.content_offset_ += PointF{box.content.GetLeft() - bounds.GetLeft(),
                                   box.content.GetTop() - bounds.GetTop()};
  if (box.border != MarkdownBorder::kNone) {
    output.SetBorder(box.border, bounds);
    if (block.GetMarkdownSourceType() == MarkdownSyntaxType::kQuote)
      output.border_->quote_line_ =
          document_->GetStyle().quote_border_line_.line_;
  } else {
    bounds.SetRight(std::max(children.GetRight(),
                             box.content.GetLeft() + style.min_width_) +
                    box.insets.right_);
  }
  return bounds;
}

MarkdownLayout::ChildLayout MarkdownLayout::LayoutChild(
    const std::shared_ptr<MarkdownElement>& element, const RectF& parent,
    BlockFlow& flow, bool standalone_marker) {
  const auto& style = element->GetBlockStyle();
  flow.margin.Add(style.margin_top_);
  const BlockBox box(*element, parent, flow.bottom + flow.margin.Value());
  if (element->IsBlock()) {
    auto region = std::make_unique<MarkdownPageBlockRegion>();
    region->element_ = element;
    region->rect_ = LayoutBlock(
        static_cast<const MarkdownBlockElement&>(*element), box, flow, *region);
    return {region->rect_, std::move(region)};
  }

  auto region = LayoutElement(*element, box.content, standalone_marker);
  if (!region) {
    if (page_->FullFilled() && last_leaf_)
      ForceAppendEllipsis(last_leaf_);
    return {};
  }

  float right = region->rect_.GetRight() + box.insets.right_;
  auto bounds = box.bounds;
  bounds.SetBottom(region->rect_.GetBottom() + box.insets.bottom_);
  flow.bottom = page_->FullFilled() && element->GetTextOverflow() ==
                                           MarkdownTextOverflow::kClip
                    ? region->rect_.GetBottom()
                    : bounds.GetBottom();
  region->element_ = element;
  if (box.border != MarkdownBorder::kNone) {
    region->SetBorder(box.border, bounds);
    if (element->ScrollX())
      region->border_->rect_.SetRight(std::max(bounds.GetRight(), right));
  }
  if (element->ScrollX() && right > bounds.GetRight()) {
    region->scroll_x_ = true;
    region->scroll_x_view_rect_ = bounds;
  } else if (!region->border_) {
    bounds.SetRight(right);
  }
  flow.margin = {};
  flow.margin.Add(style.margin_bottom_);
  flow.paragraph_space = element->GetSpaceAfter();
  flow.has_region = true;
  region->in_list_item_ = standalone_marker || list_item_;
  last_leaf_ = region.get();
  last_leaf_shift_x_ = 0;
  return {bounds, std::move(region)};
}

std::unique_ptr<MarkdownPageRegion> MarkdownLayout::LayoutElement(
    MarkdownElement& element, RectF content, bool standalone_marker) {
  const int max_lines =
      max_lines_ > 0 ? max_lines_ - page_->GetLineCount() : -1;
  const auto no_space = [this] {
    page_->full_filled_ = true;
    return nullptr;
  };
  const float height = content.GetHeight();
  if (height <= 0 || max_lines == 0)
    return no_space();
  // Scrolling text has intrinsic width, while delegates use the available width.
  float width =
      standalone_marker ? MeasureSpec::LAYOUT_MAX_SIZE : content.GetWidth();
  if (element.ScrollX()) {
    const float max_width = element.GetBlockStyle().max_width_;
    width = max_width > 0 ? max_width : kUnbounded;
  }
  if (element.GetType() == MarkdownElementType::kTable)
    return LayoutTable(static_cast<const MarkdownTableElement&>(element),
                       content, width, max_lines);
  if (element.GetType() == MarkdownElementType::kNone) {
    auto region = std::make_unique<MarkdownPageRegion>();
    region->rect_ = RectF(content.GetLeft(), content.GetTop(), width, 0);
    return region;
  }

  auto& body = static_cast<MarkdownParagraphElement&>(element);
  auto* paragraph = body.GetParagraph();
  const auto overflow = body.GetTextOverflow();
  const bool align_marker = list_item_ && list_item_->marker_body == &body;
  const auto marker_fits = [&](float top) {
    return overflow != MarkdownTextOverflow::kEllipsis ||
           top + list_item_->marker_line->GetLineHeight() <=
               content.GetBottom();
  };
  if (align_marker && !marker_fits(list_item_->top))
    return no_space();
  document_->MeasureParagraphDelegates(body, std::max(0.f, content.GetWidth()),
                                       page_->GetMaxHeight());
  const auto alignment = paragraph->GetParagraphStyle().GetHorizontalAlign();
  using Align = tttext::ParagraphHorizontalAlignment;
  const auto mode = alignment == Align::kLeft || alignment == Align::kStart
                        ? LayoutMode::kAtMost
                        : LayoutMode::kDefinite;
  const auto layout_body = [&](float available_height) {
    auto text = LayoutParagraph(
        context_, paragraph, width, mode, available_height, max_lines, overflow,
        &page_->full_filled_, &body == document_->GetParagraphs().back().get());
    if (align_marker && text)
      list_item_->marker_offset_y = list_item_->MarkerTop(*text->GetLine(0));
    return text;
  };
  auto text = layout_body(height);
  if (text && align_marker) {
    const float marker_top = content.GetTop() + list_item_->marker_offset_y;
    const float inset = std::max(0.f, list_item_->top - marker_top);
    const float available_height = height - inset;
    if (available_height <= 0 || !marker_fits(marker_top + inset))
      return no_space();
    content.Offset(0, inset);
    if (inset > 0 && text->GetLayoutedHeight() > available_height)
      text = layout_body(available_height);
  }
  if (!text)
    return nullptr;
  if (standalone_marker) {
    // Use the measured width for subsequent last-line truncation.
    auto* line = text->GetLine(0);
    if (line->GetLineWidth() <= 0)
      return no_space();
    line->UpdateXMax(line->GetLineWidth());
  }
  const auto line_count = static_cast<int>(text->GetLineCount());
  if (body.GetLastLineAlign() != MarkdownTextAlign::kUndefined) {
    const auto align =
        MarkdownParserEmbed::ConvertTextAlign(body.GetLastLineAlign());
    for (int i = 0; i < line_count; ++i) {
      auto* line = text->GetLine(i);
      if (line->IsLastLineOfParagraph())
        line->ModifyHorizontalAlignment(align);
    }
  }
  content.SetWidth(MarkdownPlatform::GetMdLayoutRegionWidth(text.get()));
  content.SetHeight(text->GetLayoutedHeight());
  page_->line_count_ += line_count;
  auto region = std::make_unique<MarkdownPageParagraphRegion>();
  if (align_marker)
    list_item_->body_region = region.get();
  region->rect_ = content;
  region->region_ = std::move(text);
  return region;
}

std::unique_ptr<MarkdownPageRegion> MarkdownLayout::LayoutTable(
    const MarkdownTableElement& element, const RectF& content, float width,
    int max_lines) {
  const auto& table = *element.GetTable();
  if (table.Empty())
    return nullptr;
  const int rows = table.GetRowCount(), columns = table.GetColumnCount();
  auto region = std::make_unique<MarkdownPageTableRegion>();
  region->table_ = std::make_unique<MarkdownTableRegion>(rows, columns);
  auto& result = *region->table_;
  const auto& style = table.cell_block_style_;
  const float horizontal_padding = style.padding_left_ + style.padding_right_;
  const float vertical_padding = style.padding_top_ + style.padding_bottom_;
  const float cell_max = style.max_width_ > 0 ? style.max_width_ : kUnbounded;
  const auto layout_cell = [&](const MarkdownTableCell& cell, float text_width,
                               LayoutMode mode, float measure_width) {
    if (cell.element_)
      document_->MeasureParagraphDelegates(*cell.element_, measure_width,
                                           page_->GetMaxHeight());
    return LayoutParagraph(context_, cell.GetParagraph(), text_width, mode,
                           kUnbounded, -1, element.GetTextOverflow());
  };

  std::vector<float> widths(columns);
  const float measure_width = std::clamp(content.GetWidth(), 0.f, cell_max);
  for (int row = 0; row < rows; ++row) {
    for (int col = 0; col < columns; ++col) {
      auto text = layout_cell(table.GetCell(row, col), width,
                              LayoutMode::kAtMost, measure_width);
      if (text)
        widths[col] = std::max(widths[col], text->GetLayoutedWidth());
    }
  }
  const float available = width - columns * horizontal_padding;
  float limit = cell_max;
  if (columns == 1) {
    limit = std::min(limit, available);
  } else if (available < kUnbounded &&
             std::accumulate(widths.begin(), widths.end(), 0.0) > available) {
    // Short columns keep their width. Wider columns share the remaining space.
    auto sorted = widths;
    std::sort(sorted.begin(), sorted.end());
    float remaining = available;
    for (int col = 0; col < columns; ++col) {
      const float share = remaining / (columns - col);
      if (sorted[col] > share) {
        limit = std::min(limit, share);
        break;
      }
      remaining -= sorted[col];
    }
  }
  float total_width = 0;
  for (float& column : widths) {
    column = std::min(limit, column);
    total_width += column;
  }
  const float minimum = std::min(element.GetBlockStyle().min_width_, width) -
                        columns * horizontal_padding;
  if (minimum > 0 && total_width < minimum) {
    for (float& column : widths)
      column += (minimum - total_width) / columns;
  }
  const int row_limit = max_lines > 0 ? std::min(rows, max_lines) : rows;
  int32_t row_end = element.GetCharStart();
  float top = 0;
  for (int row = 0; row < rows; ++row) {
    float row_height = 0;
    for (int col = 0; col < columns; ++col) {
      const float column_width = std::ceil(widths[col]);
      auto& cell = result.GetCell(row, col);
      cell.region_ = layout_cell(table.GetCell(row, col), column_width,
                                 LayoutMode::kDefinite, column_width);
      row_height = std::max(row_height, cell.GetRegionHeight());
    }
    float left = 0;
    for (int col = 0; col < columns; ++col) {
      const float column_width = widths[col];
      const auto& source = table.GetCell(row, col);
      row_end += source.char_count_;
      auto& cell = result.GetCell(row, col);
      cell.cell_rect_ = RectF(left, top, column_width + horizontal_padding,
                              row_height + vertical_padding);
      if (cell.region_) {
        const float x_offset = AlignmentOffset(
            column_width - cell.GetRegionWidth(), source.alignment_,
            tttext::ParagraphHorizontalAlignment::kRight);
        const float y_offset = AlignmentOffset(
            row_height - cell.GetRegionHeight(), source.vertical_alignment_,
            MarkdownVerticalAlign::kBottom);
        cell.region_offset_ = {style.padding_left_ + x_offset,
                               style.padding_top_ + y_offset};
      }
      left = cell.cell_rect_.GetRight();
    }
    if (row < row_limit && top < content.GetHeight())
      region->visible_row_ends_.push_back(row_end);
    top += row_height + vertical_padding;
  }
  result.total_width_ = result.GetCell(0, columns - 1).cell_rect_.GetRight();
  result.total_height_ = top;
  page_->line_count_ += static_cast<int>(region->visible_row_ends_.size());
  const bool clipped = row_limit < rows;
  if (top > content.GetHeight() || clipped)
    page_->full_filled_ = true;
  const float visible_height =
      clipped ? result.GetCell(max_lines - 1, 0).cell_rect_.GetBottom() : top;
  region->rect_ = {content.GetLeft(), content.GetTop(), result.total_width_,
                   visible_height};
  return region;
}

std::unique_ptr<tttext::LayoutRegion> MarkdownLayout::LayoutParagraph(
    MarkdownContext* context, tttext::Paragraph* paragraph, float width,
    LayoutMode width_mode, float height, int max_lines,
    MarkdownTextOverflow overflow, bool* full_filled, bool last) {
  auto* text_layout = context ? context->GetTextLayout() : nullptr;
  if (!text_layout || !paragraph || paragraph->GetCharCount() == 0)
    return nullptr;
  text_context_.Reset();
  text_context_.SetHarmonyShaperForceLowAPI(
      context->IsHarmonyShaperForceLowAPI());
  text_context_.SetLastLineCanOverflow(overflow == MarkdownTextOverflow::kClip);
  auto region = std::make_unique<tttext::LayoutRegion>(
      width, height, width_mode, LayoutMode::kAtMost);
  auto& style = paragraph->GetParagraphStyle();
  const auto line_limit = style.GetMaxLines();
  if (max_lines >= 0 && static_cast<uint32_t>(max_lines) < line_limit)
    style.SetMaxLines(max_lines);
  const auto result =
      text_layout->LayoutEx(paragraph, region.get(), text_context_);
  style.SetMaxLines(line_limit);
  const auto count = region->GetLineCount();
  if (count > 0 && result == tttext::LayoutResult::kBreakPage &&
      count < line_limit) {
    auto* line = region->GetLine(count - 1);
    const bool complete = line->GetEndCharPos() >= paragraph->GetCharCount();
    if (full_filled && (!complete || !last))
      *full_filled = true;
    if (complete && !last) {
      line->StripByEllipsis(nullptr);
      region->UpdateLayoutedSize(line, text_context_);
    }
  }
  if (count == 0 || (overflow == MarkdownTextOverflow::kEllipsis &&
                     region->GetLayoutedHeight() > height)) {
    if (full_filled)
      *full_filled = true;
    return nullptr;
  }
  return region;
}

std::pair<float, float> MarkdownLayout::MeasureParagraph(
    MarkdownContext* context, tttext::Paragraph* paragraph_ptr, float width,
    float height, int max_lines) {
  MarkdownLayout layout(nullptr);
  auto region =
      layout.LayoutParagraph(context, paragraph_ptr, width, LayoutMode::kAtMost,
                             height, max_lines, MarkdownTextOverflow::kClip);
  return {MarkdownPlatform::GetMdLayoutRegionWidth(region.get()),
          MarkdownPlatform::GetMdLayoutRegionHeight(region.get())};
}

void MarkdownLayout::ForceAppendEllipsis(MarkdownPageRegion* region) {
  if (region->element_->GetTextOverflow() != MarkdownTextOverflow::kEllipsis ||
      region->element_->GetType() != MarkdownElementType::kParagraph)
    return;
  auto* text = static_cast<MarkdownPageParagraphRegion*>(region)->region_.get();
  auto* line = text->GetLine(text->GetLineCount() - 1);
  const float width = MarkdownPlatform::GetMdLayoutRegionWidth(text);
  line->StripByEllipsis(nullptr);
  text_context_.Reset();
  text->UpdateLayoutedSize(line, text_context_);
  const float extra = MarkdownPlatform::GetMdLayoutRegionWidth(text) - width;
  if (extra <= 0)
    return;
  region->rect_.SetWidth(region->rect_.GetWidth() + extra);
  if (auto* border = region->border_.get())
    border->rect_.SetWidth(border->rect_.GetWidth() + extra);
}

void MarkdownLayout::SetPaddings(Paddings paddings) {
  paddings_ = paddings;
}

}  // namespace serval::markdown
