// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_quote.h"

#include "markdown/render/markdown_render_block.h"

namespace serval::markdown {

LayoutEdges LayoutQuote::ContentInsets() const {
  auto insets = LayoutBlock::ContentInsets();
  insets.left_ += indent_;
  return insets;
}

bool LayoutQuote::NeedsRenderBlock() const {
  return LayoutBlock::NeedsRenderBlock() ||
         RenderBlock::CanDrawLine(GetLayoutBox().border_rect_.GetHeight(),
                                  line_style_.line_);
}

void LayoutQuote::ApplyRenderStyle(RenderBlock& block) const {
  LayoutBlock::ApplyRenderStyle(block);
  const auto& line = line_style_.line_;
  const float x = line.width_ / 2;
  block.AddLineAttachment({x, 0}, {x, block.GetRect().GetHeight()}, line);
}

}  // namespace serval::markdown
