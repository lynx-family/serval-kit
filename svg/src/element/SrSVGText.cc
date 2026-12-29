// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGText.h"

#include "parser/SrSVGTraversalState.h"

namespace serval::svg::element {

namespace {

static inline uint32_t ResolveEffectiveColor(
    const SrSVGNodeBase& node, const SrSVGRenderContext& context) {
  if (node.color_) {
    return node.color_->color;
  }
  if (node.inherit_color_) {
    return node.inherit_color_->color;
  }
  if (context.has_default_color) {
    return context.default_color;
  }
  return NSVG_RGBA(0, 0, 0, 255);
}

bool PreserveInheritedSpace(const SrSVGNode* parent) {
  for (; parent; parent = parent->InheritanceParent()) {
    if (parent->preserve_xml_space_) {
      return *parent->preserve_xml_space_;
    }
  }
  return false;
}

bool IsXmlSpace(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

float ResolveStrokeWidth(const SrSVGLength& width, SrSVGRenderContext lengths,
                         float font_size) {
  lengths.font_size = font_size;
  float resolved;
  return resolve_serval_length(&width, &lengths, SR_SVG_LENGTH_TYPE_OTHER,
                               &resolved)
             ? resolved
             : 0.f;
}

}  // namespace

class SrSVGTextParagraph {
 public:
  SrSVGTextParagraph(canvas::ParagraphFactory& factory, float opacity)
      : factory_(factory), opacity_(opacity) {}

  bool HasText() const { return has_text_; }

  void AddText(const std::string& text, const SrSVGTextStyle& style) {
    if (text.empty() || style.font_size <= 0.f) {
      return;
    }
    const auto run_style = ResolveRunStyle(style);
    std::string normalized;
    normalized.reserve(text.size());
    if (style.preserve_space) {
      FlushSpace(run_style, normalized);
      for (char c : text) {
        normalized.push_back(IsXmlSpace(c) ? ' ' : c);
      }
      AddRun(normalized, run_style);
      has_text_ = true;
      return;
    }
    for (char c : text) {
      if (IsXmlSpace(c)) {
        if (has_text_ && !pending_space_) {
          pending_space_ = run_style;
        }
        continue;
      }
      FlushSpace(run_style, normalized);
      normalized.push_back(c);
      has_text_ = true;
    }
    if (!normalized.empty()) {
      AddRun(normalized, run_style);
    }
  }

 private:
  void FlushSpace(const canvas::TextRunStyle& style, std::string& text) {
    if (!pending_space_) {
      return;
    }
    // Collapsed space keeps the style of the first space in the sequence.
    if (pending_space_->color == style.color &&
        pending_space_->font_size == style.font_size &&
        pending_space_->weight == style.weight &&
        pending_space_->italic == style.italic &&
        pending_space_->families == style.families &&
        pending_space_->outline_width == style.outline_width &&
        pending_space_->outline_color == style.outline_color) {
      text.push_back(' ');
    } else {
      AddRun(" ", *pending_space_);
    }
    pending_space_.reset();
  }

  canvas::TextRunStyle ResolveRunStyle(const SrSVGTextStyle& style) const {
    const auto color = [&](const SrSVGPaint* paint, uint32_t fallback,
                           float opacity) {
      uint32_t argb = fallback;
      if (paint && paint->type == SERVAL_PAINT_COLOR)
        argb = paint->content.color.type == SERVAL_CURRENT_COLOR
                   ? style.color
                   : paint->content.color.color;
      else if (paint && paint->type == SERVAL_PAINT_NONE)
        argb = 0;
      const auto alpha =
          static_cast<uint32_t>(std::round((argb >> 24) * opacity * opacity_));
      return (argb & 0x00ffffff) | (alpha << 24);
    };
    const auto stroke = color(style.stroke, 0, style.stroke_opacity);
    return {color(style.fill, NSVG_RGB(0, 0, 0), style.fill_opacity),
            style.font_size,
            style.weight,
            style.italic,
            style.families,
            (stroke >> 24) ? style.resolved_stroke_width : 0,
            stroke};
  }

  void AddRun(const std::string& text, const canvas::TextRunStyle& style) {
    factory_.PushTextStyle(style);
    factory_.AddText(text);
    factory_.PopTextStyle();
  }

  canvas::ParagraphFactory& factory_;
  const float opacity_;
  std::optional<canvas::TextRunStyle> pending_space_;
  bool has_text_{false};
};

void SrSVGRawText::AppendToParagraph(
    SrSVGTextParagraph& paragraph, const SrSVGRenderContext& context,
    const SrSVGTextStyle& inherited_style) const {
  paragraph.AddText(text_, inherited_style);
}

bool SrSVGTextContainer::ParseAndSetAttribute(const char* name,
                                              const char* value) {
  if (strcmp("font-size", name) == 0) {
    return ParseLengthAttribute(value, font_size_, LengthRange::kNonNegative);
  }
  return SrSVGBaseText::ParseAndSetAttribute(name, value);
}

void SrSVGTextContainer::ClearAnimatedAttribute(const std::string& name) {
  if (name == "font-size")
    font_size_.reset();
  else
    SrSVGBaseText::ClearAnimatedAttribute(name);
}

void SrSVGTextContainer::AppendChild(SrSVGNodeBase* node) {
  if (node->Tag() == SrSVGTag::kTextLiteral ||
      node->Tag() == SrSVGTag::kTSpan) {
    children_.emplace_back(reinterpret_cast<SrSVGBaseText*>(node));
  }
}

bool SrSVGTextContainer::HasChildren() const {
  return !children_.empty();
}

void SrSVGTextContainer::AppendToParagraph(
    SrSVGTextParagraph& paragraph, const SrSVGRenderContext& context,
    const SrSVGTextStyle& inherited_style) const {
  SrSVGTextStyle style = inherited_style;
  if (ResolveTextStyle(context, style)) {
    AppendChildrenToParagraph(paragraph, context, style);
  }
}

bool SrSVGTextContainer::ResolveComputedFontSize(const SrSVGNodeBase* node,
                                                 SrSVGRenderContext& context) {
  // Walk the same text runs and apply each relative size once, as in layout.
  SrSVGTextStyle style;
  if (node &&
      (node->Tag() == SrSVGTag::kText || node->Tag() == SrSVGTag::kTSpan)) {
    if (!ResolveComputedFontSize(node->authored_parent_, context))
      return false;
    style.font_size = context.font_size;
    if (!static_cast<const SrSVGTextContainer*>(node)->ResolveTextStyle(context,
                                                                        style))
      return false;
  }
  context.font_size = style.font_size;
  return true;
}

bool SrSVGTextContainer::ResolveTextStyle(const SrSVGRenderContext& context,
                                          SrSVGTextStyle& style) const {
  if (color_) {
    style.color = color_->color;
  }
  if (fill_) {
    style.fill = fill_;
  } else if (inherit_fill_paint_) {
    style.fill = inherit_fill_paint_;
  }
  if (fill_opacity_) {
    style.fill_opacity = ClampOpacity(*fill_opacity_);
  }
  style.preserve_space = preserve_xml_space_.value_or(style.preserve_space);
  ApplyFontProperties(style.weight, style.italic, style.families);
  if (stroke_)
    style.stroke = stroke_;
  if (stroke_opacity_)
    style.stroke_opacity = ClampOpacity(*stroke_opacity_);
  if (font_size_) {
    auto font_context = context;
    font_context.font_size = style.font_size;
    if (font_size_->unit == SR_SVG_UNITS_PERCENTAGE) {
      style.font_size = font_size_->value * font_context.font_size / 100.f;
    } else if (!resolve_serval_length(&*font_size_, &font_context,
                                      SR_SVG_LENGTH_TYPE_NUMERIC,
                                      &style.font_size)) {
      return false;
    }
  }
  // Resolve a declaration after its own font-size, independent of whether
  // this run has a stroke. A descendant may supply the first visible paint.
  if (stroke_width_)
    style.resolved_stroke_width =
        ResolveStrokeWidth(*stroke_width_, context, style.font_size);
  return std::isfinite(style.font_size);
}

void SrSVGTextContainer::AppendChildrenToParagraph(
    SrSVGTextParagraph& paragraph, const SrSVGRenderContext& context,
    const SrSVGTextStyle& style) const {
  const auto* state =
      static_cast<const parser::SrSVGTraversalState*>(context.traversal_state);
  for (auto* child : children_) {
    // Text runs bypass RenderChild. Sample animated spans in the same
    // instance scope as regular children before resolving their run style.
    if (state && state->use_depth && child->HasAnimations()) {
      ScopedRenderInheritance inheritance(*child, *this, context);
      child->AppendToParagraph(paragraph, context, style);
    } else {
      child->AppendToParagraph(paragraph, context, style);
    }
  }
}

void SrSVGText::OnRender(canvas::SrCanvas* canvas,
                         SrSVGRenderContext& context) {
  const float opacity = ClampOpacity(opacity_.value_or(1.f));
  if (opacity <= 0.f) {
    return;
  }
  float xform[6];
  ResolvedTransform(xform, context, canvas->PathFactory());
  canvas->Transform(xform);
  SrSVGTextStyle style;
  style.color = ResolveEffectiveColor(*this, context);
  InheritFontProperties(style.weight, style.italic, style.families);
  style.stroke =
      ResolvePaint(&SrSVGNode::stroke_, &SrSVGNode::inherit_stroke_paint_);
  if (!stroke_width_ && inherit_stroke_width_)
    style.resolved_stroke_width =
        ResolveStrokeWidth(*inherit_stroke_width_, context, style.font_size);
  style.stroke_opacity = ClampOpacity(inherit_stroke_opacity_.value_or(1.f));
  style.fill_opacity = ClampOpacity(inherit_fill_opacity_.value_or(1.f));
  style.preserve_space = PreserveInheritedSpace(InheritanceParent());
  if (!ResolveTextStyle(context, style)) {
    return;
  }
  auto position_context = context;
  position_context.font_size = style.font_size;
  float x, y;
  if (!resolve_serval_length(&x_, &position_context,
                             SR_SVG_LENGTH_TYPE_HORIZONTAL, &x) ||
      !resolve_serval_length(&y_, &position_context,
                             SR_SVG_LENGTH_TYPE_VERTICAL, &y)) {
    return;
  }
  const float* fallback_opacity = context.marker_fallback_opacity;
  auto factory = canvas::CreateParagraphFactoryFactory(canvas);
  if (!factory)
    return;
  SrSVGTextParagraph text(*factory, fallback_opacity ? *fallback_opacity : 1.f);
  AppendChildrenToParagraph(text, context, style);
  if (!text.HasText())
    return;
  factory->SetParagraphStyle({text_anchor_});
  auto paragraph = factory->CreateParagraph();
  if (!paragraph)
    return;
  paragraph->Layout(std::numeric_limits<float>::max());
  parser::SrSVGOffscreenScope opacity_budget(context);
  const bool has_opacity_layer = opacity < 1.f &&
                                 opacity_budget.Reserve(*canvas, 1) &&
                                 canvas->TryBeginOpacityLayer(nullptr, opacity);
  paragraph->Draw(canvas, x, y);
  if (has_opacity_layer) {
    canvas->EndOpacityLayer();
  }
}

bool SrSVGText::OnPrepareToRender(canvas::SrCanvas* canvas,
                                  SrSVGRenderContext& context) const {
  SrSVGNode::OnPrepareToRender(canvas, context);
  if (!HasChildren()) {
    return false;
  }
  return true;
}

bool SrSVGText::ParseTextAnchor(const char* value, SrTextAnchor& out) {
  if (!strcmp(value, "start"))
    out = SR_SVG_TEXT_ANCHOR_START;
  else if (!strcmp(value, "middle"))
    out = SR_SVG_TEXT_ANCHOR_MIDDLE;
  else if (!strcmp(value, "end"))
    out = SR_SVG_TEXT_ANCHOR_END;
  else
    return false;
  return true;
}

bool SrSVGText::ParseAndSetAttribute(const char* name, const char* value) {
  if (strcmp("x", name) == 0) {
    return ParseLengthAttribute(value, x_);
  } else if (strcmp("y", name) == 0) {
    return ParseLengthAttribute(value, y_);
  } else if (strcmp("text-anchor", name) == 0) {
    return ParseTextAnchor(value, text_anchor_);
  }
  return SrSVGTextContainer::ParseAndSetAttribute(name, value);
}

}  // namespace serval::svg::element
