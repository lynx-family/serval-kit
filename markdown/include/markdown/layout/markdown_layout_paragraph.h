// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_PARAGRAPH_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_PARAGRAPH_H_
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "markdown/layout/markdown_layout_node.h"
#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_textlayout_headers.h"
namespace serval::markdown {
class MarkdownLayoutParagraph : public MarkdownLayoutNode {
 public:
  explicit MarkdownLayoutParagraph(MarkdownContext* context);
  MarkdownLayoutParagraph(MarkdownContext* context,
                          std::unique_ptr<tttext::Paragraph> paragraph);
  ~MarkdownLayoutParagraph() override;
  void SetParagraph(std::unique_ptr<tttext::Paragraph> paragraph) {
    paragraph_ = std::move(paragraph);
    layout_region_ = nullptr;
  }
  tttext::Paragraph* GetParagraph() const { return paragraph_.get(); }
  // One-character replacements at paragraph-relative indices. Register in
  // increasing character order, as in the legacy Document. Handoff copies values.
  void SetShapeRunAltString(int32_t char_offset, std::string_view content) {
    shape_run_alt_strings_.emplace_back(char_offset, content);
  }
  void RemoveLastShapeRunAltString(int32_t char_offset);
  void ClearShapeRunAltStrings() { shape_run_alt_strings_.clear(); }
  const std::vector<std::pair<int32_t, std::string>>& GetShapeRunAltStrings()
      const {
    return shape_run_alt_strings_;
  }
  void SetTextOverflow(MarkdownTextOverflow overflow) {
    text_overflow_ = overflow;
  }
  MarkdownTextOverflow GetTextOverflow() const { return text_overflow_; }
  void SetLastLineAlign(MarkdownTextAlign align) { last_line_align_ = align; }
  MarkdownTextAlign GetLastLineAlign() const { return last_line_align_; }

 protected:
  LayoutResult OnLayout(LayoutParams params) override;
  void CollectLineEndCharIndices(std::vector<int32_t>* result,
                                 int32_t char_offset) const override;
  void CollectLineTexts(std::vector<std::string>* result) const override;
  TypewriterInfo OnCalculateTypewriterInfo(
      int32_t max_char_count,
      const TypewriterCursorMetrics* cursor) const override;
  MarkdownRenderNode* CreateRenderNode(MarkdownRenderNodeOwner* owner) override;
  bool ForceAddTruncation() override;
  tttext::TextLine* GetMarkerBaseLine() override;
  std::shared_ptr<tttext::Paragraph> paragraph_;
  std::vector<std::pair<int32_t, std::string>> shape_run_alt_strings_;
  std::shared_ptr<tttext::LayoutRegion> layout_region_;
  // Text shaping can also happen when ellipsis is appended after layout.
  tttext::TTTextContext text_context_;
  PointF region_offset_;
  MarkdownTextOverflow text_overflow_{MarkdownTextOverflow::kClip};
  MarkdownTextAlign last_line_align_{MarkdownTextAlign::kUndefined};
  bool has_truncation_{false};
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_PARAGRAPH_H_
