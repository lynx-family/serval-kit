// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_TREE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_TREE_H_

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "markdown/layout/markdown_layout_block.h"
#include "markdown/layout/markdown_layout_inline.h"
#include "markdown/layout/markdown_layout_list_item.h"
#include "markdown/layout/markdown_layout_node.h"
#include "markdown/layout/markdown_layout_paragraph.h"
#include "markdown/layout/markdown_layout_quote.h"
#include "markdown/layout/markdown_layout_split.h"
#include "markdown/layout/markdown_layout_table.h"
#include "markdown/render/markdown_render_tree.h"
#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_marco.h"

namespace serval::markdown {

// The pool owns every node, including the root. Appending never invalidates
// existing pointers, and destroying a deeply nested tree does not recurse.
class L_EXPORT MarkdownLayoutTree {
 public:
  MarkdownLayoutTree();
  MarkdownLayoutTree(const MarkdownLayoutTree&) = delete;
  MarkdownLayoutTree& operator=(const MarkdownLayoutTree&) = delete;

  LayoutBlock* GetRoot() { return static_cast<LayoutBlock*>(nodes_[0].get()); }
  const LayoutBlock* GetRoot() const {
    return static_cast<const LayoutBlock*>(nodes_[0].get());
  }
  size_t GetNodeCount() const { return nodes_.size(); }
  // Use an ID issued by this tree.
  const LayoutNode* GetNode(size_t id) const { return nodes_[id].get(); }

  const LayoutBox& Layout(const LayoutConstraints& constraints);
  std::unique_ptr<MarkdownRenderTree> BuildRenderTree() const;

  // The builder supplies a valid parent from this tree for the child type.
  template <typename T, typename... Args>
  T* AppendChild(LayoutNode* parent, Args&&... args) {
    auto node = std::make_unique<T>(std::forward<Args>(args)...);
    auto* child = node.get();
    AppendNode(*parent, std::move(node));
    return child;
  }

  LayoutSplit* AppendSplit(LayoutNode* parent, const MarkdownSplitStyle& style);
  LayoutText* AppendText(LayoutParagraph* paragraph, std::string text) {
    return AppendChild<LayoutText>(
        paragraph, paragraph->paragraph_style_.GetDefaultStyle(),
        std::move(text));
  }
  LayoutPlaceholder* AppendPlaceholder(LayoutParagraph* paragraph,
                                       LayoutPlaceholder::Payload payload,
                                       std::string alt_text = {}) {
    return AppendChild<LayoutPlaceholder>(
        paragraph, paragraph->paragraph_style_.GetDefaultStyle(),
        std::move(payload), std::move(alt_text));
  }

 private:
  void AppendNode(LayoutNode& parent, std::unique_ptr<LayoutNode> node);

  std::vector<std::unique_ptr<LayoutNode>> nodes_;
};

// The builder borrows the style while constructing one table. The nodes own
// their resolved values and can outlive both the builder and the style.
class LayoutTableBuilder {
 public:
  LayoutTableBuilder(MarkdownLayoutTree& tree, LayoutNode* parent,
                     const MarkdownStyle& style,
                     std::vector<MarkdownTextAlign> column_aligns = {});

  LayoutTable* GetTable() const { return table_; }
  LayoutTableRow* AppendRow(bool is_header = false);
  LayoutTableCell* AppendCell(
      LayoutTableRow* row,
      MarkdownTextAlign align = MarkdownTextAlign::kUndefined);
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
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_TREE_H_
