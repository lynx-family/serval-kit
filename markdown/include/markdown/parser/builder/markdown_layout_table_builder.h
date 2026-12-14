// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_PARSER_BUILDER_MARKDOWN_LAYOUT_TABLE_BUILDER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PARSER_BUILDER_MARKDOWN_LAYOUT_TABLE_BUILDER_H_

#include <vector>

#include "markdown/layout/markdown_layout_table.h"
#include "markdown/utils/markdown_textlayout_headers.h"

namespace serval::markdown {

class LayoutParagraph;
class MarkdownLayoutTree;

// The builder borrows the style while constructing one table. The nodes own
// their resolved values and can outlive both the builder and the style.
class MarkdownLayoutTableBuilder {
 public:
  MarkdownLayoutTableBuilder(MarkdownLayoutTree& tree, LayoutNode* parent,
                             const MarkdownStyle& style,
                             std::vector<MarkdownTextAlign> column_aligns = {});

  LayoutTable* GetTable() const { return table_; }

  LayoutTableRow* AppendRow(bool is_header = false);
  LayoutTableCell* AppendCell(
      LayoutTableRow* row,
      MarkdownTextAlign align = MarkdownTextAlign::kUndefined);
  LayoutTableCell* AppendCell(LayoutTableRow* row, MarkdownTextAlign align,
                              bool header);
  LayoutParagraph* AppendParagraph(LayoutTableCell* cell,
                                   const tttext::ParagraphStyle& style);

 private:
  MarkdownLayoutTree& tree_;
  const MarkdownStyle& style_;
  LayoutTable* table_;

  float row_top_width_{0};
  float row_bottom_width_{0};
  float cell_left_width_{0};
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_PARSER_BUILDER_MARKDOWN_LAYOUT_TABLE_BUILDER_H_
