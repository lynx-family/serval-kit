// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_OWNER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_OWNER_H_

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

#include "markdown/render/markdown_render_node.h"

namespace serval::markdown {

// Publish this owner to the render thread. It owns every render node, including
// nodes not connected to the root; individual nodes only keep tree links.
class MarkdownRenderNodeOwner {
 public:
  MarkdownRenderNodeOwner() = default;
  ~MarkdownRenderNodeOwner() = default;
  MarkdownRenderNodeOwner(const MarkdownRenderNodeOwner&) = delete;
  MarkdownRenderNodeOwner& operator=(const MarkdownRenderNodeOwner&) = delete;

  template <typename T = MarkdownRenderNode, typename... Args>
  T* CreateNode(Args&&... args) {
    auto node = std::make_unique<T>(std::forward<Args>(args)...);
    auto* result = node.get();
    nodes_.push_back(std::move(node));
    return result;
  }

  // The root must be a node held by this owner.
  void SetRoot(MarkdownRenderNode* root) { root_ = root; }
  MarkdownRenderNode* GetRoot() const { return root_; }
  std::size_t GetNodeCount() const { return nodes_.size(); }
  void Clear() {
    root_ = nullptr;
    nodes_.clear();
  }

 private:
  std::vector<std::unique_ptr<MarkdownRenderNode>> nodes_;
  MarkdownRenderNode* root_{nullptr};
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_OWNER_H_
