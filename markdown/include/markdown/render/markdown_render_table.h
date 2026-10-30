// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_TABLE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_TABLE_H_
#include <cstdint>
#include <string>
#include "markdown/render/markdown_render_node.h"
#include "markdown/style/markdown_style.h"
namespace serval::markdown {
class MarkdownRenderTableCell : public MarkdownRenderNode {
 public:
  void GetContentByCharPos(std::string* result, int32_t start,
                           int32_t end) override;
};
class MarkdownRenderTableRow : public MarkdownRenderNode {
 public:
  void GetContentByCharPos(std::string* result, int32_t start,
                           int32_t end) override;
};
class MarkdownRenderTable : public MarkdownRenderNode {
 public:
  void SetTableBorder(MarkdownTableBorder border) { table_border_ = border; }
  MarkdownTableBorder GetTableBorder() const { return table_border_; }
  void SetTableBackground(MarkdownTableBackground background) {
    table_background_ = background;
  }
  MarkdownTableBackground GetTableBackground() const {
    return table_background_;
  }
  void SetTableSplit(MarkdownTableSplit split) { table_split_ = split; }
  MarkdownTableSplit GetTableSplit() const { return table_split_; }
  void SetTableBackgroundColor(uint32_t color) {
    table_background_color_ = color;
  }
  uint32_t GetTableBackgroundColor() const { return table_background_color_; }
  void SetTableAlternateBackgroundColor(uint32_t color) {
    table_alternate_background_color_ = color;
  }
  uint32_t GetTableAlternateBackgroundColor() const {
    return table_alternate_background_color_;
  }

  void SetInnerBottom(float value) { inner_bottom_ = value; }

 protected:
  void OnRender(DrawParams params) override;

 private:
  void DrawTableBackground(const DrawParams& params, float height) const;
  void DrawTableBorder(const DrawParams& params, float height) const;
  MarkdownTableBorder table_border_{MarkdownTableBorder::kNone};
  MarkdownTableBackground table_background_{MarkdownTableBackground::kNone};
  MarkdownTableSplit table_split_{MarkdownTableSplit::kNone};
  uint32_t table_background_color_{0};
  uint32_t table_alternate_background_color_{0};
  float inner_bottom_{0};
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_TABLE_H_
