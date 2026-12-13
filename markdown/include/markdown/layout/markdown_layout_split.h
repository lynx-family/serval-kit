// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_SPLIT_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_SPLIT_H_

#include "markdown/layout/markdown_layout_block.h"
#include "markdown/style/markdown_style.h"

namespace serval::markdown {

class LayoutSplit final : public LayoutBlock {
 public:
  LayoutSplit()
      : LayoutBlock(LayoutNodeType::kSplit, MarkdownSyntaxType::kSplit) {}

  MarkdownLineStylePart line_style_{0, 0, 0, 0, MarkdownLineType::kSolid};

  void ApplyRenderStyle(RenderBlock& block) const override;

 protected:
  bool NeedsRenderBlock() const override;
  LayoutContent MeasureContent(const LayoutConstraints& limits) override;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_SPLIT_H_
