// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_tree.h"

#include <algorithm>
#include <cassert>
#include <utility>

#include "markdown/element/markdown_context.h"
#include "markdown/parser/markdown_resource_loader.h"
#include "markdown/utils/markdown_paragraph_text.h"

namespace serval::markdown {

MarkdownLayoutTree::MarkdownLayoutTree() {
  nodes_.push_back(std::make_unique<LayoutBlock>(MarkdownSyntaxType::kSource));
}

const LayoutBox& MarkdownLayoutTree::Layout(
    const LayoutConstraints& constraints) {
  line_bottoms_.clear();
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

std::vector<std::string> MarkdownLayoutTree::GetLineTexts() const {
  std::vector<std::string> lines;
  lines.reserve(GetRoot()->GetLayoutBox().line_count_);
  CollectLineTexts(*GetRoot(), lines);
  for (auto& line : lines) {
    TrimLineBreaks(&line);
  }
  return lines;
}

void MarkdownLayoutTree::CollectLineTexts(
    const LayoutBlock& block, std::vector<std::string>& lines) const {
  const auto count = block.GetLayoutBox().line_count_;
  if (count == 0) {
    return;
  }
  if (block.GetType() == LayoutNodeType::kParagraph) {
    const auto& paragraph = static_cast<const LayoutParagraph&>(block);
    auto object = paragraph.objects_.begin();
    uint32_t start = 0;
    for (int32_t i = 0; i < count; ++i) {
      const auto end = paragraph.region_->GetLine(i)->GetEndCharPos();
      lines.push_back(ReadParagraphText(*paragraph.paragraph_, start, end,
                                        object, paragraph.objects_.end()));
      start = end;
    }
    return;
  }
  const auto first = lines.size();
  for (auto* child = block.GetFirstChild(); child; child = child->GetNext()) {
    CollectLineTexts(*static_cast<const LayoutBlock*>(child), lines);
  }
  if (block.GetType() == LayoutNodeType::kListItem && first < lines.size()) {
    const auto& item = static_cast<const LayoutListItem&>(block);
    if (item.HasVisibleMarker()) {
      lines[first].insert(0, item.marker_->GetAltText());
    }
  }
}

void MarkdownLayoutTree::CollectLineBottoms(const LayoutBlock& block,
                                            float parent_top) {
  const auto& box = block.GetLayoutBox();
  const auto range = box.char_range_;
  if (range.start_ == range.end_) {
    return;
  }
  // A table reveals the entire row as soon as its first character is drawn.
  if (block.GetType() == LayoutNodeType::kTableRow) {
    line_bottoms_.push_back(
        {range.end_, parent_top + box.border_rect_.GetBottom()});
    return;
  }
  const float top = parent_top + box.border_rect_.GetTop();
  if (block.GetType() == LayoutNodeType::kParagraph) {
    const auto& paragraph = static_cast<const LayoutParagraph&>(block);
    const float content_top = top + box.content_rect_.GetTop();
    for (int32_t i = 0; i < box.line_count_; ++i) {
      const auto* line = paragraph.region_->GetLine(i);
      const auto end =
          range.start_ + static_cast<int32_t>(line->GetEndCharPos());
      line_bottoms_.push_back({end, content_top + line->GetLineBottom()});
    }
    return;
  }
  for (auto* child = block.GetFirstChild(); child; child = child->GetNext()) {
    CollectLineBottoms(*static_cast<const LayoutBlock*>(child), top);
  }
}

float MarkdownLayoutTree::GetHeightByCharCount(int32_t char_count,
                                               bool has_cursor) {
  const auto& box = GetRoot()->GetLayoutBox();
  if (char_count >= box.char_range_.end_) {
    return box.border_rect_.GetBottom();
  }
  if (char_count <= 0) {
    return 0;
  }
  // Looking ahead to the last character must not include trailing padding.
  if (has_cursor) {
    ++char_count;
  }
  // Skip indexing for static documents. Current and prefetched steps share
  // the same final line ends, including any change made by truncation.
  if (line_bottoms_.empty()) {
    line_bottoms_.reserve(box.line_count_);
    CollectLineBottoms(*GetRoot(), 0);
  }
  const auto line =
      std::lower_bound(line_bottoms_.begin(), line_bottoms_.end(), char_count,
                       [](const LineBottom& line, int32_t count) {
                         return line.char_end_ < count;
                       });
  // A clipped last line can extend beyond the measured page.
  return box.overflow_ ? std::min(line->bottom_, box.border_rect_.GetBottom())
                       : line->bottom_;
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
  tree->ApplyRootStyle(*root);
  return tree;
}

void MarkdownLayoutTree::AppendNode(LayoutNode& parent,
                                    std::unique_ptr<LayoutNode> node) {
  node->id_ = nodes_.size();
  node->index_in_parent_ = parent.GetChildCount();
  nodes_.push_back(std::move(node));
  parent.AppendChild(nodes_.back().get());
}

void MarkdownLayoutTree::RemoveLastLeaf() {
  auto* leaf = nodes_.back().get();
  assert(leaf != GetRoot() && !leaf->GetFirstChild());
  leaf->GetParent()->RemoveChild(leaf);
  nodes_.pop_back();
}

}  // namespace serval::markdown
