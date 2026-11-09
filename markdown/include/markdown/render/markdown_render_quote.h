// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_QUOTE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_QUOTE_H_
#include <memory>
#include <utility>
#include "markdown/render/markdown_render_node.h"
#include "markdown/style/markdown_style.h"
namespace serval::markdown {
class MarkdownRenderQuote : public MarkdownRenderNode {
 public:
  void SetQuoteBorderLineStyle(MarkdownQuoteBorderLineStyle style) {
    line_style_ = style;
  }
  const MarkdownQuoteBorderLineStyle& GetQuoteBorderLineStyle() const {
    return line_style_;
  }
  // Overrides the simple quote border with a decoration of the quote's box.
  // Supports attachment gradients, dash lengths and calculated insets. Pass
  // nullptr to restore the simple line style. Character range/layer are unused.
  void SetQuoteBorderAttachment(
      std::unique_ptr<MarkdownTextAttachment> attachment) {
    border_attachment_ = std::move(attachment);
  }
  const MarkdownTextAttachment* GetQuoteBorderAttachment() const {
    return border_attachment_.get();
  }

 protected:
  void OnRender(DrawParams params) override;

 private:
  void DrawQuoteLine(const DrawParams& params) const;
  MarkdownQuoteBorderLineStyle line_style_{};
  std::unique_ptr<MarkdownTextAttachment> border_attachment_;
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_QUOTE_H_
