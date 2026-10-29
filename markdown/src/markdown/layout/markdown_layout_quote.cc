// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_quote.h"
#include "markdown/render/markdown_render_node_owner.h"
#include "markdown/render/markdown_render_quote.h"

#include <memory>

namespace serval::markdown {
MarkdownLayoutQuote::MarkdownLayoutQuote(MarkdownContext* context)
    : MarkdownLayoutNode(context) {}
MarkdownLayoutQuote::~MarkdownLayoutQuote() = default;
MarkdownRenderNode* MarkdownLayoutQuote::CreateRenderNode(
    MarkdownRenderNodeOwner* owner) {
  return owner->CreateNode<MarkdownRenderQuote>();
}

}  // namespace serval::markdown
