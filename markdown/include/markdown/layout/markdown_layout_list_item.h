// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_LIST_ITEM_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_LIST_ITEM_H_

#include <memory>
#include <optional>
#include <string>
#include <variant>

#include "markdown/layout/markdown_layout_block.h"
#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_textlayout_headers.h"

namespace serval::markdown {

class MarkdownDrawable;

struct LayoutListMarker {
  struct Ordered {
    std::string text_;  // Includes the suffix.
    tttext::Style style_;
  };
  struct Task {
    MarkdownTaskState state_;
    MarkdownTaskListMarkerStyle style_;
    float font_size_;
  };
  explicit LayoutListMarker(Ordered ordered);
  explicit LayoutListMarker(MarkdownUnorderedListMarkerStyle bullet);
  explicit LayoutListMarker(Task task);

  MeasureResult Measure(MarkdownContext* context);
  std::string GetAltText() const;
  float GetTopOnLine(const tttext::TextLine& line,
                     const MeasureResult& size) const;

  std::variant<Ordered, MarkdownUnorderedListMarkerStyle, Task> content_;
  LayoutEdges margin_;
  MarkdownVerticalAlign align_{MarkdownVerticalAlign::kBaseline};
  RectF rect_;  // Relative to the list item's border box.
  std::shared_ptr<MarkdownDrawable> drawable_;
};

class LayoutListItem final : public LayoutBlock {
 public:
  LayoutListItem() : LayoutBlock(LayoutNodeType::kListItem) {}

  std::optional<LayoutListMarker> marker_;
  // A slice starting inside the item keeps the marker column for indentation.
  bool hide_marker_{false};
  bool HasVisibleMarker() const { return marker_ && !hide_marker_; }
  // Auto follows the first visible paragraph, including nested blocks.
  tttext::WriteDirection write_direction_{tttext::WriteDirection::kAuto};

  void ApplyRenderStyle(RenderBlock& block) const override;

 protected:
  bool HasContent() const override {
    return HasVisibleMarker() || GetFirstChild();
  }
  void LayoutChildren(LayoutContent& content, const LayoutConstraints& limits,
                      const LayoutEdges& insets) override;
  bool NeedsRenderBlock() const override;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_LIST_ITEM_H_
