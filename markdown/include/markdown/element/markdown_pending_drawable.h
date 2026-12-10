// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_PENDING_DRAWABLE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_PENDING_DRAWABLE_H_

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>

#include "markdown/element/markdown_drawable.h"

namespace serval::markdown {

class MarkdownDocument;
class MarkdownParagraphElement;

struct MarkdownEmbedImageOptions {
  std::string caption;
  textra_line_height_rule_t line_height_rule;
  std::shared_ptr<MarkdownParagraphElement> alt_paragraph;
};

struct MarkdownImageRequest {
  std::string url;
  size_t alt_index;
  float width;
  float height;
  serval::text::Style text_style;
  std::optional<MarkdownEmbedImageOptions> embed;
};

struct MarkdownViewRequest {
  std::string id;
  size_t alt_index;
  bool is_block;
  float font_size;
};

struct MarkdownFormulaRequest {
  size_t alt_index;
  size_t delimiter_size;
  bool display;
  serval::text::Style text_style;
};

struct MarkdownReplacementRequest {
  std::shared_ptr<void> data;
  int32_t node_id;
  size_t alt_index;
  float font_size;
};

using MarkdownDrawableRequest =
    std::variant<MarkdownImageRequest, MarkdownViewRequest,
                 MarkdownFormulaRequest, MarkdownReplacementRequest>;

// Keep the request until the paragraph first lays out this run.
class MarkdownRunPlaceholder final : public MarkdownDrawable {
 public:
  MarkdownRunPlaceholder(MarkdownDocument& document,
                         MarkdownParagraphElement& paragraph,
                         MarkdownDrawableRequest request,
                         float list_marker_width = 0)
      : pending_(PendingLoad{document, paragraph, std::move(request)}),
        list_marker_width_(list_marker_width) {}
  void Draw(MarkdownCanvas* canvas, float x, float y) override;

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override;

 private:
  struct PendingLoad {
    MarkdownDocument& document;
    MarkdownParagraphElement& paragraph;
    MarkdownDrawableRequest request;
  };
  std::optional<PendingLoad> pending_;
  std::shared_ptr<MarkdownDrawable> drawable_;
  float list_marker_width_;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_PENDING_DRAWABLE_H_
