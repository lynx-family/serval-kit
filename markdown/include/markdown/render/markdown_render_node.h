// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_H_

#include <textra/i_canvas_helper.h>

#include <cstddef>
#include <cstdint>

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

  // The caller's canvas is in parent coordinates. Each subtree owns its clip
  // and transform, including when it is drawn independently of the root.
  virtual void Draw(tttext::ICanvasHelper* canvas,
                    MarkdownContext* context) const = 0;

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
  RenderNode(RenderNodeType type, const RectF& rect, Range char_range)
      : type_(type),
        char_range_(char_range),
        rect_(rect),
        page_origin_{rect.GetLeft(), rect.GetTop()} {}

  void SaveAndTranslate(tttext::ICanvasHelper* canvas) const {
    canvas->Save();
    canvas->Translate(rect_.GetLeft(), rect_.GetTop());
  }

 private:
  friend class MarkdownRenderTree;

  RenderNodeType type_;
  size_t id_{0};
  Range char_range_;
  RectF rect_;
  PointF page_origin_;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_H_
