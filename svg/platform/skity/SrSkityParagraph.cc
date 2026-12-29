// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "platform/skity/SrSkityParagraph.h"

#include <cmath>
#include <numeric>
#include <unordered_map>
#include <utility>

#include "platform/skity/SrSkityCanvas.h"
#include "skity/text/font_manager.hpp"

namespace serval::svg::canvas {
namespace {

class SystemFontFallback final : public ::skity::TypefaceDelegate {
 public:
  SystemFontFallback(
      ::skity::FontManager& fonts,
      const std::vector<std::shared_ptr<::skity::Typeface>>& faces)
      : fonts_(fonts), faces_(faces) {}

  std::shared_ptr<::skity::Typeface> Fallback(
      ::skity::Unichar character, const ::skity::Paint& paint) override {
    auto [entry, inserted] = matches_.try_emplace(character);
    if (inserted) {
      for (const auto& face : faces_) {
        if (face->UnicharToGlyph(character))
          return entry->second = face;
      }
      entry->second = fonts_.MatchFamilyStyleCharacter(
          nullptr, paint.GetTypeface()->GetFontStyle(), nullptr, 0, character);
    }
    return entry->second;
  }

  std::vector<std::vector<::skity::Unichar>> BreakTextRun(
      const char*) override {
    return {};
  }

 private:
  ::skity::FontManager& fonts_;
  const std::vector<std::shared_ptr<::skity::Typeface>>& faces_;
  std::unordered_map<::skity::Unichar, std::shared_ptr<::skity::Typeface>>
      matches_;
};

}  // namespace

std::unique_ptr<ParagraphFactory> CreateParagraphFactoryFactory(
    const SrCanvas* canvas) {
  return std::make_unique<SrSkityParagraphFactory>(canvas);
}

SrSkityParagraph::SrSkityParagraph(std::vector<StyledText> text,
                                   SrParagraphStyle style)
    : text_(std::move(text)), style_(style) {}

void SrSkityParagraph::Layout(float /*max_width*/) {
  // SVG text uses a single unwrapped line, with all runs on the same baseline.
  draw_runs_.clear();
  width_ = 0.f;
  const auto fonts = ::skity::FontManager::RefDefault();
  const auto typeface = fonts->GetDefaultTypeface(::skity::FontStyle());
  if (!typeface) {
    return;
  }

  ::skity::TextBlobBuilder builder;
  std::vector<float> advances;
  for (const auto& run : text_) {
    ::skity::Paint paint;
    paint.SetStyle(::skity::Paint::kFill_Style);
    paint.SetFillColor(run.style.color);
    paint.SetAntiAlias(true);
    paint.SetTextSize(run.style.font_size);
    const ::skity::FontStyle style(
        std::lround(run.style.weight), ::skity::FontStyle::kNormal_Width,
        run.style.italic ? ::skity::FontStyle::kItalic_Slant
                         : ::skity::FontStyle::kUpright_Slant);
    std::vector<std::shared_ptr<::skity::Typeface>> faces;
    for (const auto& name : run.style.families) {
      // Some managers return the default family for an absent name when
      // enumerating a style set. Request an explicit match first.
      if (auto named = fonts->MatchFamilyStyle(name.c_str(), style)) {
        auto face = fonts->MatchFamily(name.c_str())->MatchStyle(style);
        faces.push_back(face ? std::move(face) : std::move(named));
      }
    }
    auto face = faces.empty() ? typeface : faces.front();
    if (faces.empty() && (run.style.weight != 400 || run.style.italic))
      if (auto styled =
              fonts
                  ->MatchFamily(
                      typeface->GetFontDescriptor().family_name.c_str())
                  ->MatchStyle(style))
        face = std::move(styled);
    paint.SetTypeface(face);
    SystemFontFallback fallback(*fonts, faces);
    auto blob = builder.BuildTextBlob(run.text.c_str(), paint, &fallback);
    if (!blob || blob->GetTextRun().empty()) {
      continue;
    }

    // Ink bounds omit the advance of spaces and include glyph overhangs.
    // Use the advances of the actual glyphs, including fallback glyphs.
    float end = width_;
    for (const auto& glyph_run : blob->GetTextRun()) {
      const auto& glyphs = glyph_run.GetGlyphInfo();
      if (glyphs.empty()) {
        continue;
      }
      advances.resize(glyphs.size());
      glyph_run.GetFont().GetWidths(
          glyphs.data(), static_cast<int>(glyphs.size()), advances.data());
      end = std::accumulate(advances.begin(), advances.end(), end);
    }
    if (!std::isfinite(end)) {
      return;
    }
    if (paint.GetAlpha() != 0) {
      draw_runs_.push_back({blob, paint, width_});
    }
    if (run.style.outline_width > 0) {
      paint.SetStyle(::skity::Paint::kStroke_Style);
      paint.SetStrokeWidth(run.style.outline_width);
      paint.SetStrokeColor(run.style.outline_color);
      draw_runs_.push_back({std::move(blob), std::move(paint), width_});
    }
    width_ = end;
  }
}

void SrSkityParagraph::Draw(SrCanvas* canvas, float x, float y) {
  if (style_.text_anchor == SR_SVG_TEXT_ANCHOR_MIDDLE) {
    x -= width_ / 2.f;
  } else if (style_.text_anchor == SR_SVG_TEXT_ANCHOR_END) {
    x -= width_;
  }
  auto* skity_canvas = static_cast<skity::SrSkityCanvas*>(canvas);
  for (const auto& run : draw_runs_) {
    skity_canvas->DrawTextBlob(run.blob, x + run.offset, y, run.paint);
  }
}

SrSkityParagraphFactory::SrSkityParagraphFactory(const SrCanvas*) {
  Reset();
}

std::unique_ptr<Paragraph> SrSkityParagraphFactory::CreateParagraph() {
  return std::make_unique<SrSkityParagraph>(text_, paragraph_style_);
}

void SrSkityParagraphFactory::PushTextStyle(const TextRunStyle& style) {
  style_stack_.push_back(style);
}

void SrSkityParagraphFactory::PopTextStyle() {
  if (style_stack_.size() > 1) {
    style_stack_.pop_back();
  }
}

void SrSkityParagraphFactory::SetParagraphStyle(SrParagraphStyle&& style) {
  paragraph_style_ = style;
}

void SrSkityParagraphFactory::AddText(const std::string& text) {
  const auto& style = style_stack_.back();
  if (!text.empty() && std::isfinite(style.font_size) &&
      style.font_size > 0.f) {
    text_.push_back({text, style});
  }
}

void SrSkityParagraphFactory::Reset() {
  paragraph_style_ = {SR_SVG_TEXT_ANCHOR_START};
  style_stack_.assign(1, {NSVG_RGB(0, 0, 0), 14.f});
  text_.clear();
}

}  // namespace serval::svg::canvas
