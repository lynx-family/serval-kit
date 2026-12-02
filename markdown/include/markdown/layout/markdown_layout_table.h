// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_TABLE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_TABLE_H_

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "markdown/layout/markdown_layout_node.h"
#include "markdown/style/markdown_style.h"

namespace serval::markdown {

class MarkdownLayoutTable;

class MarkdownLayoutTableCell : public MarkdownLayoutNode {
 public:
  explicit MarkdownLayoutTableCell(MarkdownContext* context);
  ~MarkdownLayoutTableCell() override;

  void SetVerticalAlign(MarkdownVerticalAlign align) {
    vertical_align_ = align;
  }
  MarkdownVerticalAlign GetVerticalAlign() const { return vertical_align_; }

  void ClearDefiniteWidth() { has_definite_width_ = false; }
  void SetDefiniteWidth(float width) {
    definite_width_ = width;
    has_definite_width_ = true;
  }
  void ApplyTableCellHeight(float height);
  void AppendTextToRow(std::string* row, bool has_next_cell) const;

 protected:
  LayoutResult OnLayout(LayoutParams params) override;
  MarkdownRenderNode* CreateRenderNode(MarkdownRenderNodeOwner* owner) override;

  MarkdownVerticalAlign vertical_align_{MarkdownVerticalAlign::kCenter};
  bool has_definite_width_{false};
  float definite_width_{0};
};

class MarkdownLayoutTableRow : public MarkdownLayoutNode {
 public:
  explicit MarkdownLayoutTableRow(MarkdownContext* context);
  ~MarkdownLayoutTableRow() override;
  void ClearColumnDefiniteWidth() const;
  void CollectMaxColumnWidths(std::vector<float>* column_widths) const;
  void UpdateColumnDefiniteWidth(const std::vector<float>& widths) const;
  void UpdateCellHeight() const;

 protected:
  LayoutResult OnLayout(LayoutParams params) override;
  void CollectLineEndCharIndices(std::vector<int32_t>* result,
                                 int32_t char_offset) const override;
  void CollectLineTexts(std::vector<std::string>* result) const override;
  TypewriterInfo OnCalculateTypewriterInfo(
      int32_t max_char_count,
      const TypewriterCursorMetrics* cursor) const override;
  MarkdownRenderNode* CreateRenderNode(MarkdownRenderNodeOwner* owner) override;
};

class MarkdownLayoutTable : public MarkdownLayoutNode {
 public:
  explicit MarkdownLayoutTable(MarkdownContext* context);
  ~MarkdownLayoutTable() override;

  int32_t GetRowCount() const { return GetChildCount(); }
  int32_t GetColumnCount() const { return column_count_; }

  // Applies at table boundaries; cell paragraphs keep their own policy.
  void SetTextOverflow(MarkdownTextOverflow overflow) {
    text_overflow_ = overflow;
  }
  MarkdownTextOverflow GetTextOverflow() const { return text_overflow_; }
  void SetMinWidth(float min_width) { min_width_ = min_width; }
  float GetMinWidth() const { return min_width_; }
  int32_t GetVisibleRowCount() const { return visible_row_count_; }

 protected:
  LayoutResult OnLayout(LayoutParams params) override;
  TypewriterInfo OnCalculateTypewriterInfo(
      int32_t max_char_count,
      const TypewriterCursorMetrics* cursor) const override;
  MarkdownRenderNode* CreateRenderNode(MarkdownRenderNodeOwner* owner) override;
  bool ForceAddTruncation() override;
  void ComputeColumnWidths(std::vector<float>& widths, float max_width) const;

  int32_t visible_row_count_{0};
  int32_t column_count_{0};
  MarkdownTextOverflow text_overflow_{MarkdownTextOverflow::kClip};
  float min_width_{0};
};

}  // namespace serval::markdown

#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_TABLE_H_
