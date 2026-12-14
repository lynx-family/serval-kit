// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_PARSER_EMBED_MARKDOWN_PARSER_UTILS_H_
#define MARKDOWN_INCLUDE_MARKDOWN_PARSER_EMBED_MARKDOWN_PARSER_UTILS_H_

#include <cstdint>
#include <string_view>
#include <vector>

#include "markdown/style/markdown_style.h"

namespace serval::markdown::embed {

std::string_view TrimTrailingSpace(std::string_view text);
// Each line includes its terminating LF, if present.
std::vector<std::string_view> SplitLines(std::string_view content);
std::vector<std::string_view> SplitTableRow(std::string_view row);
std::vector<MarkdownTextAlign> ParseTableAlignments(std::string_view row);
std::vector<int32_t> CalculateByteIndexToCharIndexMap(std::string_view source);

}  // namespace serval::markdown::embed

#endif  // MARKDOWN_INCLUDE_MARKDOWN_PARSER_EMBED_MARKDOWN_PARSER_UTILS_H_
