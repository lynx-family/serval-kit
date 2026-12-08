// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_LIST_ITEM_H_
#define MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_LIST_ITEM_H_
#include <memory>
#include <utility>
#include "markdown/element/markdown_drawable.h"
#include "markdown/element/markdown_element.h"
#include "markdown/utils/markdown_textlayout_headers.h"
namespace serval::markdown {
class MarkdownListItem : public MarkdownBlockElement {
 public:
  MarkdownListItem() { type_ = MarkdownElementType::kListItem; }
  ~MarkdownListItem() override = default;
  void SetMarker(std::shared_ptr<MarkdownDrawable> delegate, float width) {
    marker_ = std::move(delegate);
    marker_width_ = width;
  }
  float GetMarkerWidth() const { return marker_width_; }
  const std::shared_ptr<MarkdownDrawable>& GetMarker() const { return marker_; }

 protected:
  std::shared_ptr<MarkdownDrawable> marker_;
  float marker_width_{0};
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_LIST_ITEM_H_
