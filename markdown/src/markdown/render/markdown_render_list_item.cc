// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_list_item.h"
#include "markdown/element/markdown_drawable.h"

#include <memory>
#include <utility>

namespace serval::markdown {
MarkdownRenderListItem::MarkdownRenderListItem(
    std::shared_ptr<MarkdownDrawable> marker, PointF offset)
    : marker_(std::move(marker)), marker_offset_(offset) {}
MarkdownRenderListItem::~MarkdownRenderListItem() = default;
void MarkdownRenderListItem::OnRender(DrawParams params) {
  DrawBackground(params);
  DrawBorder(params);
  DrawAttachments(params, AttachmentLayer::kBackground);
  if (marker_ != nullptr) {
    marker_->Draw(params.canvas, marker_offset_.x_, marker_offset_.y_);
  }
  DrawChildren(params);
  DrawAttachments(params, AttachmentLayer::kForeGround);
}

}  // namespace serval::markdown
