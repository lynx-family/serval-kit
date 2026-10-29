// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_NODE_OWNER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_NODE_OWNER_H_

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

#include "markdown/layout/markdown_layout_node.h"

namespace serval::markdown {

// Layout-thread ownership. Tree links do not own nodes, so removing a child
// leaves it alive until Clear() or owner destruction.
class MarkdownLayoutNodeOwner {
 public:
  MarkdownLayoutNodeOwner() = default;
  ~MarkdownLayoutNodeOwner() = default;
  MarkdownLayoutNodeOwner(const MarkdownLayoutNodeOwner&) = delete;
  MarkdownLayoutNodeOwner& operator=(const MarkdownLayoutNodeOwner&) = delete;

  template <typename T = MarkdownLayoutNode, typename... Args>
  T* CreateNode(Args&&... args) {
    auto node = std::make_unique<T>(std::forward<Args>(args)...);
    auto* result = node.get();
    nodes_.push_back(std::move(node));
    return result;
  }

  // The root must be a node held by this owner.
  void SetRoot(MarkdownLayoutNode* root) { root_ = root; }
  MarkdownLayoutNode* GetRoot() const { return root_; }
  std::size_t GetNodeCount() const { return nodes_.size(); }
  void Clear() {
    root_ = nullptr;
    nodes_.clear();
  }

 private:
  std::vector<std::unique_ptr<MarkdownLayoutNode>> nodes_;
  MarkdownLayoutNode* root_{nullptr};
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_NODE_OWNER_H_
