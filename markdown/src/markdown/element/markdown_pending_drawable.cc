// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/element/markdown_pending_drawable.h"

#include <algorithm>
#include <utility>

#include "markdown/element/markdown_document.h"
#include "markdown/element/markdown_run_delegates.h"
#include "markdown/parser/embed/markdown_parser_embed.h"

namespace serval::markdown {

namespace {
class PlaceholderBox final : public MarkdownDrawable {
 public:
  explicit PlaceholderBox(InlineViewPlaceholderSpec spec) : spec_(spec) {}
  void Draw(tttext::ICanvasHelper*, float, float) override {}
  MarkdownVerticalAlign GetVerticalAlign() const override {
    return spec_.vertical_align_;
  }
  float GetVerticalAlignLength() const override {
    return spec_.vertical_align_length_;
  }

 protected:
  MeasureResult OnMeasure(MeasureSpec) override { return spec_.size_; }

 private:
  InlineViewPlaceholderSpec spec_;
};

std::shared_ptr<MarkdownDrawable> ImagePlaceholder(
    const MarkdownImageRequest& request, SizeF size, float max_width,
    float max_height) {
  float width = size.width_;
  float height = size.height_;
  if (!(width > 0 && height > 0)) {
    width = request.width > 0 ? request.width : request.height;
    if (width <= 0)
      width = request.text_style.GetTextSize();
    height = request.height > 0 ? request.height : width;
  }
  float scale = 1;
  if (width > max_width && max_width >= 0)
    scale = max_width / width;
  if (max_height > 0 && height > max_height)
    scale = std::min(scale, max_height / height);
  return std::make_shared<PlaceholderBox>(InlineViewPlaceholderSpec{
      {width * scale, height * scale, height * scale}});
}

std::shared_ptr<MarkdownDrawable> ViewPlaceholder(
    InlineViewPlaceholderSpec spec, float font, float line_height) {
  if (!(spec.size_.width_ >= 0 && spec.size_.height_ >= 0)) {
    spec.size_ = {font, line_height, CenteredInlineBaseline(line_height, font)};
    spec.vertical_align_ = MarkdownVerticalAlign::kCenter;
  }
  return std::make_shared<PlaceholderBox>(spec);
}
}  // namespace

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
    auto* deferred_runs = pending_->document.deferred_runs_;
    if (!drawable_ || !deferred_runs) {
      auto* placeholders =
          deferred_runs ? pending_->document.GetResourceLoader() : nullptr;
      auto result = std::visit(
          [&](const auto& request) {
            return pending_->Resolve(request, spec, placeholders);
          },
          pending_->request);
      drawable_ = std::move(result.drawable);
      if (result.deferred) {
        deferred_runs->push_back(this);
      } else {
        pending_.reset();
      }
    }
  }
  return drawable_ ? drawable_->Measure(spec) : MeasureResult{};
}

MarkdownRunPlaceholder::PendingLoad::Result
MarkdownRunPlaceholder::PendingLoad::Resolve(
    const MarkdownViewRequest& view, MeasureSpec spec,
    MarkdownPlaceholderMeasurer* placeholders) const {
  const auto metrics = placeholders ? placeholders->MeasureInlineView(
                                          view.id.c_str(), spec.width_, -1)
                                    : InlineViewPlaceholderSpec{};
  auto& style = paragraph.GetParagraph()->GetParagraphStyle();
  std::shared_ptr<MarkdownDrawable> drawable;
  if (metrics.lazyable_) {
    const float line_height = style.GetLineHeightInPx();
    drawable = ViewPlaceholder(
        metrics, view.font_size,
        view.is_block && line_height > 0 ? line_height : view.font_size);
  } else {
    auto* loader = document.GetResourceLoader();
    drawable = loader ? loader->LoadInlineView(view.id.c_str(), spec.width_, -1)
                      : nullptr;
    if (!drawable)
      return {};
    if (paragraph.HasDocumentOffset()) {
      const auto char_index =
          paragraph.GetCharStart() +
          paragraph.GetShapeRunAltText(view.alt_index).offset_in_element;
      document.AddInlineView({view.id, static_cast<int32_t>(char_index),
                              view.is_block, drawable.get()});
    }
  }
  if (view.is_block) {
    return {std::make_shared<BlockViewWrapper>(std::move(drawable),
                                               style.GetHangingIndentInPx()),
            metrics.lazyable_};
  }
  return {std::make_shared<MarkdownInlineViewWrapper>(std::move(drawable),
                                                      view.font_size, true),
          metrics.lazyable_};
}

MarkdownRunPlaceholder::PendingLoad::Result
MarkdownRunPlaceholder::PendingLoad::Resolve(
    const MarkdownFormulaRequest& formula, MeasureSpec spec,
    MarkdownPlaceholderMeasurer* placeholders) const {
  const auto& source = paragraph.GetShapeRunAltText(formula.alt_index).text;
  const auto& style = formula.text_style;
  auto* loader = document.GetResourceLoader();
  DrawablePlaceholderSpec metrics;
  if (loader) {
    const auto body = source.substr(formula.delimiter_size,
                                    source.size() - 2 * formula.delimiter_size);
    if (placeholders) {
      metrics = placeholders->MeasureFormula(body.c_str(), style.GetTextSize(),
                                             spec.width_, formula.display);
    }
    if (metrics.lazyable_) {
      if (metrics.size_.width_ >= 0 && metrics.size_.height_ >= 0)
        return {std::make_shared<PlaceholderBox>(
                    InlineViewPlaceholderSpec{metrics.size_}),
                true};
    } else if (auto drawable = loader->LoadFormula(
                   body.c_str(), style.GetTextSize(),
                   style.GetForegroundColor(), spec.width_, formula.display)) {
      return {std::move(drawable)};
    }
  }
  return {
      MarkdownTextDelegate::FromText(document.GetContextPtr(), source, style),
      metrics.lazyable_};
}

MarkdownRunPlaceholder::PendingLoad::Result
MarkdownRunPlaceholder::PendingLoad::Resolve(
    const MarkdownReplacementRequest& replacement, MeasureSpec spec,
    MarkdownPlaceholderMeasurer* placeholders) const {
  auto* loader = document.GetResourceLoader();
  if (!loader)
    return {};
  if (placeholders) {
    const auto metrics = placeholders->MeasureReplacementView(
        replacement.data.get(), replacement.node_id, spec.width_, spec.height_);
    if (metrics.lazyable_) {
      return {std::make_shared<MarkdownInlineViewWrapper>(
                  ViewPlaceholder({metrics.size_}, replacement.font_size,
                                  replacement.font_size),
                  replacement.font_size),
              true};
    }
  }
  auto result = loader->LoadReplacementView(
      replacement.data.get(), replacement.node_id, spec.width_, spec.height_);
  if (!result.view_)
    return {};
  auto& alt = paragraph.GetShapeRunAltText(replacement.alt_index);
  alt.text = std::move(result.alt_text_);
  document.AddInlineView(
      {std::to_string(replacement.node_id),
       static_cast<int32_t>(paragraph.GetCharStart() + alt.offset_in_element),
       false, result.view_.get()});
  return {std::make_shared<MarkdownInlineViewWrapper>(std::move(result.view_),
                                                      replacement.font_size)};
}

MarkdownRunPlaceholder::PendingLoad::Result
MarkdownRunPlaceholder::PendingLoad::Resolve(
    const MarkdownImageRequest& image_request, MeasureSpec spec,
    MarkdownPlaceholderMeasurer* placeholders) const {
  auto* loader = document.GetResourceLoader();
  const auto& style = document.GetStyle();
  const auto& image_style = style.image_.image_;
  const float max_height = image_request.embed ? -1 : spec.height_;
  const bool can_load =
      loader && (image_request.embed || !image_request.url.empty());
  const auto& [offset_in_element, alt] =
      paragraph.GetShapeRunAltText(image_request.alt_index);
  const auto metrics = placeholders && can_load
                           ? placeholders->MeasureImage(
                                 image_request.url.c_str(), image_request.width,
                                 image_request.height, spec.width_, max_height)
                           : ImagePlaceholderSpec{};
  std::shared_ptr<MarkdownDrawable> image;
  if (metrics.lazyable_) {
    image = ImagePlaceholder(image_request, metrics.size_, spec.width_,
                             spec.height_);
  } else if (can_load) {
    image = loader->LoadImage(image_request.url.c_str(), image_request.width,
                              image_request.height, spec.width_, max_height,
                              image_style.radius_);
    if (!image && image_request.embed && !image_style.alt_image_.empty()) {
      image = loader->LoadImage(image_style.alt_image_.c_str(),
                                image_request.width, image_request.height,
                                spec.width_, max_height, image_style.radius_);
    }
    if (image && paragraph.HasDocumentOffset()) {
      document.AddImage(
          {image_request.url,
           static_cast<int32_t>(paragraph.GetCharStart() + offset_in_element),
           image.get()});
    }
  }
  if (image) {
    if (image_request.embed && !image_request.embed->caption.empty()) {
      const auto& caption_style = style.image_caption_;
      auto caption = MarkdownParserEmbed::CreateImageCaption(
          document, image_request.embed->caption, image_request.text_style,
          image_request.embed->line_height_rule, spec.width_);
      image = std::make_shared<ImageWithCaption>(
          document.GetContextPtr(), std::move(image), std::move(caption),
          caption_style.image_caption_.caption_position_,
          caption_style.base_.text_align_);
    }
    return {std::move(image), metrics.lazyable_};
  }
  if (alt.empty())
    return {};
  if (!image_request.embed) {
    return {MarkdownTextDelegate::FromText(document.GetContextPtr(), alt,
                                           image_request.text_style)};
  }
  const auto& alt_paragraph = image_request.embed->alt_paragraph;
  if (!alt_paragraph)
    return {};
  float width = image_request.width;
  float height = image_request.height;
  if (spec.width_ > 0 && width > spec.width_) {
    height *= spec.width_ / width;
    width = spec.width_;
  }
  return {std::make_shared<MarkdownTextDelegate>(document.GetContextPtr(),
                                                 alt_paragraph, width, height)};
}

}  // namespace serval::markdown
