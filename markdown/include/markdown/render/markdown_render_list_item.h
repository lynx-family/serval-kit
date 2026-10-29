// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_LIST_ITEM_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_LIST_ITEM_H_
#include <memory>
#include "markdown/render/markdown_render_node.h"
namespace serval::markdown {
class MarkdownRenderListItem : public MarkdownRenderNode {
 public:
  MarkdownRenderListItem(std::shared_ptr<MarkdownDrawable> marker,
                         PointF offset);
  ~MarkdownRenderListItem() override;

 protected:
  void OnRender(RenderParams params) override;

 private:
  std::shared_ptr<MarkdownDrawable> marker_;
  PointF marker_offset_;
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_LIST_ITEM_H_
