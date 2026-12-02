// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_PARSER_MARKDOWN_SOURCE_MAP_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PARSER_MARKDOWN_SOURCE_MAP_H_

#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_marco.h"

namespace serval::markdown {

enum class MarkdownSyntaxType : uint8_t {
  kUndefined = 0,
  kSource,
  kParagraph,
  kUnorderedList,
  kOrderedList,
  kCodeBlock,
  kQuote,
  kTable,
  kSplit,
};

// Full-document metadata. Both ranges use absolute character offsets and
// exclusive ends. Append text runs in order in both coordinate systems.
class L_EXPORT MarkdownSourceMap {
 public:
  enum class Boundary { kInclusive, kExclusive };
  void AddMapping(Range source, Range parsed) {
    mappings_.push_back({source, parsed});
  }
  int32_t MarkdownOffsetToCharOffset(
      int32_t offset, Boundary boundary = Boundary::kInclusive) const;
  int32_t CharOffsetToMarkdownOffset(
      int32_t offset, Boundary boundary = Boundary::kInclusive) const;
  Range MarkdownRangeToCharRange(Range source) const;

  void AddSyntaxRange(MarkdownSyntaxType type, Range source);
  std::vector<Range> GetSyntaxSourceRanges(std::string_view tag) const;
  static MarkdownSyntaxType TagToSyntaxType(std::string_view tag);

 private:
  struct Mapping {
    Range source;
    Range parsed;
  };
  int32_t MapOffset(int32_t offset, Boundary boundary, Range Mapping::*from,
                    Range Mapping::*to) const;
  std::vector<Mapping> mappings_;
  std::vector<std::pair<MarkdownSyntaxType, Range>> syntax_ranges_;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_PARSER_MARKDOWN_SOURCE_MAP_H_
