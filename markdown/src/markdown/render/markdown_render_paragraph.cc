// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/render/markdown_render_paragraph.h"

#include <algorithm>
#include <cstdint>
#include <utility>

#include "markdown/element/markdown_attachments.h"

namespace serval::markdown {

void RenderParagraph::AddInlineAttachment(
    const std::shared_ptr<const MarkdownTextAttachment>& attachment) {
  const uint32_t start = attachment->start_index_;
  const uint32_t end = attachment->end_index_;
  InlineAttachment item;
  for (uint32_t i = 0; i < region_->GetLineCount(); ++i) {
    const auto* line = region_->GetLine(i);
    if (line->GetStartCharPos() >= end) {
      break;
    }
    const auto from = std::max(start, line->GetStartCharPos());
    const auto to = std::min(end, line->GetEndCharPos());
    if (from >= to) {
      continue;
    }
    float bounds[4];
    line->GetBoundingRectByCharRange(bounds, from, to);
    // Use the full line height even when the range mixes fonts and shapes.
    const float width = bounds[2];
    if (width > 0) {
      item.lines_.emplace_back(bounds[0], line->GetLineTop(), width,
                               line->GetLineHeight());
      item.width_ += width;
    }
  }
  if (!item.lines_.empty()) {
    item.style_ = attachment;
    inline_attachments_.push_back(std::move(item));
  }
}

void RenderParagraph::DrawAttachments(tttext::ICanvasHelper* canvas,
                                      MarkdownContext* context,
                                      AttachmentLayer layer) const {
  for (const auto& item : inline_attachments_) {
    if (item.style_->attachment_layer_ != layer) {
      continue;
    }
    if (item.lines_.size() == 1) {
      item.style_->DrawOnRect(canvas, item.lines_.front(), context);
    } else {
      // Wrapped lines share a single continuous background and border.
      item.style_->DrawOnMultiLines(canvas, item.lines_, item.width_, context);
    }
  }
}

void RenderParagraph::Draw(tttext::ICanvasHelper* canvas,
                           MarkdownContext* context) const {
  SaveAndTranslate(canvas);
  DrawAttachments(canvas, context, AttachmentLayer::kBackground);
  tttext::LayoutDrawer(canvas).DrawLayoutPage(region_.get());
  DrawAttachments(canvas, context, AttachmentLayer::kForeGround);
  canvas->Restore();
}

}  // namespace serval::markdown
