// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_H_

#include <textra/i_canvas_helper.h>

#include <cstddef>
#include <cstdint>
#include <limits>

#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_node.h"

namespace serval::markdown {

class MarkdownContext;

enum class RenderNodeType : uint8_t {
  kBlock,
  kParagraph,
};

class RenderNode : private MarkdownNode {
 public:
  RenderNode(const RenderNode&) = delete;
  RenderNode& operator=(const RenderNode&) = delete;
  ~RenderNode() override = default;

  RenderNodeType GetType() const { return type_; }
  size_t GetId() const { return id_; }
  // Snapshot of the layout node's global [start, end) character range.
  Range GetCharRange() const { return char_range_; }
  // The rect is relative to the parent. Page coordinates exclude scrolling.
  const RectF& GetRect() const { return rect_; }
  PointF GetPageOrigin() const { return page_origin_; }
  // Snapshot of this rect's top left in host coordinates at Align time.
  PointF GetOrigin() const { return origin_; }

  static constexpr int32_t kAllChars = std::numeric_limits<int32_t>::max();

  // The canvas is in parent coordinates. The exclusive character limit stays
  // in document coordinates even when drawing a subtree independently.
  void Draw(tttext::ICanvasHelper* canvas, MarkdownContext* context,
            int32_t max_char_count = kAllChars) const {
    DrawIfVisible(canvas, context, max_char_count);
  }

  using MarkdownNode::GetChildCount;
  const RenderNode* GetParent() const {
    return static_cast<const RenderNode*>(parent_);
  }
  const RenderNode* GetPrevious() const {
    return static_cast<const RenderNode*>(previous_);
  }
  const RenderNode* GetNext() const {
    return static_cast<const RenderNode*>(next_);
  }
  const RenderNode* GetFirstChild() const {
    return static_cast<const RenderNode*>(first_child_);
  }
  const RenderNode* GetLastChild() const {
    return static_cast<const RenderNode*>(last_child_);
  }

 protected:
  RenderNode(RenderNodeType type, const RectF& rect, Range char_range,
             PointF origin)
      : type_(type),
        char_range_(char_range),
        rect_(rect),
        page_origin_{rect.GetLeft(), rect.GetTop()},
        origin_(origin) {}

 private:
  friend class MarkdownRenderTree;
  friend class RenderBlock;

  bool DrawIfVisible(tttext::ICanvasHelper* canvas, MarkdownContext* context,
                     int32_t max_char_count) const {
    // Check the end first so zero-length separators at the limit are drawn.
    if (max_char_count == char_range_.end_) {
      max_char_count = kAllChars;
    } else if (max_char_count <= char_range_.start_) {
      return false;
    }
    canvas->Save();
    canvas->Translate(rect_.GetLeft(), rect_.GetTop());
    DrawContent(canvas, context, max_char_count);
    canvas->Restore();
    return true;
  }

  virtual void DrawContent(tttext::ICanvasHelper* canvas,
                           MarkdownContext* context,
                           int32_t max_char_count) const = 0;

  RenderNodeType type_;
  size_t id_{0};
  Range char_range_;
  RectF rect_;
  PointF page_origin_;
  PointF origin_;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_H_
