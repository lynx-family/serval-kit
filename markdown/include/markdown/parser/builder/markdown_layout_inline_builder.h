// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_PARSER_BUILDER_MARKDOWN_LAYOUT_INLINE_BUILDER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PARSER_BUILDER_MARKDOWN_LAYOUT_INLINE_BUILDER_H_

#include <cstdint>
#include <string>
#include <string_view>

#include "markdown/layout/markdown_layout_inline.h"
#include "markdown/parser/markdown_dom_node.h"

namespace serval::markdown {

class LayoutParagraph;
class MarkdownLayoutTreeBuilder;

// One instance per paragraph. Character offsets are local to the paragraph,
// while replacement IDs follow the tree builder's DOM traversal.
class MarkdownLayoutInlineBuilder {
 public:
  MarkdownLayoutInlineBuilder(MarkdownLayoutTreeBuilder& builder,
                              LayoutParagraph* paragraph);

  void Build(const MarkdownDomNode& parent);
  void Build(const MarkdownDomNode& parent, const tttext::Style& text);
  void AppendFormulaOrReplacement(MarkdownDomNode& node, tttext::Style style,
                                  bool is_block);

 private:
  struct InlineFrame;

  void Advance(Range source, int32_t count);
  void AppendTextRun(std::string_view text, Range range,
                     const tttext::Style& style);
  void AppendObject(const MarkdownDomNode& node, const tttext::Style& style,
                    LayoutPlaceholder::Payload payload,
                    std::string alt_text = {});
  LayoutPlaceholder::Payload ImagePayload(const MarkdownDomImage& image,
                                          const tttext::Style& run_style) const;
  void AppendReference(const MarkdownDomNode& node, tttext::Style style);
  void AppendSpace(float width, const tttext::Style& style);

  void FinishScope(InlineFrame& frame);
  void ApplyInlineStyle(const MarkdownDomNode& node, InlineFrame& frame);
  void ApplyHtmlStyle(const MarkdownDomHtmlNode& html, InlineFrame& frame);
  template <typename T>
  void ApplyBox(InlineFrame& frame, const T& source,
                const MarkdownBackgroundStylePart* background = nullptr);

  MarkdownLayoutTreeBuilder& builder_;
  LayoutParagraph* paragraph_;
  int32_t offset_{0};
  LayoutText* last_text_{nullptr};
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_PARSER_BUILDER_MARKDOWN_LAYOUT_INLINE_BUILDER_H_
