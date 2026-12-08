// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_DRAW_MARKDOWN_DRAWER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_DRAW_MARKDOWN_DRAWER_H_

#include <memory>

#include "markdown/draw/markdown_canvas.h"
#include "markdown/element/markdown_page.h"
#include "markdown/utils/markdown_textlayout_headers.h"

namespace serval::markdown {
class MarkdownContext;
class MarkdownTableRegion;
class MarkdownTextAttachment;
class MarkdownDrawer {
 public:
  MarkdownDrawer(tttext::ICanvasHelper* canvas, MarkdownContext* context)
      : canvas_(canvas), context_(context), painter_(nullptr) {}
  virtual ~MarkdownDrawer() = default;

  virtual void DrawPage(const MarkdownPage& page);
  virtual void DrawRegion(const MarkdownPage& page, uint32_t region_index);
  void DrawBlockBorder(const MarkdownPage& page, uint32_t border_index);

 private:
  void DrawBlock(const MarkdownPage& page, const MarkdownPageBlockRegion& block,
                 tttext::LayoutDrawer* drawer);
  void DrawLeaf(const MarkdownPage& page, const MarkdownPageRegion& region,
                tttext::LayoutDrawer* drawer, bool clip_scroll = true);

 protected:
  void DrawBlockBorder(const MarkdownBlockBorder& border);
  void DrawBorder(const MarkdownPageRegionBorder& border);
  void DrawRegion(const MarkdownPageRegion& region,
                  tttext::LayoutDrawer* drawer);
  void DrawListMarker(const MarkdownPage& page,
                      const MarkdownPageRegion& region,
                      tttext::LayoutDrawer* drawer);
  void DrawTableBorder(const MarkdownTableRegion& table,
                       const MarkdownElement& element, int32_t row_count);
  void DrawTableBackground(const MarkdownTableRegion& table,
                           const MarkdownElement& element, int32_t row_count);
  void DrawCellBackground(const MarkdownTableRegion& table,
                          const MarkdownElement& element, int32_t row_count);
  virtual void DrawTable(const MarkdownTableRegion& table,
                         const MarkdownElement& element,
                         tttext::LayoutDrawer* drawer, int32_t row_count);
  virtual void DrawTextRegion(tttext::LayoutRegion* page,
                              tttext::LayoutDrawer* drawer);
  virtual void DrawAttachment(const MarkdownPage& page,
                              MarkdownTextAttachment* attachment);
  virtual void DrawAttachmentOnRegion(const MarkdownPage& page,
                                      MarkdownTextAttachment* attachment,
                                      int32_t region_char_start,
                                      int32_t region_char_end);
  virtual int32_t GetAttachmentMaxCharCount(const MarkdownPage& page) const;

  tttext::ICanvasHelper* canvas_;
  MarkdownContext* context_;
  std::unique_ptr<tttext::Painter> painter_;
  bool terminated_{false};
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_DRAW_MARKDOWN_DRAWER_H_
