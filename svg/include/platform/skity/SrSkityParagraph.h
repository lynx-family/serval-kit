// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_PLATFORM_SKITY_SRSKITYPARAGRAPH_H_
#define SVG_INCLUDE_PLATFORM_SKITY_SRSKITYPARAGRAPH_H_

#include <memory>
#include <string>
#include <vector>

#include "canvas/SrParagraph.h"
#include "skity/text/text_blob.hpp"

namespace serval::svg::canvas {

class SrSkityParagraph final : public Paragraph {
 public:
  struct StyledText {
    std::string text;
    TextRunStyle style;
  };

  SrSkityParagraph(std::vector<StyledText> text, SrParagraphStyle style);
  void Layout(float max_width) override;
  void Draw(SrCanvas* canvas, float x, float y) override;

 private:
  struct DrawRun {
    std::shared_ptr<::skity::TextBlob> blob;
    ::skity::Paint paint;
    float offset;
  };

  std::vector<StyledText> text_;
  SrParagraphStyle style_;
  std::vector<DrawRun> draw_runs_;
  float width_ = 0.f;
};

class SrSkityParagraphFactory final : public ParagraphFactory {
 public:
  explicit SrSkityParagraphFactory(const SrCanvas* canvas);
  std::unique_ptr<Paragraph> CreateParagraph() override;
  void PushTextStyle(const TextRunStyle& style) override;
  void PopTextStyle() override;
  void SetParagraphStyle(SrParagraphStyle&& style) override;
  void AddText(const std::string& text) override;
  void Reset() override;

 private:
  SrParagraphStyle paragraph_style_;
  std::vector<TextRunStyle> style_stack_;
  std::vector<SrSkityParagraph::StyledText> text_;
};

}  // namespace serval::svg::canvas

#endif  // SVG_INCLUDE_PLATFORM_SKITY_SRSKITYPARAGRAPH_H_
