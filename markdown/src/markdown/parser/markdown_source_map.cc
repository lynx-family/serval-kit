// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/parser/markdown_source_map.h"

#include <algorithm>

namespace serval::markdown {

int32_t MarkdownSourceMap::MapOffset(int32_t offset, Boundary boundary,
                                     Range Mapping::*from,
                                     Range Mapping::*to) const {
  if (mappings_.empty()) {
    return 0;
  }
  const auto it = std::upper_bound(mappings_.begin(), mappings_.end(), offset,
                                   [from](int32_t index, const Mapping& run) {
                                     return index < (run.*from).end_;
                                   });
  if (it == mappings_.end()) {
    return (mappings_.back().*to).end_;
  }
  const auto input = (*it).*from;
  const auto output = (*it).*to;
  if (offset < input.start_) {
    if (boundary == Boundary::kExclusive && it != mappings_.begin()) {
      return (it[-1].*to).end_;
    }
    return output.start_;
  }
  const auto delta = offset - input.start_;
  return output.start_ + std::min(delta, output.end_ - output.start_);
}

int32_t MarkdownSourceMap::MarkdownOffsetToCharOffset(int32_t offset,
                                                      Boundary boundary) const {
  return MapOffset(offset, boundary, &Mapping::source, &Mapping::parsed);
}

int32_t MarkdownSourceMap::CharOffsetToMarkdownOffset(int32_t offset,
                                                      Boundary boundary) const {
  return MapOffset(offset, boundary, &Mapping::parsed, &Mapping::source);
}

Range MarkdownSourceMap::MarkdownRangeToCharRange(Range source) const {
  const auto start =
      MarkdownOffsetToCharOffset(source.start_, Boundary::kInclusive);
  const auto end =
      MarkdownOffsetToCharOffset(source.end_, Boundary::kExclusive);
  // Both endpoints can fall in a gap with no corresponding parsed text.
  return {start, std::max(start, end)};
}

MarkdownSyntaxType MarkdownSourceMap::TagToSyntaxType(std::string_view tag) {
  static constexpr std::pair<std::string_view, MarkdownSyntaxType> tags[] = {
      {"codeBlock", MarkdownSyntaxType::kCodeBlock},
      {"quote", MarkdownSyntaxType::kQuote},
      {"unorderedList", MarkdownSyntaxType::kUnorderedList},
      {"orderedList", MarkdownSyntaxType::kOrderedList},
      {"table", MarkdownSyntaxType::kTable}};
  for (const auto& [name, type] : tags) {
    if (tag == name) {
      return type;
    }
  }
  return MarkdownSyntaxType::kUndefined;
}

void MarkdownSourceMap::AddSyntaxRange(MarkdownSyntaxType type, Range source) {
  if (source.start_ == source.end_) {
    return;
  }
  switch (type) {
    case MarkdownSyntaxType::kCodeBlock:
    case MarkdownSyntaxType::kQuote:
    case MarkdownSyntaxType::kUnorderedList:
    case MarkdownSyntaxType::kOrderedList:
    case MarkdownSyntaxType::kTable:
      syntax_ranges_.emplace_back(type, source);
      break;
    default:
      break;
  }
}

std::vector<Range> MarkdownSourceMap::GetSyntaxSourceRanges(
    std::string_view tag) const {
  const auto type = TagToSyntaxType(tag);
  std::vector<Range> result;
  for (const auto& [syntax, range] : syntax_ranges_) {
    if (syntax == type) {
      result.push_back(range);
    }
  }
  return result;
}

}  // namespace serval::markdown
