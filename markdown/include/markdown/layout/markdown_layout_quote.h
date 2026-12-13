// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_QUOTE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_QUOTE_H_

#include "markdown/layout/markdown_layout_block.h"
#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_definition.h"

namespace serval::markdown {

class LayoutQuote final : public LayoutBlock {
 public:
  LayoutQuote()
      : LayoutBlock(LayoutNodeType::kQuote, MarkdownSyntaxType::kQuote) {}

  float indent_{0};
  MarkdownQuoteBorderLineStyle line_style_{};

  void ApplyRenderStyle(RenderBlock& block) const override;

 protected:
  bool NeedsRenderBlock() const override;
  LayoutEdges ContentInsets() const override;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_QUOTE_H_
