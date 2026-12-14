// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_NODE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_NODE_H_

#include <cstddef>
#include <cstdint>

#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_node.h"

namespace serval::markdown {

enum class LayoutNodeType : uint8_t {
  kBlock,
  kListItem,
  kQuote,
  kTable,
  kTableRow,
  kTableCell,
  kParagraph,
  kText,
  kPlaceholder,
  kSplit,
};

// Only MarkdownLayoutTree can change the links. Node IDs are local to one tree.
class LayoutNode : private MarkdownNode {
 public:
  LayoutNode(const LayoutNode&) = delete;
  LayoutNode& operator=(const LayoutNode&) = delete;
  ~LayoutNode() override = default;

  LayoutNodeType GetType() const { return type_; }
  bool IsInline() const {
    return type_ == LayoutNodeType::kText ||
           type_ == LayoutNodeType::kPlaceholder;
  }
  MarkdownSyntaxType GetSyntaxType() const { return syntax_type_; }
  size_t GetId() const { return id_; }
  // Zero-based position among siblings.
  int32_t GetIndexInParent() const { return index_in_parent_; }
  Range GetSourceRange() const { return source_range_; }
  void SetSourceRange(Range range) { source_range_ = range; }

  using MarkdownNode::GetChildCount;
  LayoutNode* GetParent() { return static_cast<LayoutNode*>(parent_); }
  const LayoutNode* GetParent() const {
    return static_cast<const LayoutNode*>(parent_);
  }
  LayoutNode* GetPrevious() { return static_cast<LayoutNode*>(previous_); }
  const LayoutNode* GetPrevious() const {
    return static_cast<const LayoutNode*>(previous_);
  }
  LayoutNode* GetNext() { return static_cast<LayoutNode*>(next_); }
  const LayoutNode* GetNext() const {
    return static_cast<const LayoutNode*>(next_);
  }
  LayoutNode* GetFirstChild() { return static_cast<LayoutNode*>(first_child_); }
  const LayoutNode* GetFirstChild() const {
    return static_cast<const LayoutNode*>(first_child_);
  }
  LayoutNode* GetLastChild() { return static_cast<LayoutNode*>(last_child_); }
  const LayoutNode* GetLastChild() const {
    return static_cast<const LayoutNode*>(last_child_);
  }

 protected:
  explicit LayoutNode(LayoutNodeType type, MarkdownSyntaxType syntax_type =
                                               MarkdownSyntaxType::kUndefined)
      : type_(type), syntax_type_(syntax_type) {}

 private:
  friend class MarkdownLayoutTree;

  LayoutNodeType type_;
  MarkdownSyntaxType syntax_type_;
  size_t id_{0};
  int32_t index_in_parent_{0};
  Range source_range_{};
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_NODE_H_
