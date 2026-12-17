// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_split.h"

#include "markdown/render/markdown_render_block.h"

namespace serval::markdown {

LayoutContent LayoutSplit::MeasureContent(const LayoutConstraints& limits) {
  if (!line_style_.IsEnabled()) {
    return {};
  }
  // A separator occupies its full stroke width or is omitted at truncation.
  if (line_style_.width_ > limits.height_) {
    return {0, 0, 0, true};
  }
  return {.width_ = limits.width_,
          .height_ = line_style_.width_,
          .last_text_overflow_ = MarkdownTextOverflow::kClip};
}

bool LayoutSplit::NeedsRenderBlock() const {
  return LayoutBlock::NeedsRenderBlock() ||
         RenderBlock::CanDrawLine(GetLayoutBox().content_rect_.GetWidth(),
                                  line_style_);
}

void LayoutSplit::ApplyRenderStyle(RenderBlock& block) const {
  LayoutBlock::ApplyRenderStyle(block);
  const auto& content = GetLayoutBox().content_rect_;
  const float y = content.GetTop() + content.GetHeight() / 2;
  block.AddLineAttachment({content.GetLeft(), y}, {content.GetRight(), y},
                          line_style_);
}

}  // namespace serval::markdown
