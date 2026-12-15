// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_tree.h"

#include <memory>
#include <utility>

namespace serval::markdown {

MarkdownRenderTree::MarkdownRenderTree(SizeF size)
    : MarkdownRenderTree(RectF::MakeWH(size.width_, size.height_)) {}

MarkdownRenderTree::MarkdownRenderTree(const RectF& root_rect, Range char_range,
                                       PointF origin) {
  nodes_.push_back(
      std::make_unique<RenderBlock>(root_rect, char_range, origin));
}

void MarkdownRenderTree::AppendNode(RenderBlock& parent,
                                    std::unique_ptr<RenderNode> node) {
  node->id_ = nodes_.size();
  node->page_origin_ += parent.GetPageOrigin();
  parent.AppendChild(node.get());
  nodes_.push_back(std::move(node));
}

}  // namespace serval::markdown
