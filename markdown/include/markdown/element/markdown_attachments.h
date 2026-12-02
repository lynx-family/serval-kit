// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_ATTACHMENTS_H_
#define MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_ATTACHMENTS_H_
#include <memory>
#include <string>
#include <vector>

#include "markdown/element/markdown_drawable.h"
#include "markdown/style/markdown_gradient.h"
#include "markdown/style/markdown_style.h"
#include "markdown/style/markdown_style_value.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_marco.h"
#include "markdown/utils/markdown_textlayout_headers.h"
namespace serval::markdown {
class MarkdownCanvasExtend;
class MarkdownSourceMap;
class MarkdownAttachmentLineStyle {
 public:
  MarkdownLineType line_type_{MarkdownLineType::kNone};
  uint32_t color_{0};
  std::shared_ptr<MarkdownBackgroundDrawable> gradient_{nullptr};
  std::unique_ptr<MarkdownStyleValue> width_{nullptr};
  std::unique_ptr<MarkdownStyleValue> element_size_{nullptr};
  std::unique_ptr<MarkdownStyleValue> empty_size_{nullptr};
};

class MarkdownAttachmentRectStyle {
 public:
  std::unique_ptr<MarkdownStyleValue> left_{nullptr};
  std::unique_ptr<MarkdownStyleValue> right_{nullptr};
  std::unique_ptr<MarkdownStyleValue> top_{nullptr};
  std::unique_ptr<MarkdownStyleValue> bottom_{nullptr};
  std::unique_ptr<MarkdownStyleValue> radius_{nullptr};
  uint32_t color_{0};
  std::shared_ptr<MarkdownBackgroundDrawable> gradient_{nullptr};
  std::unique_ptr<MarkdownStyleValue> stroke_width_{nullptr};
  uint32_t stroke_color_{0};
};

enum class CharIndexType { kParsedContent, kSource };
enum class AttachmentLayer { kBackground, kForeGround };
enum class AttachmentTarget { kText, kNode };
class L_EXPORT MarkdownTextAttachment {
 public:
  MarkdownTextAttachment() = default;
  ~MarkdownTextAttachment() = default;
  // Convert absolute source indices to parsed indices local to the owner.
  void ResolveSourceRange(const MarkdownSourceMap& source_map,
                          int32_t char_origin = 0);
  void DrawOnRect(tttext::ICanvasHelper* canvas, RectF rect,
                  MarkdownCanvasExtend* canvas_extend = nullptr) const;
  void DrawOnMultiLines(tttext::ICanvasHelper* canvas,
                        const std::vector<RectF>& lines_rect,
                        float total_length = 0,
                        MarkdownCanvasExtend* canvas_extend = nullptr) const;
  int32_t start_index_{0};
  int32_t end_index_{0};
  CharIndexType index_type_{CharIndexType::kParsedContent};
  AttachmentLayer attachment_layer_{AttachmentLayer::kBackground};
  // Used by render nodes. Text ranges are local to the owning node; node
  // decorations use its content box and ignore the character range.
  AttachmentTarget target_{AttachmentTarget::kText};
  std::string id_;
  bool clickable_{false};

  MarkdownAttachmentRectStyle rect_;
  MarkdownAttachmentLineStyle border_left_;
  MarkdownAttachmentLineStyle border_right_;
  MarkdownAttachmentLineStyle border_top_;
  MarkdownAttachmentLineStyle border_bottom_;

 protected:
  static void DrawLine(tttext::ICanvasHelper* canvas, PointF start, PointF end,
                       const MarkdownLengthContext& context,
                       const MarkdownAttachmentLineStyle& style, float width,
                       MarkdownCanvasExtend* canvas_extend);
  static void DrawRect(tttext::ICanvasHelper* canvas, RectF rect,
                       const MarkdownAttachmentRectStyle& style,
                       MarkdownCanvasExtend* canvas_extend);
};
}  // namespace serval::markdown

#endif  // MARKDOWN_INCLUDE_MARKDOWN_ELEMENT_MARKDOWN_ATTACHMENTS_H_
