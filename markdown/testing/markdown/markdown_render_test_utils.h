// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_TESTING_MARKDOWN_MARKDOWN_RENDER_TEST_UTILS_H_
#define MARKDOWN_TESTING_MARKDOWN_MARKDOWN_RENDER_TEST_UTILS_H_

#include <memory>
#include <unordered_map>

#include "markdown/layout/markdown_layout_node.h"
#include "markdown/render/markdown_render_node.h"
#include "markdown/render/markdown_render_node_owner.h"

namespace serval::markdown::testing {

// Test-only correspondence for asserting that the two trees evolve separately.
class RenderTreeForTest {
 public:
  void Reset() {
    nodes_.clear();
    owner_.reset();
  }
  void Take(MarkdownLayoutNode* layout,
            MarkdownLayoutNode::AlignParams params = {}) {
    nodes_.clear();
    owner_ = std::make_unique<MarkdownRenderNodeOwner>();
    layout->Align(params);
    Index(layout, layout->TakeRenderTree(owner_.get()));
  }
  MarkdownRenderNode* Get(MarkdownLayoutNode* layout) const {
    return nodes_.at(layout);
  }
  MarkdownRenderNode* Root() const { return owner_->GetRoot(); }

 private:
  void Index(MarkdownLayoutNode* layout, MarkdownRenderNode* render) {
    nodes_.emplace(layout, render);
    auto* render_child = render->GetFirstChild();
    for (auto* child = layout->GetFirstChild(); child != nullptr;
         child = child->GetNext()) {
      if (child->HasLayout()) {
        Index(child, render_child);
        render_child = render_child->GetNext();
      }
    }
  }
  std::unique_ptr<MarkdownRenderNodeOwner> owner_;
  std::unordered_map<MarkdownLayoutNode*, MarkdownRenderNode*> nodes_;
};

}  // namespace serval::markdown::testing
#endif  // MARKDOWN_TESTING_MARKDOWN_MARKDOWN_RENDER_TEST_UTILS_H_
