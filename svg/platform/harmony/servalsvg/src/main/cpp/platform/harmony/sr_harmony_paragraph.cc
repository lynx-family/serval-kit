// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "platform/harmony/sr_harmony_paragraph.h"

#include <algorithm>
#include <cmath>
#include <native_drawing/drawing_brush.h>
#include <native_drawing/drawing_pen.h>
#include <utility>

#include "platform/harmony/sr_harmony_canvas.h"

namespace serval {
namespace svg {
namespace canvas {

namespace {

// SVG text positions use an anchor and an alphabetic baseline, while native
// paragraph painters use the top-left corner of the laid-out paragraph.
std::pair<float, float> ResolveDrawOrigin(float x, float y, float width, float baseline, SrTextAnchor anchor) {
    if (anchor == SR_SVG_TEXT_ANCHOR_MIDDLE) {
        x -= width / 2.f;
    } else if (anchor == SR_SVG_TEXT_ANCHOR_END) {
        x -= width;
    }
    return {x, y - baseline};
}

}  // namespace

std::unique_ptr<canvas::ParagraphFactory> CreateParagraphFactoryFactory(const SrCanvas *srCanvas) {
    return std::make_unique<SrHarmonyParagraphFactory>(srCanvas);
}

SrHarmonyParagraph::SrHarmonyParagraph(std::vector<Typography> layers, std::shared_ptr<OH_Drawing_FontCollection> fonts,
                                       SrParagraphStyle style)
    : fonts_(std::move(fonts)), layers_(std::move(layers)), style_(style) {}

void SrHarmonyParagraph::Layout(float max_width) {
    if (std::isfinite(max_width) && max_width > 0.f)
        for (auto &layer : layers_)
            OH_Drawing_TypographyLayout(layer.get(), max_width);
}

void SrHarmonyParagraph::Draw(SrCanvas *canvas, float x, float y) {
    if (layers_.empty() || !canvas) {
        return;
    }
    auto *harmony_canvas = static_cast<harmony::SrHarmonyCanvas *>(canvas);
    const auto origin =
        ResolveDrawOrigin(x, y, OH_Drawing_TypographyGetLongestLine(layers_.front().get()),
                          OH_Drawing_TypographyGetAlphabeticBaseline(layers_.front().get()), style_.text_anchor);
    for (auto &layer : layers_)
        OH_Drawing_TypographyPaint(layer.get(), harmony_canvas->Context(), origin.first, origin.second);
}

SrHarmonyParagraphFactory::SrHarmonyParagraphFactory(const SrCanvas *sr_canvas)
    : fonts_(OH_Drawing_CreateSharedFontCollection(), OH_Drawing_DestroyFontCollection),
      typography_style_(OH_Drawing_CreateTypographyStyle(), OH_Drawing_DestroyTypographyStyle) {
    if (typography_style_) {
        OH_Drawing_SetTypographyTextDirection(typography_style_.get(), TEXT_DIRECTION_LTR);
        OH_Drawing_SetTypographyTextAlign(typography_style_.get(), TEXT_ALIGN_LEFT);
    }
    Reset();
}

namespace {
bool PushStyle(OH_Drawing_TypographyCreate *handler, const TextRunStyle &style, bool fill, bool outline) {
    std::unique_ptr<OH_Drawing_TextStyle, decltype(&OH_Drawing_DestroyTextStyle)> text_style(
        OH_Drawing_CreateTextStyle(), OH_Drawing_DestroyTextStyle);
    if (!text_style) {
        return false;
    }
    OH_Drawing_SetTextStyleColor(text_style.get(), outline ? style.outline_color : fill ? style.color : 0);
    OH_Drawing_SetTextStyleFontSize(text_style.get(), style.font_size);
    OH_Drawing_SetTextStyleFontWeight(
        text_style.get(), std::clamp<long>(std::lround(style.weight / 100) - 1, FONT_WEIGHT_100, FONT_WEIGHT_900));
    OH_Drawing_SetTextStyleFontStyle(text_style.get(), style.italic ? FONT_STYLE_ITALIC : FONT_STYLE_NORMAL);
    std::vector<const char *> names;
    for (const auto &name : style.families)
        names.push_back(name.c_str());
    if (!names.empty())
        OH_Drawing_SetTextStyleFontFamilies(text_style.get(), names.size(), names.data());
    std::unique_ptr<OH_Drawing_Pen, decltype(&OH_Drawing_PenDestroy)> pen(outline ? OH_Drawing_PenCreate() : nullptr,
                                                                          OH_Drawing_PenDestroy);
    if (outline && !pen)
        return false;
    if (pen) {
        OH_Drawing_PenSetColor(pen.get(), style.outline_color);
        OH_Drawing_PenSetWidth(pen.get(), style.outline_width);
        OH_Drawing_PenSetAntiAlias(pen.get(), true);
        OH_Drawing_SetTextStyleForegroundPen(text_style.get(), pen.get());
        if (fill) {
            std::unique_ptr<OH_Drawing_Brush, decltype(&OH_Drawing_BrushDestroy)> brush(OH_Drawing_BrushCreate(),
                                                                                        OH_Drawing_BrushDestroy);
            if (!brush)
                return false;
            OH_Drawing_BrushSetColor(brush.get(), style.color);
            OH_Drawing_BrushSetAntiAlias(brush.get(), true);
            OH_Drawing_SetTextStyleForegroundBrush(text_style.get(), brush.get());
        }
    }
    OH_Drawing_SetTextStyleBaseLine(text_style.get(), TEXT_BASELINE_ALPHABETIC);
    OH_Drawing_TypographyHandlerPushTextStyle(handler, text_style.get());
    return true;
}

}  // namespace

std::unique_ptr<Paragraph> SrHarmonyParagraphFactory::CreateParagraph() {
    if (!fonts_ || !typography_style_)
        return nullptr;
    // API 12 exposes paragraph paint, not positioned glyph runs. Every layer
    // shapes the complete text; transparent neighbors retain their bidi,
    // joining and advances. Never place a substring at its leftmost box.
    struct Layer {
        size_t begin, end;
        bool fill, stroke;
    };
    std::vector<Layer> plan;
    constexpr size_t kMaxLayers = 32;
    size_t begin = 0;
    for (size_t i = 0; i < runs_.size(); ++i) {
        const auto &style = runs_[i].style;
        if (!(style.color >> 24) || style.outline_width <= 0)
            continue;
        // Single-paint neighbors can share a layer; a two-paint run cannot.
        if (begin < i)
            plan.push_back({begin, i, true, true});
        plan.push_back({i, i + 1, true, false});
        plan.push_back({i, i + 1, false, true});
        begin = i + 1;
        // Bound repeated shaping independently of the number of SVG spans.
        // Keep both paints and correct glyph placement in the native-order fallback.
        if (plan.size() >= kMaxLayers) {
            plan.clear();
            begin = 0;
            break;
        }
    }
    if (begin < runs_.size() || plan.empty())
        plan.push_back({begin, runs_.size(), true, true});
    std::vector<SrHarmonyParagraph::Typography> layers;
    for (const auto &layer : plan) {
        std::unique_ptr<OH_Drawing_TypographyCreate, decltype(&OH_Drawing_DestroyTypographyHandler)> handler(
            OH_Drawing_CreateTypographyHandler(typography_style_.get(), fonts_.get()),
            OH_Drawing_DestroyTypographyHandler);
        if (!handler)
            return nullptr;
        for (size_t i = 0; i < runs_.size(); ++i) {
            const auto &run = runs_[i];
            const bool visible = layer.begin <= i && i < layer.end;
            if (!PushStyle(handler.get(), run.style, visible && layer.fill && (run.style.color >> 24),
                           visible && layer.stroke && run.style.outline_width > 0))
                return nullptr;
            OH_Drawing_TypographyHandlerAddText(handler.get(), run.text.c_str());
            OH_Drawing_TypographyHandlerPopTextStyle(handler.get());
        }
        layers.emplace_back(OH_Drawing_CreateTypography(handler.get()), OH_Drawing_DestroyTypography);
        if (!layers.back())
            return nullptr;
    }
    return std::make_unique<SrHarmonyParagraph>(std::move(layers), fonts_, paragraph_style_);
}

void SrHarmonyParagraphFactory::PushTextStyle(const TextRunStyle &style) { styles_.push_back(style); }

void SrHarmonyParagraphFactory::PopTextStyle() {
    if (styles_.size() > 1)
        styles_.pop_back();
}

void SrHarmonyParagraphFactory::SetParagraphStyle(SrParagraphStyle &&style) { paragraph_style_ = std::move(style); }

void SrHarmonyParagraphFactory::AddText(const std::string &text) {
    if (!text.empty() && !styles_.empty())
        runs_.push_back({text, styles_.back()});
}

void SrHarmonyParagraphFactory::Reset() {
    styles_.clear();
    runs_.clear();
    paragraph_style_ = {SR_SVG_TEXT_ANCHOR_START};
    PushTextStyle({NSVG_RGBA(0, 0, 0, 255), 14.f});
}

}  // namespace canvas
}  // namespace svg
}  // namespace serval
