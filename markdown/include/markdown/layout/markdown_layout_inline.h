// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_INLINE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_INLINE_H_

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "markdown/layout/markdown_layout_node.h"
#include "markdown/style/markdown_style.h"
#include "markdown/utils/markdown_textlayout_headers.h"

namespace serval::markdown {

struct LayoutConstraints;
class LayoutPlaceholder;
class MarkdownDrawable;

// Textra positions the slot. RenderParagraph controls when to draw the view.
class LayoutViewSlot final : public tttext::RunDelegate {
 public:
  explicit LayoutViewSlot(MeasureResult size) : size_(size) {}
  float GetAdvance() const override { return size_.width_; }
  float GetAscent() const override { return -size_.baseline_; }
  float GetDescent() const override { return size_.height_ - size_.baseline_; }

 private:
  MeasureResult size_;
};

struct LayoutObject {
  uint32_t char_index_;
  bool is_block_view_{false};
  std::shared_ptr<MarkdownDrawable> drawable_;
  // Full-width views use a separate slot. Block replacements draw in the run.
  tttext::RunDelegate* block_slot_{nullptr};
  std::string alt_text_;
  // The placeholder owns the URL or view ID. The run retains the original
  // loaded image or view even when a wrapper handles measurement and drawing.
  const LayoutPlaceholder* placeholder_;
  MarkdownDrawable* loaded_resource_{nullptr};
};

class LayoutInline : public LayoutNode {
 public:
  tttext::Style style_;

 protected:
  LayoutInline(LayoutNodeType type, const tttext::Style& style)
      : LayoutNode(type), style_(style) {}
};

class LayoutText final : public LayoutInline {
 public:
  LayoutText(const tttext::Style& style, std::string text)
      : LayoutInline(LayoutNodeType::kText, style), text_(std::move(text)) {}

  void AppendToParagraph(tttext::Paragraph& paragraph) const;
  std::string text_;
};

class LayoutPlaceholder final : public LayoutInline {
 public:
  struct ImageCaption {
    std::string text_;
    tttext::ParagraphStyle style_;
    MarkdownCaptionPosition position_{MarkdownCaptionPosition::kBottom};
    MarkdownTextAlign align_{MarkdownTextAlign::kCenter};
  };
  struct Image {
    std::string url_;
    float width_{-1};
    float height_{-1};
    std::optional<ImageCaption> caption_{};
    MarkdownImageStylePart image_style_{.enable_alt_text_ = true};
  };
  struct InlineView {
    std::string id_;
    bool is_block_{false};
  };
  struct Formula {
    std::string text_;
    bool display_{false};
  };
  struct Replacement {
    void* data_{nullptr};  // Borrowed from the caller for every layout pass.
    int32_t node_id_{0};
    bool is_block_{false};
  };
  struct InlineSpace {
    float width_{0};
  };
  struct DoubleBracketRef {
    std::string text_;
    MarkdownRefStyle style_{};
  };
  using Payload = std::variant<Image, InlineView, Formula, Replacement,
                               InlineSpace, DoubleBracketRef>;

  LayoutPlaceholder(const tttext::Style& style, Payload payload,
                    std::string alt_text = {})
      : LayoutInline(LayoutNodeType::kPlaceholder, style),
        payload_(std::move(payload)),
        alt_text_(std::move(alt_text)) {}

  bool IsGhost() const {
    return std::holds_alternative<InlineSpace>(payload_) ||
           std::holds_alternative<DoubleBracketRef>(payload_);
  }

  bool IsBlockView() const {
    const auto* view = std::get_if<InlineView>(&payload_);
    return view && view->is_block_;
  }

  void AppendToParagraph(tttext::Paragraph& paragraph,
                         const LayoutConstraints& limits,
                         std::vector<LayoutObject>& objects) const;
  Payload payload_;
  std::string alt_text_;

 private:
  std::shared_ptr<MarkdownDrawable> CreateDrawable(
      const LayoutConstraints& limits, LayoutObject& object) const;
  static std::shared_ptr<MarkdownDrawable> LoadImage(
      const Image& image, const LayoutConstraints& limits,
      LayoutObject& object);
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_INLINE_H_
