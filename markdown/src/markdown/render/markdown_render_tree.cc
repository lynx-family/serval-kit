// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_tree.h"

#include <memory>
#include <utility>

#include "markdown/element/markdown_drawable.h"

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
  if (node->GetType() == RenderNodeType::kParagraph) {
    const auto* paragraph = static_cast<const RenderParagraph*>(node.get());
    if (paragraph->GetTruncationView()) {
      truncation_paragraph_ = paragraph;
    }
  }
  parent.AppendChild(node.get());
  nodes_.push_back(std::move(node));
}

void MarkdownRenderTree::UpdateTruncationBounds(int32_t max_char_count) const {
  if (!truncation_paragraph_) {
    return;
  }
  const auto& view = *truncation_paragraph_->GetTruncationView();
  RectF bounds;
  if (max_char_count >= truncation_paragraph_->GetCharRange().end_) {
    const auto origin = truncation_paragraph_->GetPageOrigin();
    bounds = view.rect_;
    bounds.Offset(origin.x_, origin.y_);
  }
  view.drawable_->SetBounds(bounds);
}

}  // namespace serval::markdown
