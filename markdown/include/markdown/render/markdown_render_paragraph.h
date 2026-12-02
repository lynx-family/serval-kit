// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_PARAGRAPH_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_PARAGRAPH_H_
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "markdown/render/markdown_render_node.h"
#include "markdown/utils/markdown_textlayout_headers.h"
namespace serval::markdown {
class MarkdownRenderParagraph : public MarkdownRenderNode {
 public:
  MarkdownRenderParagraph(
      std::shared_ptr<tttext::Paragraph> paragraph,
      std::shared_ptr<const tttext::LayoutRegion> region, PointF region_offset,
      std::vector<std::pair<int32_t, std::string>> shape_run_alt_strings = {});
  ~MarkdownRenderParagraph() override;
  const tttext::Paragraph* GetParagraph() const { return paragraph_.get(); }
  // One-character replacements at paragraph-relative indices, in character order.
  void SetShapeRunAltString(int32_t char_offset, std::string_view content) {
    shape_run_alt_strings_.emplace_back(char_offset, content);
  }
  void RemoveLastShapeRunAltString(int32_t char_offset);
  void ClearShapeRunAltStrings() { shape_run_alt_strings_.clear(); }
  const std::vector<std::pair<int32_t, std::string>>& GetShapeRunAltStrings()
      const {
    return shape_run_alt_strings_;
  }

  Range GetCharRangeByPoint(PointF point, CharRangeType type) override;
  void GetSelectionRectByCharPos(std::vector<RectF>* result,
                                 int32_t char_pos_start, int32_t char_pos_end,
                                 RectType type,
                                 RectCoordinate coordinate) override;
  void GetContentByCharPos(std::string* result, int32_t char_pos_start,
                           int32_t char_pos_end) override;
  void ApplyStyleInRange(const tttext::Style& style, Range range) override;

  int32_t FindLineByY(float y) const;
  static std::pair<int32_t, int32_t> ExpandToSentence(std::string_view content,
                                                      int32_t index);

 protected:
  void OnRender(DrawParams params) override;

 private:
  // Completed paragraph/region results are shared. Painting styles are updated
  // directly on the paragraph; existing line layout and glyphs are retained.
  // The shaping context belongs exclusively to the layout node.
  std::shared_ptr<tttext::Paragraph> paragraph_;
  std::vector<std::pair<int32_t, std::string>> shape_run_alt_strings_;
  std::shared_ptr<const tttext::LayoutRegion> region_;
  PointF region_offset_;
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_PARAGRAPH_H_
