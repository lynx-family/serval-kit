// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_OWNER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_OWNER_H_

#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "markdown/parser/markdown_source_map.h"
#include "markdown/render/markdown_render_node.h"

namespace serval::markdown {

// Publish this owner to the render thread. It owns every render node, including
// nodes not connected to the root; individual nodes only keep tree links.
class MarkdownRenderNodeOwner {
 public:
  // Document-level metadata, independent of layout nodes and paragraph pointers.
  // Character indices are absolute parsed indices, with an exclusive range end.
  struct Link {
    std::string url_;
    std::string content_;
    Range char_range_;
  };
  struct Image {
    std::string url_;
    int32_t char_index_{0};
    // Keep the measured resource alive even after the layout owner is cleared.
    std::shared_ptr<MarkdownDrawable> image_;
  };
  struct InlineView {
    std::string id_;
    int32_t char_index_{0};
    bool is_block_view_{false};
    std::shared_ptr<MarkdownDrawable> view_;
  };

  MarkdownRenderNodeOwner() = default;
  ~MarkdownRenderNodeOwner() = default;
  MarkdownRenderNodeOwner(const MarkdownRenderNodeOwner&) = delete;
  MarkdownRenderNodeOwner& operator=(const MarkdownRenderNodeOwner&) = delete;

  template <typename T = MarkdownRenderNode, typename... Args>
  T* CreateNode(Args&&... args) {
    auto node = std::make_unique<T>(std::forward<Args>(args)...);
    auto* result = node.get();
    nodes_.push_back(std::move(node));
    return result;
  }

  // The root must be a node held by this owner.
  void SetRoot(MarkdownRenderNode* root) { root_ = root; }
  MarkdownRenderNode* GetRoot() const { return root_; }
  std::size_t GetNodeCount() const { return nodes_.size(); }

  // Render-thread snapshot of local horizontal offsets by stable sign. Only
  // nonzero signs unique among the active tree's scrollable nodes participate.
  using ScrollState = std::unordered_map<int, float>;
  ScrollState GetScrollState() const;
  void ApplyScrollState(const ScrollState& state);

  void SetSourceMap(MarkdownSourceMap map) { source_map_ = std::move(map); }
  const MarkdownSourceMap& GetSourceMap() const { return source_map_; }
  void AddLink(Link link) { links_.emplace_back(std::move(link)); }
  void AddImage(Image image) { images_.emplace_back(std::move(image)); }
  const std::vector<Link>& GetLinks() const { return links_; }
  const std::vector<Image>& GetImages() const { return images_; }
  std::vector<std::string> GetAllImageUrl() const;
  void AddInlineView(InlineView view) {
    inline_views_.emplace_back(std::move(view));
  }
  const std::vector<InlineView>& GetInlineViews() const {
    return inline_views_;
  }
  // Origins are absolute. Block views retain the legacy x = 0 convention.
  PointF GetElementOrigin(int32_t char_index, bool is_block = false) const;
  PointF GetInlineViewOrigin(std::string_view id) const;
  std::vector<std::pair<std::string, PointF>> GetAllInlineViewOrigin() const;
  std::vector<std::string> GetAllInlineViewId() const;
  // Custom truncation views are registered separately from ordinary views.
  void SetTruncationView(std::string id,
                         std::shared_ptr<MarkdownDrawable> delegate) {
    truncation_id_ = std::move(id);
    truncation_delegate_ = std::move(delegate);
  }
  const std::shared_ptr<MarkdownDrawable>& GetTruncationDelegate() const {
    return truncation_delegate_;
  }
  PointF GetTruncationOrigin() const;
  void SetTypewriterCursorId(std::string id) { cursor_id_ = std::move(id); }
  // animation_step is a character count relative to the root, as for Render().
  std::vector<std::string> GetVisibleInlineViews(int32_t animation_step,
                                                 bool content_complete) const;
  void AlignChildViews() const;
  // Call after moving/scrolling a node. nullptr updates the entire root.
  // Views beyond animation_step receive empty bounds, hiding platform views.
  void UpdateInlineViewBounds(
      const MarkdownRenderNode* node = nullptr,
      int32_t animation_step = std::numeric_limits<int32_t>::max()) const;
  void ClearSemanticData() {
    source_map_ = {};
    links_.clear();
    images_.clear();
    inline_views_.clear();
    truncation_delegate_.reset();
    truncation_id_.clear();
    cursor_id_.clear();
  }
  // Points are root viewport-local; view rectangles use absolute coordinates.
  // Legacy queries match character indices, without testing visible bounds.
  // Overlapping records match in insertion order. Returned pointers remain valid
  // until their metadata vector changes or this owner is cleared/destroyed.
  const Link* GetLinkByTouchPosition(PointF point) const;
  const Image* GetImageByTouchPosition(PointF point) const;
  std::vector<const Link*> GetLinksByViewRect(RectF view_rect) const;
  std::vector<const Image*> GetImageByViewRect(RectF view_rect) const;
  void Clear() {
    root_ = nullptr;
    truncation_position_.reset();
    ClearSemanticData();
    nodes_.clear();
  }

 private:
  friend class MarkdownLayoutNode;
  friend class MarkdownLayoutParagraph;
  struct TruncationPosition {
    MarkdownRenderNode* node;
    std::shared_ptr<tttext::RunDelegate> delegate;
    // Fixed by completed layout, relative to the owning paragraph's content.
    PointF origin;
  };
  void SetTruncationPosition(MarkdownRenderNode* node,
                             std::shared_ptr<tttext::RunDelegate> delegate,
                             PointF origin) {
    truncation_position_ =
        TruncationPosition{node, std::move(delegate), origin};
  }
  bool HasTruncationView() const {
    return truncation_position_ &&
           truncation_position_->delegate.get() == truncation_delegate_.get();
  }
  Range GetCharRangeByViewRect(RectF view_rect) const;
  std::vector<std::unique_ptr<MarkdownRenderNode>> nodes_;
  MarkdownRenderNode* root_{nullptr};
  MarkdownSourceMap source_map_;
  std::vector<Link> links_;
  std::vector<Image> images_;
  std::vector<InlineView> inline_views_;
  std::shared_ptr<MarkdownDrawable> truncation_delegate_;
  std::string truncation_id_;
  std::string cursor_id_;
  std::optional<TruncationPosition> truncation_position_;
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_RENDER_MARKDOWN_RENDER_NODE_OWNER_H_
