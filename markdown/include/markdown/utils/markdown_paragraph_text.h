// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_UTILS_MARKDOWN_PARAGRAPH_TEXT_H_
#define MARKDOWN_INCLUDE_MARKDOWN_UTILS_MARKDOWN_PARAGRAPH_TEXT_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "textra/paragraph.h"

namespace serval::markdown {

// Append a laid-out, paragraph-relative character range, including its
// replacement text and the paragraph separator when the range reaches the end.
inline void AppendParagraphText(
    std::string* result, const tttext::Paragraph& paragraph,
    const std::vector<std::pair<int32_t, std::string>>& replacements,
    int32_t start, int32_t end) {
  if (start >= end) {
    return;
  }
  auto it = std::lower_bound(replacements.begin(), replacements.end(), start,
                             [](const auto& replacement, int32_t index) {
                               return replacement.first < index;
                             });
  for (; it != replacements.end() && it->first < end; ++it) {
    result->append(paragraph.GetContentString(start, it->first - start));
    result->append(it->second);
    start = it->first + 1;
  }
  if (start < end) {
    result->append(paragraph.GetContentString(start, end - start));
  }
  if (end >= static_cast<int32_t>(paragraph.GetCharCount())) {
    result->push_back('\n');
  }
}

// A completed paragraph at the end of a table cell separates adjacent cells.
inline void FinishTableCellText(std::string* result, std::size_t cell_start,
                                bool has_next_cell) {
  if (result->size() > cell_start && result->back() == '\n') {
    result->pop_back();
    if (has_next_cell) {
      result->push_back(' ');
    }
  }
}

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_UTILS_MARKDOWN_PARAGRAPH_TEXT_H_
