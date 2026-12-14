// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_PARSER_EMBED_MARKDOWN_PARSER_DISCOUNT_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PARSER_EMBED_MARKDOWN_PARSER_DISCOUNT_H_

#include <memory>
#include <string_view>

#include "markdown/parser/markdown_dom_node.h"
#include "markdown/parser/markdown_parser.h"
#include "markdown/utils/markdown_definition.h"

namespace serval::markdown {

class L_EXPORT MarkdownParserDiscount final : public MarkdownParser {
 public:
  explicit MarkdownParserDiscount(bool enable_syntax_completion = false)
      : MarkdownParserDiscount(SourceType::kMarkdown,
                               enable_syntax_completion) {}
  explicit MarkdownParserDiscount(SourceType source_type,
                                  bool enable_syntax_completion = false)
      : source_type_(source_type),
        enable_syntax_completion_(enable_syntax_completion) {}

  // The parser owns the source root and all descendants until the next Parse
  // or destruction. Source ranges are half-open Unicode code point offsets.
  MarkdownDomNode* Parse(std::string_view source, void* ud = nullptr) override;

 private:
  SourceType source_type_;
  bool enable_syntax_completion_;
  std::unique_ptr<MarkdownDomTree> tree_;
};

}  // namespace serval::markdown

#endif  // MARKDOWN_INCLUDE_MARKDOWN_PARSER_EMBED_MARKDOWN_PARSER_DISCOUNT_H_
