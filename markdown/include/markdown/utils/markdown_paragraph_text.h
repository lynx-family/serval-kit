// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_UTILS_MARKDOWN_PARAGRAPH_TEXT_H_
#define MARKDOWN_INCLUDE_MARKDOWN_UTILS_MARKDOWN_PARAGRAPH_TEXT_H_

#include <string>

#include "markdown/utils/markdown_textlayout_headers.h"

namespace serval::markdown {

inline void TrimLineBreaks(std::string* text) {
  const auto first_content = text->find_first_not_of("\r\n");
  if (first_content == std::string::npos) {
    text->clear();
    return;
  }
  text->erase(0, first_content);
  while (!text->empty() && (text->back() == '\n' || text->back() == '\r')) {
    text->pop_back();
  }
}

// Layout objects and render placeholders both occupy one paragraph character.
// Start at the first object in or after the range and advance for the next line.
template <typename Index, typename Iterator>
std::string ReadParagraphText(const tttext::Paragraph& paragraph, Index start,
                              Index end, Iterator& object, Iterator last) {
  if (object == last || object->char_index_ >= end) {
    return paragraph.GetContentString(start, end - start);
  }
  std::string text;
  for (; object != last && object->char_index_ < end; ++object) {
    if (start < object->char_index_) {
      text += paragraph.GetContentString(start, object->char_index_ - start);
    }
    text += object->alt_text_;
    start = object->char_index_ + 1;
  }
  if (start < end) {
    text += paragraph.GetContentString(start, end - start);
  }
  return text;
}

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_UTILS_MARKDOWN_PARAGRAPH_TEXT_H_
