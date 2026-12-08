// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/element/markdown_element.h"

#include <algorithm>

#include "markdown/element/markdown_list_item.h"

namespace serval::markdown {

namespace {
const MarkdownElement* FirstListBodyLeaf(const MarkdownBlockElement& block) {
  for (const auto& child : block.GetChildren()) {
    if (child->GetType() != MarkdownElementType::kBlock)
      return child.get();
    if (auto* leaf =
            FirstListBodyLeaf(static_cast<const MarkdownBlockElement&>(*child)))
      return leaf;
  }
  return nullptr;
}
}  // namespace

const MarkdownParagraphElement* MarkdownListItem::GetFirstBodyParagraph()
    const {
  const auto* leaf = FirstListBodyLeaf(*this);
  return leaf && leaf->GetType() == MarkdownElementType::kParagraph
             ? static_cast<const MarkdownParagraphElement*>(leaf)
             : nullptr;
}

size_t MarkdownElement::AddShapeRunAltText(uint32_t offset_in_element,
                                           std::string_view text) {
  shape_run_alt_texts_.push_back({offset_in_element, std::string(text)});
  return shape_run_alt_texts_.size() - 1;
}

void MarkdownElement::AppendParagraphText(const tttext::Paragraph& paragraph,
                                          uint32_t paragraph_offset_in_element,
                                          uint32_t start, uint32_t end,
                                          std::string& content) const {
  auto alt =
      std::lower_bound(shape_run_alt_texts_.begin(), shape_run_alt_texts_.end(),
                       paragraph_offset_in_element + start,
                       [](const MarkdownShapeRunAltText& run, uint32_t offset) {
                         return run.offset_in_element < offset;
                       });
  uint32_t next = start;
  for (; alt != shape_run_alt_texts_.end() &&
         alt->offset_in_element < paragraph_offset_in_element + end;
       ++alt) {
    const auto pos = alt->offset_in_element - paragraph_offset_in_element;
    content += paragraph.GetContentString(next, pos - next);
    content += alt->text;
    next = pos + 1;
  }
  if (next < end) {
    content += paragraph.GetContentString(next, end - next);
  }
}

}  // namespace serval::markdown
