// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_CANVAS_SRPARAGRAPH_H_
#define SVG_INCLUDE_CANVAS_SRPARAGRAPH_H_

#include <memory>
#include <string>
#include <vector>

#include "canvas/SrCanvas.h"
#include "element/SrSVGTypes.h"

namespace serval::svg::canvas {
// C++ paragraph data owns the font list for as long as a backend needs it.
// The C parser's SrTextStyle has a separate, unchanged ABI.
struct TextRunStyle {
  uint32_t color;
  float font_size;
  float weight = 400;
  bool italic = false;
  std::vector<std::string> families{};
  float outline_width = 0;
  uint32_t outline_color =
      0;  // Paint after this run's fill, before the next run.
};

class Paragraph {
 public:
  virtual ~Paragraph() = default;
  virtual void Layout(float max_width) = 0;
  virtual void Draw(SrCanvas* canvas, float x, float y) = 0;
};

class ParagraphFactory {
 public:
  virtual ~ParagraphFactory() = default;
  virtual std::unique_ptr<Paragraph> CreateParagraph() = 0;
  virtual void SetParagraphStyle(SrParagraphStyle&& style) = 0;
  // The caller resolves inheritance. Copy any text or style needed after this call.
  virtual void AddRun(const std::string& text, const TextRunStyle& style) = 0;
  virtual void Reset() = 0;
};

std::unique_ptr<ParagraphFactory> CreateParagraphFactoryFactory(
    const SrCanvas* srCanvas);
}  // namespace serval::svg::canvas

#endif  // SVG_INCLUDE_CANVAS_SRPARAGRAPH_H_
