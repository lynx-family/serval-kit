// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/parser/embed/markdown_parser_utils.h"

#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_string_utils.h"

namespace serval::markdown::embed {

std::string_view TrimTrailingSpace(std::string_view text) {
  return text.substr(0, text.find_last_not_of(" \t") + 1);
}

std::vector<std::string_view> SplitLines(std::string_view content) {
  std::vector<std::string_view> result;
  size_t last_index = 0;
  auto find = content.find('\n', last_index);
  while (find != std::string_view::npos) {
    result.emplace_back(content.substr(last_index, find - last_index + 1));
    last_index = find + 1;
    find = content.find('\n', last_index);
  }
  if (last_index < content.size()) {
    result.emplace_back(content.substr(last_index));
  }
  return result;
}

std::vector<std::string_view> SplitTableRow(std::string_view row) {
  std::vector<std::string_view> cells;
  size_t start = !row.empty() && row.front() == '|' ? 1 : 0;
  for (size_t i = start; i < row.size(); ++i) {
    if (row[i] == '\\') {
      ++i;
    } else if (row[i] == '|') {
      cells.push_back(Trim(row.substr(start, i - start)));
      start = i + 1;
    }
  }
  if (start < row.size()) {
    cells.push_back(Trim(row.substr(start)));
  }
  return cells;
}

std::vector<MarkdownTextAlign> ParseTableAlignments(std::string_view row) {
  std::vector<MarkdownTextAlign> aligns;
  for (auto cell : SplitTableRow(row)) {
    auto align = MarkdownTextAlign::kLeft;
    if (cell.size() >= 2 && cell.back() == ':') {
      align = cell.front() == ':' ? MarkdownTextAlign::kCenter
                                  : MarkdownTextAlign::kRight;
    }
    aligns.push_back(align);
  }
  return aligns;
}

std::vector<int32_t> CalculateByteIndexToCharIndexMap(std::string_view source) {
  int32_t char_index = 0;
  std::vector<int32_t> result;
  result.reserve(source.size() + 1);
  for (const auto c : source) {
    result.emplace_back(char_index);
    if (IsUtf8StartByte(c)) {
      char_index++;
    }
  }
  result.emplace_back(char_index);
  return result;
}

}  // namespace serval::markdown::embed
