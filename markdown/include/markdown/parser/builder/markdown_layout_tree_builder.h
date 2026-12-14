// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_PARSER_BUILDER_MARKDOWN_LAYOUT_TREE_BUILDER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PARSER_BUILDER_MARKDOWN_LAYOUT_TREE_BUILDER_H_

#include <cstdint>
#include <memory>
#include <string>

#include "markdown/layout/markdown_layout_tree.h"
#include "markdown/parser/markdown_dom_node.h"

namespace serval::markdown {

class L_EXPORT MarkdownLayoutTreeBuilder {
 public:
  // The caller keeps the DOM alive during Build and replacement data alive
  // through every layout pass. A placeholder without data uses the DOM node
  // itself as its replacement data.
  static std::unique_ptr<MarkdownLayoutTree> Build(
      MarkdownDomNode* root, const MarkdownStyle& style,
      MarkdownContext* context = nullptr);

  static LayoutSplit* AppendSplit(MarkdownLayoutTree& tree, LayoutNode* parent,
                                  const MarkdownSplitStyle& style);

  // Inline nodes inherit the paragraph default unless a run style is supplied.
  static LayoutText* AppendText(MarkdownLayoutTree& tree,
                                LayoutParagraph* paragraph, std::string text,
                                const tttext::Style* style = nullptr);
  static LayoutPlaceholder* AppendPlaceholder(
      MarkdownLayoutTree& tree, LayoutParagraph* paragraph,
      LayoutPlaceholder::Payload payload, std::string alt_text = {},
      const tttext::Style* style = nullptr);

 private:
  friend class MarkdownLayoutInlineBuilder;

  struct BlockFrame;

  MarkdownLayoutTreeBuilder(MarkdownLayoutTree& tree,
                            const MarkdownStyle& style,
                            MarkdownContext* context);

  void BuildBlocks(MarkdownDomNode* root);
  LayoutQuote* AppendQuote(LayoutBlock* parent);
  void EnterList(BlockFrame& frame, const MarkdownDomList& list);
  LayoutListItem* AppendListItem(const BlockFrame& frame,
                                 const MarkdownDomListItem& item);

  void BuildParagraph(LayoutBlock* parent, const MarkdownDomNode& node,
                      const MarkdownBaseStylePart& inherited);
  void ApplyParagraphTag(const MarkdownDomHtmlNode& html,
                         LayoutParagraph& paragraph) const;
  void ApplyStandaloneStyle(
      LayoutParagraph& paragraph, const MarkdownBaseStylePart& base,
      const MarkdownBlockStylePart& block,
      const MarkdownBorderStylePart& border,
      const MarkdownBackgroundStylePart& background) const;
  void BuildBlockPlaceholder(LayoutBlock* parent, MarkdownDomNode& node,
                             const MarkdownBaseStylePart& base);
  void BuildTable(LayoutBlock* parent, const MarkdownDomTable& table);

  void ApplyParagraphStyle(const MarkdownBaseStylePart& base,
                           LayoutParagraph& paragraph) const;
  void ApplyParagraphStyle(const MarkdownBaseStylePart& base,
                           tttext::ParagraphStyle& paragraph,
                           bool include_background = false) const;
  void ApplyTextStyle(const MarkdownBaseStylePart& base, tttext::Style& text,
                      bool include_background = true) const;

  MarkdownLayoutTree& tree_;
  const MarkdownStyle& style_;
  MarkdownContext* context_;

  // Preorder DOM index used by replacement views. Synthetic layout nodes
  // and structural table rows and cells do not advance it.
  int32_t node_id_{0};
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_PARSER_BUILDER_MARKDOWN_LAYOUT_TREE_BUILDER_H_
