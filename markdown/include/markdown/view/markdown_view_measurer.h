// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_VIEW_MARKDOWN_VIEW_MEASURER_H_
#define MARKDOWN_INCLUDE_MARKDOWN_VIEW_MARKDOWN_VIEW_MEASURER_H_
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include "markdown/element/markdown_context.h"
#include "markdown/element/markdown_document.h"
#include "markdown/element/markdown_drawable.h"
#include "markdown/layout/markdown_layout.h"
#include "markdown/parser/markdown_resource_loader.h"
#include "markdown/utils/markdown_value.h"
namespace serval::markdown {
enum class MarkdownAnimationType {
  kNone,
  kTypewriter,
  kLineExpand,
};
enum class SourceType { kPlainText, kMarkdown };

// Layout snapshots for the same content share one renderer-to-layout buffer.
class DrawableViewportBuffer {
 public:
  void Publish(RectF rect);
  bool Consume(RectF& rect);

 private:
  std::mutex mutex_;
  RectF rect_;
  bool pending_{false};
};

class MarkdownViewMeasurer {
 public:
  MarkdownViewMeasurer() = delete;
  explicit MarkdownViewMeasurer(
      std::shared_ptr<MarkdownContext> context,
      MarkdownResourceLoader* resource_loader = nullptr);
  ~MarkdownViewMeasurer() = default;

  void SetResourceLoader(MarkdownResourceLoader* resource_loader);
  void SetEventListener(MarkdownEventListener* event_listener);

  void SetContent(std::string_view content);
  void SetContentID(std::string_view id);
  void SetContentRange(Range range);
  int32_t GetContentStart() const { return content_start_; }
  int32_t GetContentEnd() const { return content_end_; }
  void SetParserType(std::string_view parser_type, void* parser_ud = nullptr);
  void SetSourceType(SourceType type);

  void SetStyle(const ValueMap& style_map);
  void SetStyle(const MarkdownStyle& style);
  void ApplyStyleInRange(const ValueMap& style_map, int32_t char_start,
                         int32_t char_end);

  void SetTextMaxLines(int32_t max_lines);
  void SetMaxHeight(float max_height);
  void SetEnableBreakAroundPunctuation(bool allow);
  void SetEnableSyntaxCompletion(bool enable);
  void SetTrimParagraphSpaces(bool trim);
  void SetPaddings(Paddings paddings);

  bool IsNeedsMeasure() const { return needs_measure_; }
  void EnableDrawableLazyLoad(bool enable);
  std::shared_ptr<DrawableViewportBuffer> GetDrawableViewportBuffer() const {
    return viewport_buffer_;
  }
  bool DrawableLazyLoadEnabled() const { return viewport_buffer_ != nullptr; }
  bool SetPresetVisibleRect(RectF rect);
  void ClearPresetVisibleRect() { preset_rect_ = {}; }
  void SetDrawablePreloadMargin(float margin);
  bool RefreshDrawableViewport();

  void NeedsMeasure();

  SizeF Measure(MeasureSpec spec);
  SizeF GetMeasuredSize() const { return {measured_width_, measured_height_}; }

  void Align();

  void InitialDocument();
  bool DidLayoutInLastMeasure() const { return did_layout_in_last_measure_; }

  std::shared_ptr<MarkdownDocument> GetDocument();

 private:
  std::shared_ptr<MarkdownDocument> document_;
  void ResetDrawableViewport(bool enable);
  bool IncludeDrawableViewport(RectF rect);
  std::shared_ptr<DrawableViewportBuffer> viewport_buffer_;
  RectF renderer_viewport_;
  DrawableLoadWindow drawable_window_;
  RectF preset_rect_;
  float preload_margin_{0};
  std::string content_;
  std::string content_id_;
  MarkdownStyle style_{};
  int32_t text_max_lines_{-1};
  float max_height_{0};
  int32_t content_start_{0};
  int32_t content_end_{std::numeric_limits<int32_t>::max()};
  bool break_around_punctuation_{false};
  bool enable_syntax_completion_{false};
  bool trim_paragraph_spaces_{false};

  std::string parser_type_{};
  void* parser_ud_{nullptr};
  SourceType source_type_{SourceType::kMarkdown};

  MeasureSpec last_measure_spec_{};
  float measured_width_{0};
  float measured_height_{0};
  bool needs_measure_{true};
  bool did_layout_in_last_measure_{false};

  Paddings paddings_{};
  std::shared_ptr<MarkdownContext> context_{nullptr};
  MarkdownResourceLoader* resource_loader_{nullptr};
  MarkdownEventListener* event_listener_{nullptr};
};
}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_VIEW_MARKDOWN_VIEW_MEASURER_H_
