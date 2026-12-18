// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/parser/builder/markdown_layout_inline_builder.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "markdown/element/markdown_attachments.h"
#include "markdown/element/markdown_context.h"
#include "markdown/parser/builder/markdown_layout_tree_builder.h"
#include "markdown/parser/embed/markdown_parser_embed.h"
#include "markdown/utils/markdown_screen_metrics.h"
#include "markdown/utils/markdown_string_utils.h"

namespace serval::markdown {
namespace {

using Type = MarkdownDomType;

std::optional<std::string_view> InlineText(const MarkdownDomNode& node) {
  switch (node.GetType()) {
    case Type::kEscape:
    case Type::kHtmlEntity:
      if (node.GetFirstChild()) {
        return std::nullopt;
      }
      [[fallthrough]];
    case Type::kRawText:
      return static_cast<const MarkdownDomRawText&>(node).GetText();
    case Type::kBreakLine:
      return "\n";
    case Type::kInlineHtml:
      if (static_cast<const MarkdownDomHtmlNode&>(node).GetTag() == "br") {
        return "\n";
      }
      break;
    default:
      break;
  }
  return std::nullopt;
}

// A reference is a single ghost run. Its label has its own character space.
std::string ReferenceLabel(const MarkdownDomNode& ref, int32_t& node_id) {
  std::string text;
  auto* node = ref.GetFirstChild();
  while (node) {
    ++node_id;
    auto& dom = *static_cast<const MarkdownDomNode*>(node);
    if (auto label = InlineText(dom)) {
      text += *label;
    } else if (node->GetFirstChild()) {
      node = node->GetFirstChild();
      continue;
    }
    while (node != &ref && !node->GetNext()) {
      node = node->GetParent();
    }
    node = node == &ref ? nullptr : node->GetNext();
  }
  return text;
}

void ApplySolidDecoration(tttext::Style& text, tttext::DecorationType type) {
  text.SetDecorationType(type);
  text.SetDecorationStyle(tttext::LineType::kSolid);
  text.SetDecorationColor(text.GetForegroundColor());
  text.SetDecorationThicknessMultiplier(1);
}

}  // namespace

struct MarkdownLayoutInlineBuilder::InlineFrame {
  MarkdownDomNode* next;
  tttext::Style style;
  int32_t start{0};
  const MarkdownDomLink* link{nullptr};
  std::unique_ptr<MarkdownTextAttachment> attachment;
  float right_space{0};
  int32_t runs_before_style{0};
  int32_t runs_after_style{0};
};

MarkdownLayoutInlineBuilder::MarkdownLayoutInlineBuilder(
    MarkdownLayoutTreeBuilder& builder, LayoutParagraph* paragraph)
    : builder_(builder), paragraph_(paragraph) {}

void MarkdownLayoutInlineBuilder::Build(const MarkdownDomNode& parent) {
  Build(parent, paragraph_->paragraph_style_.GetDefaultStyle());
}

void MarkdownLayoutInlineBuilder::Build(const MarkdownDomNode& parent,
                                        const tttext::Style& text) {
  // A selected table is built in full, including all of its cell contents.
  const bool slice =
      builder_.content_range_ && parent.GetType() != Type::kTableCell;
  std::vector<InlineFrame> stack;
  stack.push_back(
      {static_cast<MarkdownDomNode*>(parent.GetFirstChild()), text});
  while (!stack.empty()) {
    auto& frame = stack.back();
    auto* node = frame.next;
    if (!node) {
      if (slice && paragraph_->GetChildCount() == frame.runs_after_style) {
        // No content survived inside the delimiters. Undo any leading spaces.
        while (paragraph_->GetChildCount() > frame.runs_before_style) {
          builder_.tree_.RemoveLastLeaf();
        }
      } else {
        FinishScope(frame);
      }
      stack.pop_back();
      continue;
    }
    frame.next = static_cast<MarkdownDomNode*>(node->GetNext());
    if (slice && !builder_.IntersectsContent(*node)) {
      continue;
    }
    ++builder_.node_id_;

    if (auto text = InlineText(*node)) {
      auto source = node->GetSourceRange();
      // Entities, breaks and placeholders are indivisible. Only raw text
      // has a one-to-one correspondence with its source code points.
      if (slice && node->GetType() == Type::kRawText) {
        const auto range = *builder_.content_range_;
        if (source.start_ < range.start_) {
          text->remove_prefix(UTF8IndexToCIndex(text->data(), text->size(),
                                                range.start_ - source.start_));
          source.start_ = range.start_;
        }
        if (source.end_ > range.end_) {
          *text =
              text->substr(0, UTF8IndexToCIndex(text->data(), text->size(),
                                                range.end_ - source.start_));
          source.end_ = range.end_;
        }
      }
      AppendTextRun(*text, source, frame.style);
      continue;
    }
    last_text_ = nullptr;
    switch (node->GetType()) {
      case Type::kFormula:
      case Type::kPlaceHolder:
        AppendFormulaOrReplacement(*node, frame.style, /*is_block=*/false);
        break;
      case Type::kImage: {
        const auto& image = static_cast<const MarkdownDomImage&>(*node);
        AppendObject(image, frame.style, ImagePayload(image, frame.style),
                     std::string(image.GetAltText()));
        break;
      }
      case Type::kDoubleBracket:
        AppendReference(*node, frame.style);
        break;
      default: {
        InlineFrame child{static_cast<MarkdownDomNode*>(node->GetFirstChild()),
                          frame.style, offset_};
        child.runs_before_style = paragraph_->GetChildCount();
        ApplyInlineStyle(*node, child);
        child.runs_after_style = paragraph_->GetChildCount();
        stack.push_back(std::move(child));
        break;
      }
    }
  }
}

void MarkdownLayoutInlineBuilder::AppendFormulaOrReplacement(
    MarkdownDomNode& node, tttext::Style style, bool is_block) {
  if (node.GetType() == Type::kFormula) {
    const auto& formula = static_cast<const MarkdownDomFormula&>(node);
    AppendObject(node, style,
                 LayoutPlaceholder::Formula{formula.GetText(), is_block},
                 formula.GetAltText());
    return;
  }

  auto* data = static_cast<MarkdownDomPlaceHolder&>(node).GetData();
  style.SetVerticalAlignment(is_block
                                 ? tttext::CharacterVerticalAlignment::kTop
                                 : tttext::CharacterVerticalAlignment::kMiddle);
  AppendObject(node, style,
               LayoutPlaceholder::Replacement{data ? data : &node,
                                              builder_.node_id_, is_block});
}

void MarkdownLayoutInlineBuilder::Advance(Range source, int32_t count) {
  const auto start = offset_;
  offset_ += count;
  if (source.start_ < source.end_) {
    paragraph_->source_mappings_.push_back({source, {start, offset_}});
  }
}

void MarkdownLayoutInlineBuilder::AppendTextRun(std::string_view text,
                                                Range range,
                                                const tttext::Style& style) {
  if (text.empty()) {
    return;
  }
  // Only join adjacent text within the same style and semantic scope.
  if (last_text_ && last_text_->GetSourceRange().end_ == range.start_) {
    last_text_->text_ += text;
    last_text_->SetSourceRange(
        {last_text_->GetSourceRange().start_, range.end_});
  } else {
    last_text_ = MarkdownLayoutTreeBuilder::AppendText(
        builder_.tree_, paragraph_, std::string(text), &style);
    last_text_->SetSourceRange(range);
  }
  Advance(range, std::count_if(text.begin(), text.end(), IsUtf8StartByte));
}

void MarkdownLayoutInlineBuilder::AppendObject(
    const MarkdownDomNode& node, const tttext::Style& style,
    LayoutPlaceholder::Payload payload, std::string alt_text) {
  auto* run = MarkdownLayoutTreeBuilder::AppendPlaceholder(
      builder_.tree_, paragraph_, std::move(payload), std::move(alt_text),
      &style);
  run->SetSourceRange(node.GetSourceRange());
  if (!run->IsGhost()) {
    Advance(node.GetSourceRange(), 1);
    auto& paragraph_style = paragraph_->paragraph_style_;
    paragraph_style.SetLineHeightInPxAtLeast(
        paragraph_style.GetLineHeightInPx());
  }
}

LayoutPlaceholder::Payload MarkdownLayoutInlineBuilder::ImagePayload(
    const MarkdownDomImage& image, const tttext::Style& run_style) const {
  const auto url = image.GetUrl();
  constexpr std::string_view kInline = "inlineview://";
  constexpr std::string_view kBlock = "blockview://";
  const bool block = BeginsWith(url, kBlock);
  if (block || BeginsWith(url, kInline)) {
    return LayoutPlaceholder::InlineView{
        std::string(url.substr(block ? kBlock.size() : kInline.size())), block};
  }

  const auto& defaults = builder_.style_.image_;
  LayoutPlaceholder::Image payload{
      std::string(url),
      image.GetWidth() > 0 ? MarkdownScreenMetrics::DPToPx(image.GetWidth())
                           : defaults.size_.width_,
      image.GetHeight() > 0 ? MarkdownScreenMetrics::DPToPx(image.GetHeight())
                            : defaults.size_.height_,
      std::nullopt, defaults.image_};
  if (!image.GetCaption().empty()) {
    const auto& caption = builder_.style_.image_caption_;
    // The caption is part of the inline image and has no block of its own.
    tttext::ParagraphStyle style;
    style.SetDefaultStyle(run_style);
    builder_.ApplyParagraphStyle(caption.base_, style,
                                 /*include_background=*/true);
    payload.caption_ = LayoutPlaceholder::ImageCaption{
        std::string(image.GetCaption()), std::move(style),
        caption.image_caption_.caption_position_, caption.base_.text_align_};
  }
  return payload;
}

void MarkdownLayoutInlineBuilder::AppendReference(const MarkdownDomNode& node,
                                                  tttext::Style style) {
  const auto& ref = builder_.style_.ref_;
  builder_.ApplyTextStyle(ref.base_, style);
  style.SetBackgroundColor(tttext::TTColor(0));
  AppendObject(node, style,
               LayoutPlaceholder::DoubleBracketRef{
                   ReferenceLabel(node, builder_.node_id_), ref});
}

void MarkdownLayoutInlineBuilder::AppendSpace(float width,
                                              const tttext::Style& style) {
  if (width != 0) {
    MarkdownLayoutTreeBuilder::AppendPlaceholder(
        builder_.tree_, paragraph_, LayoutPlaceholder::InlineSpace{width}, {},
        &style);
  }
}

void MarkdownLayoutInlineBuilder::FinishScope(InlineFrame& frame) {
  if (frame.start < offset_) {
    if (frame.link) {
      paragraph_->links_.push_back({{frame.start, offset_},
                                    frame.link->GetUrl(),
                                    frame.link->GetTitle()});
    }
    if (frame.attachment) {
      frame.attachment->start_index_ = frame.start;
      frame.attachment->end_index_ = offset_;
      paragraph_->inline_attachments_.emplace_back(std::move(frame.attachment));
    }
  }
  AppendSpace(frame.right_space, frame.style);
  last_text_ = nullptr;
}

void MarkdownLayoutInlineBuilder::ApplyInlineStyle(const MarkdownDomNode& node,
                                                   InlineFrame& frame) {
  const auto& styles = builder_.style_;
  auto& text = frame.style;
  switch (node.GetType()) {
    case Type::kBold:
    case Type::kBoldItalic:
      builder_.ApplyTextStyle(styles.bold_.base_, text);
      if (node.GetType() == Type::kBoldItalic) {
        builder_.ApplyTextStyle(styles.italic_.base_, text);
      }
      break;
    case Type::kItalic:
      builder_.ApplyTextStyle(styles.italic_.base_, text);
      break;
    case Type::kDelete:
      ApplySolidDecoration(text, tttext::DecorationType::kLineThrough);
      break;
    case Type::kLink:
      frame.link = static_cast<const MarkdownDomLink*>(&node);
      builder_.ApplyTextStyle(styles.link_.base_, text);
      MarkdownParserEmbed::SetDecorationStyle(styles.link_.decoration_, &text);
      break;
    case Type::kInlineCode:
      ApplyBox(frame, styles.inline_code_);
      break;
    case Type::kDoubleBraces:
      ApplyBox(frame, styles.double_braces_,
               &styles.double_braces_.background_);
      break;
    case Type::kInlineHtml:
      ApplyHtmlStyle(static_cast<const MarkdownDomHtmlNode&>(node), frame);
      break;
    default:
      break;
  }
}

void MarkdownLayoutInlineBuilder::ApplyHtmlStyle(
    const MarkdownDomHtmlNode& html, InlineFrame& frame) {
  const auto& styles = builder_.style_;
  const auto& tag = html.GetTag();
  if (tag != "span") {
    if (tag == "b" || tag == "strong") {
      builder_.ApplyTextStyle(styles.bold_.base_, frame.style);
    } else if (tag == "i" || tag == "em") {
      builder_.ApplyTextStyle(styles.italic_.base_, frame.style);
    } else if (tag == "s" || tag == "del" || tag == "strike") {
      ApplySolidDecoration(frame.style, tttext::DecorationType::kLineThrough);
    } else if (tag == "u" || tag == "ins") {
      ApplySolidDecoration(frame.style, tttext::DecorationType::kUnderLine);
    } else if (tag == "code") {
      ApplyBox(frame, styles.inline_code_);
    } else if (tag == "mark") {
      ApplyBox(frame, styles.mark_, &styles.mark_.background_);
    }
    return;
  }

  constexpr std::string_view kSeparators = " \t";
  const auto& classes = html.GetClass();
  auto start = classes.find_first_not_of(kSeparators);
  while (start != std::string::npos) {
    const auto end = classes.find_first_of(kSeparators, start);
    const auto name = classes.substr(start, end - start);
    start = classes.find_first_not_of(kSeparators, end);

    const auto it = styles.span_styles_.find(name);
    if (it == styles.span_styles_.end()) {
      continue;
    }
    const auto& span = it->second;
    ApplyBox(frame, span, &span.background_);
    MarkdownParserEmbed::SetDecorationStyle(span.decoration_, &frame.style);
    frame.style.SetVerticalAlignment(
        MarkdownParserEmbed::ConvertVerticalAlign(span.align_.vertical_align_));
  }
}

template <typename T>
void MarkdownLayoutInlineBuilder::ApplyBox(
    InlineFrame& frame, const T& source,
    const MarkdownBackgroundStylePart* background) {
  builder_.ApplyTextStyle(source.base_, frame.style);
  const auto& block = source.block_;
  const auto& border = source.border_;
  AppendSpace(block.margin_left_ + block.padding_left_ + border.border_width_,
              frame.style);
  frame.right_space +=
      block.margin_right_ + block.padding_right_ + border.border_width_;

  if (block.padding_left_ || block.padding_right_ || border.border_width_ ||
      (background && !background->background_image_.empty())) {
    frame.style.SetBackgroundColor(tttext::TTColor(0));
    auto* context = builder_.context_;
    frame.attachment = MarkdownParserEmbed::CreateInlineAttachment(
        source.base_, block, border, background,
        builder_.style_.normal_text_.base_.font_size_,
        context ? context->GetResourceLoader() : nullptr, context);
  }
}

}  // namespace serval::markdown
