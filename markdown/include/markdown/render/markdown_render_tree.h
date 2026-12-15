// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_TREE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_TREE_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "markdown/render/markdown_render_block.h"
#include "markdown/render/markdown_render_node.h"
#include "markdown/render/markdown_render_paragraph.h"
#include "markdown/utils/markdown_marco.h"

namespace serval::markdown {

// One layout result. The pool owns nodes independently of their tree depth.
class L_EXPORT MarkdownRenderTree {
 public:
  explicit MarkdownRenderTree(SizeF size = {});
  explicit MarkdownRenderTree(const RectF& root_rect, Range char_range = {},
                              PointF origin = {});
  MarkdownRenderTree(const MarkdownRenderTree&) = delete;
  MarkdownRenderTree& operator=(const MarkdownRenderTree&) = delete;

  RenderBlock* GetRoot() { return static_cast<RenderBlock*>(nodes_[0].get()); }
  const RenderBlock* GetRoot() const {
    return static_cast<const RenderBlock*>(nodes_[0].get());
  }
  size_t GetNodeCount() const { return nodes_.size(); }
  const RenderNode* GetNode(size_t id) const { return nodes_[id].get(); }

  // Publish the native view even when a prefix skips its paragraph.
  void UpdateTruncationBounds(
      int32_t max_char_count = RenderNode::kAllChars) const;

  // Draw the first max_char_count laid-out characters without relayout.
  void Draw(tttext::ICanvasHelper* canvas, MarkdownContext* context,
            int32_t max_char_count = RenderNode::kAllChars) const {
    UpdateTruncationBounds(max_char_count);
    GetRoot()->Draw(canvas, context, max_char_count);
  }

  // Only blocks can contain children. Paragraphs own their inline runs.
  template <typename T, typename... Args>
  T* AppendChild(RenderBlock* parent, const RectF& rect, Args&&... args) {
    auto node = std::make_unique<T>(rect, std::forward<Args>(args)...);
    auto* child = node.get();
    AppendNode(*parent, std::move(node));
    return child;
  }

 private:
  void AppendNode(RenderBlock& parent, std::unique_ptr<RenderNode> node);

  std::vector<std::unique_ptr<RenderNode>> nodes_;
  const RenderParagraph* truncation_paragraph_{nullptr};
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_TREE_H_
