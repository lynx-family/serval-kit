// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_NODE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_NODE_H_
#include <limits>
#include <string>
#include <vector>

#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_definition.h"
#include "markdown/utils/markdown_node.h"
#include "textra/layout_definition.h"
#include "textra/text_line.h"
namespace serval::markdown {
class MarkdownRenderNode;
class MarkdownRenderNodeOwner;
class MarkdownContext;

class MarkdownLayoutNode : protected MarkdownNode {
 public:
  struct LayoutParams {
    float width{0};
    tttext::LayoutMode width_mode{tttext::LayoutMode::kDefinite};
    float height{0};
    tttext::LayoutMode height_mode{tttext::LayoutMode::kDefinite};
    int32_t max_lines{std::numeric_limits<int32_t>::max()};
    bool last_element{true};
  };
  struct LayoutResult {
    float width{0};
    float height{0};
    float baseline{0};
    int32_t char_count{0};
    int32_t line_count{0};
    bool overflow{false};
    // Overflowing content retained in this node, including clipped content.
    bool truncated{false};
  };
  struct AlignParams {
    PointF absolute_position{};
    int32_t absolute_char_pos{0};
  };
  struct TypewriterCursorMetrics {
    MeasureResult size{};
    MarkdownVerticalAlign vertical_align{MarkdownVerticalAlign::kBaseline};
    float vertical_align_length{0};
  };
  struct TypewriterInfo {
    float max_height{0};
    bool has_cursor{false};
    // Position within the queried subtree, for layout and platform alignment.
    PointF cursor_position{};
    // Bounds within the cursor's paragraph, for rendering after moves/scrolls.
    RectF cursor_bounds{};
  };
  enum class LayoutMainAxis { kVertical, kHorizontal };

 public:
  explicit MarkdownLayoutNode(MarkdownContext* context);
  ~MarkdownLayoutNode() override;

  int GetSign() const { return sign_; }
  void SetSign(int sign) { sign_ = sign; }

  void PrependChild(MarkdownLayoutNode* child);
  void AppendChild(MarkdownLayoutNode* child);
  void InsertBefore(MarkdownLayoutNode* child, MarkdownLayoutNode* sibling);
  void InsertAfter(MarkdownLayoutNode* child, MarkdownLayoutNode* sibling);
  void RemoveChild(MarkdownLayoutNode* child);
  MarkdownLayoutNode* GetParent() const;
  MarkdownLayoutNode* GetPrevious() const;
  MarkdownLayoutNode* GetNext() const;
  MarkdownLayoutNode* GetFirstChild() const;
  MarkdownLayoutNode* GetLastChild() const;
  int32_t GetChildCount() const;

  const Margins& GetMargins() const { return margins_; }
  void SetMargins(Margins margins) { margins_ = margins; }
  const Paddings& GetPaddings() const { return paddings_; }
  void SetPaddings(Paddings paddings) { paddings_ = paddings; }
  const Borders& GetBorders() const { return borders_; }
  void SetBorders(Borders borders) { borders_ = borders; }
  LayoutMainAxis GetLayoutMainAxis() const { return layout_main_axis_; }
  void SetLayoutMainAxis(LayoutMainAxis axis) { layout_main_axis_ = axis; }
  void EnableCollapseMargin(bool enable);

  // Scrollable content is laid out without a width limit and clipped to the
  // available size. Scroll offsets belong exclusively to the render tree.
  void SetScrollX(bool enable) { scroll_x_ = enable; }
  bool ScrollX() const { return scroll_x_; }
  void SetClipToBounds(bool clip) { clip_to_bounds_ = clip; }
  bool ClipToBounds() const { return scroll_x_ || clip_to_bounds_; }
  // Layout-thread local content and viewport dimensions.
  RectF GetContentRect() const;
  RectF GetViewportRect() const;

  LayoutResult Layout(LayoutParams params);
  void Align(AlignParams params);
  PointF GetAbsolutePosition() const { return absolute_position_; }
  int32_t GetAbsoluteCharPos() const { return absolute_char_pos_; }
  // Creates render nodes in the supplied owner and returns its new root.
  // Repeated calls share completed layout results and measured resources, and
  // copy node state. Finish layout/truncation before publishing any render tree.
  // Existing owner nodes remain held until Clear(); neither tree retains peers.
  MarkdownRenderNode* TakeRenderTree(MarkdownRenderNodeOwner* owner);
  int32_t GetCharCount() const;
  int32_t GetLineCount() const;
  // Line-end queries use completed layout and work before Align().
  void GetLineEndCharIndices(std::vector<int32_t>* result) const;
  // Line numbers are zero-based and character indices are absolute. A line
  // maps to its exclusive end. An interior end maps back to the earlier line,
  // and the final end maps to the number of laid-out lines.
  int32_t GetCharIndexByLineIndex(int32_t line_index) const;
  int32_t GetLineIndexByCharIndex(int32_t char_index) const;
  std::vector<std::string> GetLineTexts() const;
  // Query after Align(). Cursor metrics are measured on the layout thread;
  // no drawable is retained.
  TypewriterInfo CalculateTypewriterInfo(
      int32_t max_char_count,
      const TypewriterCursorMetrics* cursor = nullptr) const;
  bool HasLayout() const;
  RectF GetLayoutRect() const;
  void UpdateLayoutRect(RectF rect);

 protected:
  virtual LayoutResult OnLayout(LayoutParams params);
  virtual void OnAlign(AlignParams params);
  virtual void CollectLineEndCharIndices(std::vector<int32_t>* result,
                                         int32_t char_offset) const;
  // Keep paragraph and cell separators until the complete logical line is built.
  virtual void CollectLineTexts(std::vector<std::string>* result) const;
  // Internal queries and results use absolute character and position offsets.
  virtual TypewriterInfo OnCalculateTypewriterInfo(
      int32_t char_pos, const TypewriterCursorMetrics* cursor) const;
  const MarkdownLayoutNode& GetTypewriterChild(int32_t char_pos,
                                               bool has_cursor) const;
  void CleanChildrenLayoutResult();
  LayoutResult LayoutChildren(LayoutParams params, float offset_left,
                              float offset_top, float offset_right,
                              float offset_bottom);
  // Subclasses allocate through owner->CreateNode<T>(); nodes do not own peers.
  virtual MarkdownRenderNode* CreateRenderNode(MarkdownRenderNodeOwner* owner);
  virtual bool ForceAddTruncation();

  // for list item marker align
  virtual tttext::TextLine* GetMarkerBaseLine();

  float CollapseMargin(float margin_1, float margin_2) const;
  MarkdownContext* context_;
  int sign_{0};
  // Viewport constraints before measuring scrollable content.
  LayoutParams layout_params_;
  // Content dimensions; Layout() returns dimensions constrained to the viewport.
  LayoutResult layout_result_;
  std::vector<MarkdownLayoutNode*> layout_children_;

  // Viewport rect relative to the parent's content origin.
  RectF layout_rect_{0, 0, 0, 0};
  bool has_layout_{false};
  PointF absolute_position_{};
  int32_t absolute_char_pos_{0};

  Margins margins_;
  Paddings paddings_;
  Borders borders_{};
  LayoutMainAxis layout_main_axis_{LayoutMainAxis::kVertical};
  bool collapse_margin_{true};
  bool scroll_x_{false};
  bool clip_to_bounds_{false};

 private:
  MarkdownRenderNode* BuildRenderTree(MarkdownRenderNodeOwner* owner);
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_NODE_H_
