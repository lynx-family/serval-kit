// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_PARSER_MARKDOWN_PARSER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PARSER_MARKDOWN_PARSER_H_

#include <memory>
#include <string>
#include "markdown/utils/markdown_marco.h"
namespace serval::markdown {
class MarkdownDomNode;
class L_EXPORT MarkdownParser {
 public:
  virtual ~MarkdownParser() = default;
  // Keep placeholder nodes and their replacement data valid while this parser
  // is alive. Markdown retains it until layout resolves the replacements.
  virtual MarkdownDomNode* Parse(std::string_view source, void* ud) = 0;
};
class L_EXPORT MarkdownParserProvider {
 public:
  virtual ~MarkdownParserProvider() = default;
  virtual std::unique_ptr<MarkdownParser> CreateParser() = 0;
  static void RegisterParserProvider(const std::string& name,
                                     MarkdownParserProvider* parser);
};
}  // namespace serval::markdown

#endif  // MARKDOWN_INCLUDE_MARKDOWN_PARSER_MARKDOWN_PARSER_H_
