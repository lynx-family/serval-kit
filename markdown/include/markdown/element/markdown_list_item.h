// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_LIST_ITEM_H_
#define MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_LIST_ITEM_H_
#include <memory>
#include <utility>

#include "markdown/element/markdown_paragraph.h"

namespace serval::markdown {
class MarkdownListItem : public MarkdownBlockElement {
 public:
  MarkdownListItem() { type_ = MarkdownElementType::kListItem; }
  void SetMarker(std::shared_ptr<MarkdownParagraphElement> marker,
                 tttext::WriteDirection direction, bool selectable,
                 bool visible = true) {
    marker_ = std::move(marker);
    direction_ = direction;
    marker_visible_ = visible;
    marker_->SetCharStart(GetCharStart());
    marker_->SetCharCount(
        selectable && visible ? marker_->GetParagraph()->GetCharCount() : 0);
  }
  const std::shared_ptr<MarkdownParagraphElement>& GetMarker() const {
    return marker_;
  }
  tttext::WriteDirection GetDirection() const { return direction_; }
  bool HasVisibleMarker() const { return marker_visible_; }
  const MarkdownParagraphElement* GetFirstBodyParagraph() const;

 private:
  std::shared_ptr<MarkdownParagraphElement> marker_;
  bool marker_visible_{false};
  tttext::WriteDirection direction_{tttext::WriteDirection::kAuto};
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_LIST_ITEM_H_
