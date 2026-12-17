// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_tree.h"

#include <algorithm>
#include <utility>

#include "markdown/element/markdown_context.h"
#include "markdown/parser/markdown_resource_loader.h"

namespace serval::markdown {

MarkdownLayoutTree::MarkdownLayoutTree() {
  nodes_.push_back(std::make_unique<LayoutBlock>(MarkdownSyntaxType::kSource));
}

const LayoutBox& MarkdownLayoutTree::Layout(
    const LayoutConstraints& constraints) {
  page_limit_ = {constraints.width_, constraints.height_};
  auto limits = constraints;
  limits.block_view_width_ = constraints.width_;
  if (!truncation_view_id_.empty()) {
    limits.truncation_view_id_ = truncation_view_id_.c_str();
  }
  const auto& box = GetRoot()->Layout(limits);
  custom_cursor_.reset();
  if (!cursor_style_.custom_cursor_.empty()) {
    if (auto* loader = limits.context_->GetResourceLoader()) {
      custom_cursor_ = loader->LoadInlineView(
          cursor_style_.custom_cursor_.c_str(), limits.width_, limits.height_);
      if (custom_cursor_) {
        custom_cursor_->Measure({.width_ = limits.width_,
                                 .width_mode_ = tttext::LayoutMode::kAtMost});
      }
    }
  }
  return box;
}

void MarkdownLayoutTree::Align(PointF origin) {
  GetRoot()->Align(origin);
}

std::unique_ptr<MarkdownRenderTree> MarkdownLayoutTree::BuildRenderTree(
    std::string_view source_content, std::string_view source_content_id) const {
  const auto* root = GetRoot();
  const auto& box = root->GetLayoutBox();
  auto tree = std::make_unique<MarkdownRenderTree>(
      box.border_rect_, root->GetCharRange(), root->GetOrigin(), source_content,
      source_content_id);
  tree->SetTypewriterCursor(cursor_style_, custom_cursor_);
  if (!box.placed_) {
    return tree;
  }
  auto& render_root = *tree->GetRoot();
  root->ApplyRenderStyle(render_root);
  render_root.content_width_ = box.scroll_width_;
  render_root.clip_to_viewport_ = box.overflow_;

  struct Frame {
    const LayoutNode* next;
    RenderBlock& parent;
    PointF offset;
  };
  std::vector<Frame> stack{{root->GetFirstChild(), render_root, {}}};
  while (!stack.empty()) {
    auto& frame = stack.back();
    if (!frame.next) {
      stack.pop_back();
      continue;
    }
    const auto* block = static_cast<const LayoutBlock*>(frame.next);
    frame.next = block->GetNext();
    if (!block->GetLayoutBox().placed_) {
      continue;
    }
    auto offset = frame.offset;
    auto* child_parent = block->AppendRenderNode(*tree, frame.parent, offset);
    if (child_parent && block->GetFirstChild()) {
      stack.push_back({block->GetFirstChild(), *child_parent, offset});
    }
  }
  if (render_root.clip_to_viewport_) {
    // The page starts before the root margins. Block views span its full width.
    const auto& rect = box.border_rect_;
    const float width = box.has_block_view_
                            ? page_limit_.width_
                            : std::min(rect.GetRight(), page_limit_.width_);
    render_root.viewport_rect_ = {
        -rect.GetLeft(), -rect.GetTop(), width,
        std::min(rect.GetBottom(), page_limit_.height_)};
  }
  return tree;
}

void MarkdownLayoutTree::AppendNode(LayoutNode& parent,
                                    std::unique_ptr<LayoutNode> node) {
  node->id_ = nodes_.size();
  node->index_in_parent_ = parent.GetChildCount();
  nodes_.push_back(std::move(node));
  parent.AppendChild(nodes_.back().get());
}

}  // namespace serval::markdown
