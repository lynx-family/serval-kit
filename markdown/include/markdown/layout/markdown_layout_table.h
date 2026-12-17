// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_TABLE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_TABLE_H_

#include <vector>

#include "markdown/layout/markdown_layout_block.h"
#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_definition.h"

namespace serval::markdown {

class LayoutTable : public LayoutBlock {
 public:
  LayoutTable()
      : LayoutBlock(LayoutNodeType::kTable, MarkdownSyntaxType::kTable) {}

  std::vector<MarkdownTextAlign> column_aligns_;
  MarkdownTextOverflow text_overflow_{MarkdownTextOverflow::kClip};

  void ApplyRenderStyle(RenderBlock& block) const override;

 protected:
  void LayoutChildren(LayoutContent& content, const LayoutConstraints& limits,
                      const LayoutEdges& insets) override;

 private:
  friend class LayoutTableRow;
  // Final column widths include cell padding and borders.
  std::vector<float> column_widths_;
};

class LayoutTableRow final : public LayoutBlock {
 public:
  explicit LayoutTableRow(bool is_header = false)
      : LayoutBlock(LayoutNodeType::kTableRow), is_header_(is_header) {}

  bool IsHeader() const { return is_header_; }

 protected:
  bool NeedsRenderBlock() const override { return true; }
  void LayoutChildren(LayoutContent& content, const LayoutConstraints& limits,
                      const LayoutEdges& insets) override;

 private:
  bool is_header_;
};

class LayoutTableCell final : public LayoutBlock {
 public:
  LayoutTableCell() : LayoutBlock(LayoutNodeType::kTableCell) {}

  MarkdownTextAlign align_{MarkdownTextAlign::kUndefined};
  MarkdownVerticalAlign vertical_align_{MarkdownVerticalAlign::kCenter};

  float GetMaxIntrinsicWidth(LayoutConstraints limits);

 protected:
  // Hit testing and text extraction use cell boundaries even without paint.
  bool NeedsRenderBlock() const override { return true; }
  void LayoutChildren(LayoutContent& content, const LayoutConstraints& limits,
                      const LayoutEdges& insets) override;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_TABLE_H_
