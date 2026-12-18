// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout_inline.h"

#include <utility>

#include "markdown/element/markdown_context.h"
#include "markdown/element/markdown_run_delegates.h"
#include "markdown/layout/markdown_layout_block.h"
#include "markdown/parser/markdown_resource_loader.h"

namespace serval::markdown {

void LayoutText::AppendToParagraph(tttext::Paragraph& paragraph) const {
  paragraph.AddTextRun(&style_, text_.data(),
                       static_cast<uint32_t>(text_.size()));
}

void LayoutPlaceholder::AppendToParagraph(
    tttext::Paragraph& paragraph, const LayoutConstraints& limits,
    std::vector<LayoutObject>& objects) const {
  LayoutObject object{.char_index_ = paragraph.GetCharCount(),
                      .alt_text_ = alt_text_,
                      .placeholder_ = this};
  auto& drawable = object.drawable_;
  drawable = CreateDrawable(limits, object);
  if (drawable && IsBlockView()) {
    auto size =
        drawable->Measure({.width_ = limits.block_view_width_,
                           .width_mode_ = tttext::LayoutMode::kDefinite,
                           .height_ = limits.height_,
                           .height_mode_ = tttext::LayoutMode::kAtMost});
    size.width_ = limits.width_;
    auto slot = std::make_shared<LayoutViewSlot>(size);
    object.is_block_view_ = true;
    object.block_slot_ = slot.get();
    objects.push_back(std::move(object));
    paragraph.AddShapeRun(&style_, std::move(slot), false);
    return;
  }
  const auto* replacement = std::get_if<Replacement>(&payload_);
  object.is_block_view_ = drawable && replacement && replacement->is_block_;
  if (!drawable) {
    const auto* image = std::get_if<Image>(&payload_);
    const auto& alt_text = object.alt_text_;
    if (!alt_text.empty() && (!image || image->image_style_.enable_alt_text_)) {
      drawable =
          MarkdownTextDelegate::FromText(limits.context_, alt_text, style_);
    } else {
      drawable = std::make_shared<MarkdownEmptySpaceDelegate>(0);
    }
  }
  drawable->Measure({.width_ = limits.width_,
                     .width_mode_ = tttext::LayoutMode::kAtMost,
                     .height_ = limits.height_,
                     .height_mode_ = tttext::LayoutMode::kAtMost});
  // Spacing and reference badges do not consume a source character.
  if (IsGhost()) {
    paragraph.AddGhostShapeRun(&style_, std::move(drawable));
  } else {
    paragraph.AddShapeRun(&style_, drawable, false);
    objects.push_back(std::move(object));
  }
}

std::shared_ptr<MarkdownDrawable> LayoutPlaceholder::LoadImage(
    const Image& image, const LayoutConstraints& limits, LayoutObject& object) {
  auto* loader = limits.context_->GetResourceLoader();
  if (!loader) {
    return nullptr;
  }
  const auto& image_style = image.image_style_;
  auto load = [&](const std::string& url) {
    return loader->LoadImage(url.c_str(), image.width_, image.height_,
                             limits.width_, limits.height_,
                             image_style.radius_);
  };
  auto drawable = load(image.url_);
  if (!drawable && !image_style.alt_image_.empty()) {
    drawable = load(image_style.alt_image_);
  }
  if (!drawable) {
    return nullptr;
  }
  object.loaded_resource_ = drawable.get();
  if (!image.caption_) {
    return drawable;
  }
  const auto& caption = *image.caption_;
  auto text = tttext::Paragraph::Create();
  text->SetParagraphStyle(&caption.style_);
  if (limits.context_->GetAllowBreakAroundPunctuation()) {
    text->GetParagraphStyle().AllowBreakAroundPunctuation(true);
  }
  text->AddTextRun(nullptr, caption.text_.c_str());
  return std::make_shared<ImageWithCaption>(
      limits.context_, std::move(drawable), std::move(text), caption.position_,
      caption.align_);
}

std::shared_ptr<MarkdownDrawable> LayoutPlaceholder::CreateDrawable(
    const LayoutConstraints& limits, LayoutObject& object) const {
  auto* context = limits.context_;
  auto* loader = context->GetResourceLoader();
  const float width = limits.width_;
  const float font_size = style_.GetTextSize();
  if (auto* space = std::get_if<InlineSpace>(&payload_)) {
    return std::make_shared<MarkdownEmptySpaceDelegate>(space->width_);
  }
  if (auto* ref = std::get_if<DoubleBracketRef>(&payload_)) {
    auto element = std::make_shared<MarkdownParagraphElement>();
    element->SetParagraph(tttext::Paragraph::Create());
    element->GetParagraph()->AddTextRun(&style_, ref->text_.c_str());
    return std::make_shared<MarkdownRefDelegate>(context->shared_from_this(),
                                                 std::move(element),
                                                 ref->style_, font_size);
  }
  if (const auto* image = std::get_if<Image>(&payload_)) {
    return LoadImage(*image, limits, object);
  }
  auto& alt_text = object.alt_text_;
  if (auto* formula = std::get_if<Formula>(&payload_)) {
    if (alt_text.empty()) {
      alt_text = formula->text_;
    }
    if (loader) {
      auto drawable = loader->LoadFormula(formula->text_.c_str(), font_size,
                                          style_.GetForegroundColor(), width,
                                          formula->display_);
      if (drawable) {
        return drawable;
      }
    }
    return MarkdownTextDelegate::FromText(context, alt_text, style_);
  } else if (loader) {
    const auto* view = std::get_if<InlineView>(&payload_);
    std::shared_ptr<MarkdownDrawable> drawable;
    if (view) {
      const float view_width =
          view->is_block_ ? limits.block_view_width_ : width;
      drawable = loader->LoadInlineView(view->id_.c_str(), view_width, -1);
      object.loaded_resource_ = drawable.get();
      if (view->is_block_) {
        return drawable;
      }
    } else {
      const auto& replacement = std::get<Replacement>(payload_);
      auto result = loader->LoadReplacementView(
          replacement.data_, replacement.node_id_, width, limits.height_);
      if (!result.view_) {
        return nullptr;
      }
      drawable = std::move(result.view_);
      object.loaded_resource_ = drawable.get();
      alt_text = std::move(result.alt_text_);
      if (replacement.is_block_) {
        return std::make_shared<BlockViewWrapper>(std::move(drawable), 0);
      }
    }
    if (drawable) {
      return std::make_shared<MarkdownInlineViewWrapper>(
          std::move(drawable), font_size, view != nullptr);
    }
  }
  return nullptr;
}

}  // namespace serval::markdown
