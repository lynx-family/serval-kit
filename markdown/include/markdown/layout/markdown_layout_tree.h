// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_TREE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_TREE_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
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

  void SetTruncationViewId(const std::string& id) { truncation_view_id_ = id; }
  void SetTypewriterCursorStyle(
      const MarkdownTypewriterCursorStylePart& style) {
    cursor_style_ = style;
  }
  const LayoutBox& Layout(const LayoutConstraints& constraints);
  // One string per laid-out paragraph line, including lines inside table cells.
  std::vector<std::string> GetLineTexts() const;
  // Page height for a drawn or predicted prefix, before or after Align.
  // A visible cursor follows the next character's line or table row.
  float GetHeightByCharCount(int32_t char_count, bool has_cursor = false);
  float GetTypewriterHeight(const MarkdownRenderTree::TypewriterFrame& frame) {
    return GetHeightByCharCount(frame.max_char_count_,
                                frame.cursor_ != nullptr);
  }
  // Block views start at the document origin, before the root's margins.
  void Align(PointF origin = {});
  // Supply the full parser input and its ID for this render result.
  std::unique_ptr<MarkdownRenderTree> BuildRenderTree(
      std::string_view source_content = {},
      std::string_view source_content_id = {}) const;

  // The builder supplies a valid parent from this tree for the child type.
  template <typename T, typename... Args>
  T* AppendChild(LayoutNode* parent, Args&&... args) {
    auto node = std::make_unique<T>(std::forward<Args>(args)...);
    auto* child = node.get();
    AppendNode(*parent, std::move(node));
    return child;
  }

  // During construction, undo the last append without renumbering siblings.
  void RemoveLastLeaf();

 private:
  void AppendNode(LayoutNode& parent, std::unique_ptr<LayoutNode> node);
  void CollectLineTexts(const LayoutBlock& block,
                        std::vector<std::string>& lines) const;
  void CollectLineBottoms(const LayoutBlock& block, float parent_top);

  struct LineBottom {
    int32_t char_end_;
    float bottom_;
  };

  std::vector<std::unique_ptr<LayoutNode>> nodes_;
  std::vector<LineBottom> line_bottoms_;
  SizeF page_limit_;
  std::string truncation_view_id_;
  MarkdownTypewriterCursorStylePart cursor_style_{};
  std::shared_ptr<MarkdownDrawable> custom_cursor_;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_TREE_H_
