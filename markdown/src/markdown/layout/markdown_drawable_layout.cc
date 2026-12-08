// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/layout/markdown_layout.h"

#include <utility>

#include "markdown/element/markdown_run_delegates.h"
#include "markdown/parser/embed/markdown_parser_embed.h"

namespace serval::markdown {

void MarkdownRunPlaceholder::Draw(tttext::ICanvasHelper* canvas, float x,
                                  float y) {
  if (drawable_ && (list_marker_width_ == 0 || GetAdvance() > 0)) {
    drawable_->Draw(canvas, x, y);
  }
}

MeasureResult MarkdownRunPlaceholder::OnMeasure(MeasureSpec spec) {
  if (list_marker_width_ > 0) {
    spec.width_ -= list_marker_width_;
    // Platform image loaders treat a non-positive maximum as unconstrained.
    if (spec.width_ <= 0) {
      return {};
    }
  }
  if (pending_) {
    drawable_ = MarkdownLayout::LoadDrawable(
        &pending_->document, pending_->paragraph, pending_->request,
        spec.width_, spec.height_);
    pending_.reset();
  }
  return drawable_ ? drawable_->Measure(spec) : MeasureResult{};
}

std::shared_ptr<MarkdownDrawable> MarkdownLayout::LoadDrawable(
    MarkdownDocument* document, MarkdownParagraphElement& element,
    const MarkdownDrawableRequest& request, float width, float height) {
  auto* loader = document->GetResourceLoader();
  if (const auto* image = std::get_if<MarkdownImageRequest>(&request)) {
    return LoadImage(document, element, *image, width, height);
  }
  if (const auto* view = std::get_if<MarkdownViewRequest>(&request)) {
    auto drawable =
        loader ? loader->LoadInlineView(view->id.c_str(), width, -1) : nullptr;
    if (!drawable) {
      return nullptr;
    }
    if (element.HasDocumentOffset()) {
      const auto char_index =
          element.GetCharStart() +
          element.shape_run_alt_texts_[view->alt_index].offset_in_element;
      document->AddInlineView({view->id, static_cast<int32_t>(char_index),
                               view->is_block, drawable.get()});
    }
    if (view->is_block) {
      return std::make_shared<BlockViewWrapper>(
          std::move(drawable),
          element.GetParagraph()->GetParagraphStyle().GetHangingIndentInPx());
    }
    return std::make_shared<MarkdownInlineViewWrapper>(std::move(drawable),
                                                       view->font_size, true);
  }
  if (const auto* formula = std::get_if<MarkdownFormulaRequest>(&request)) {
    const auto& source = element.shape_run_alt_texts_[formula->alt_index].text;
    const auto& style = formula->text_style;
    if (loader) {
      const auto delimiter = formula->delimiter_size;
      const auto body = source.substr(delimiter, source.size() - 2 * delimiter);
      if (auto drawable = loader->LoadFormula(body.c_str(), style.GetTextSize(),
                                              style.GetForegroundColor(), width,
                                              formula->display)) {
        return drawable;
      }
    }
    return MarkdownTextDelegate::FromText(document->GetContextPtr(), source,
                                          style);
  }
  if (!loader) {
    return nullptr;
  }
  const auto& replacement = std::get<MarkdownReplacementRequest>(request);
  auto result = loader->LoadReplacementView(replacement.data.get(),
                                            replacement.node_id, width, height);
  if (!result.view_) {
    return nullptr;
  }
  auto& alt = element.shape_run_alt_texts_[replacement.alt_index];
  alt.text = std::move(result.alt_text_);
  document->AddInlineView(
      {std::to_string(replacement.node_id),
       static_cast<int32_t>(element.GetCharStart() + alt.offset_in_element),
       false, result.view_.get()});
  return std::make_shared<MarkdownInlineViewWrapper>(std::move(result.view_),
                                                     replacement.font_size);
}

std::shared_ptr<MarkdownDrawable> MarkdownLayout::LoadImage(
    MarkdownDocument* document, const MarkdownElement& element,
    const MarkdownImageRequest& request, float max_width, float layout_height) {
  auto* loader = document->GetResourceLoader();
  const auto& style = document->GetStyle();
  const auto& image_style = style.image_.image_;
  const float max_height = request.embed ? -1 : layout_height;
  std::shared_ptr<MarkdownDrawable> image;
  if (loader && (request.embed || !request.url.empty())) {
    image =
        loader->LoadImage(request.url.c_str(), request.width, request.height,
                          max_width, max_height, image_style.radius_);
    if (!image && request.embed && !image_style.alt_image_.empty()) {
      image = loader->LoadImage(image_style.alt_image_.c_str(), request.width,
                                request.height, max_width, max_height,
                                image_style.radius_);
    }
  }

  const auto& [offset_in_element, alt] =
      element.shape_run_alt_texts_[request.alt_index];
  if (image) {
    if (element.HasDocumentOffset()) {
      document->AddImage(
          {request.url,
           static_cast<int32_t>(element.GetCharStart() + offset_in_element),
           image.get()});
    }
    if (!request.embed || request.embed->caption.empty()) {
      return image;
    }
    const auto& caption = request.embed->caption;
    const auto& caption_style = style.image_caption_;
    auto text_style = request.text_style;
    auto paragraph = tttext::Paragraph::Create();
    MarkdownParserEmbed::SetTTStyleByMarkdownBaseStyle(
        document, caption_style.base_, &text_style);
    MarkdownParserEmbed::SetParagraphStyle(
        document, caption_style.base_, &paragraph->GetParagraphStyle(), nullptr,
        request.embed->line_height_rule);
    document->ResolveParagraphTruncation(paragraph->GetParagraphStyle(),
                                         max_width);
    paragraph->AddTextRun(&text_style, caption.c_str(),
                          static_cast<uint32_t>(caption.size()));
    return std::make_shared<ImageWithCaption>(
        document->GetContextPtr(), std::move(image), std::move(paragraph),
        caption_style.image_caption_.caption_position_,
        caption_style.base_.text_align_);
  }
  if (alt.empty()) {
    return nullptr;
  }
  if (!request.embed) {
    return MarkdownTextDelegate::FromText(document->GetContextPtr(), alt,
                                          request.text_style);
  }
  const auto& alt_paragraph = request.embed->alt_paragraph;
  if (!alt_paragraph) {
    return nullptr;
  }
  float width = request.width;
  float height = request.height;
  if (max_width > 0 && width > max_width) {
    height *= max_width / width;
    width = max_width;
  }
  alt_paragraph->MeasureDelegates({.width_ = width > 0 ? width : max_width,
                                   .width_mode_ = tttext::LayoutMode::kAtMost});
  return std::make_shared<MarkdownTextDelegate>(
      document->GetContextPtr(), alt_paragraph->TakeParagraph(), width, height);
}

}  // namespace serval::markdown
