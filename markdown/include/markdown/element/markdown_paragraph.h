// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_PARAGRAPH_H_
#define MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_PARAGRAPH_H_

#include <memory>
#include <utility>
#include <vector>

#include "markdown/element/markdown_drawable.h"
#include "markdown/element/markdown_element.h"
#include "markdown/utils/markdown_textlayout_headers.h"
namespace serval::markdown {

class MarkdownParagraphElement : public MarkdownElement {
 public:
  explicit MarkdownParagraphElement(
      MarkdownElementType type = MarkdownElementType::kParagraph)
      : MarkdownElement(type) {}
  ~MarkdownParagraphElement() override = default;

 public:
  void SetParagraph(std::unique_ptr<tttext::Paragraph> paragraph) {
    paragraph_ = std::move(paragraph);
  }
  std::unique_ptr<tttext::Paragraph> TakeParagraph() {
    return std::move(paragraph_);
  }
  tttext::Paragraph* GetParagraph() const { return paragraph_.get(); }

  void AddShapeRun(const tttext::Style* style,
                   std::shared_ptr<MarkdownDrawable> delegate) {
    delegates_.push_back(delegate);
    paragraph_->AddShapeRun(style, std::move(delegate), false);
  }
  void AddGhostShapeRun(const tttext::Style* style,
                        std::shared_ptr<MarkdownDrawable> delegate) {
    delegates_.push_back(delegate);
    paragraph_->AddGhostShapeRun(style, std::move(delegate));
  }
  void MeasureDelegates(MeasureSpec spec) {
    for (const auto& delegate : delegates_) {
      delegate->Measure(spec);
    }
  }

 private:
  std::vector<std::shared_ptr<MarkdownDrawable>> delegates_;

  std::unique_ptr<tttext::Paragraph> paragraph_{nullptr};
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_PARAGRAPH_H_
