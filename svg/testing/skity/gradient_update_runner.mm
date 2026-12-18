// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "parser/SrSVGDOM.h"
#include "platform/skity/SrSkityCanvas.h"
#include "skity/skity.hpp"

// Exercise stop removal and ID reuse without clearing the backend caches.
int main() {
  constexpr std::string_view xml = R"svg(
    <svg viewBox="0 0 100 100"><defs>
      <linearGradient id="g"><stop id="a" stop-color="red"/>
        <stop id="b" offset="1" stop-color="red"/></linearGradient>
      <radialGradient id="radial"><stop id="c" stop-color="blue"/>
        <stop id="d" offset="1" stop-color="blue"/></radialGradient>
      <pattern id="tile" width="0" height="1">
        <rect width="100" height="100" fill="blue"/>
      </pattern>
    </defs>
    <rect x="10" y="10" width="80" height="80" stroke-width="8"
          fill="url(#g)" stroke="url(#g)"/></svg>)svg";
  auto dom =
      serval::svg::parser::SrSVGDOM::make(xml.data(), xml.size(), nullptr);
  skity::Bitmap bitmap(100, 100, skity::AlphaType::kPremul_AlphaType,
                       skity::ColorType::kRGBA);
  auto canvas = skity::Canvas::MakeSoftwareCanvas(&bitmap);
  if (!dom || !canvas)
    return 1;
  serval::svg::skity::SrSkityCanvas svg_canvas(canvas.get(), {});
  auto check = [&](int red, int blue, int alpha = 255) {
    canvas->Clear(skity::Color_TRANSPARENT);
    dom->Render(&svg_canvas);
    canvas->Flush();
    // Check the stroke and the fill on the same canvas across all edits.
    for (int x : {9, 50}) {
      const auto* p = bitmap.GetPixmap()->Addr8(x, 50);
      if (p[0] != red || p[1] != 0 || p[2] != blue || p[3] != alpha) {
        std::fprintf(stderr, "x=%d expected (%d,0,%d,%d), got (%d,%d,%d,%d)\n",
                     x, red, blue, alpha, p[0], p[1], p[2], p[3]);
        return false;
      }
    }
    return true;
  };
  auto* linear = dom->GetElementById("g");
  auto* radial = dom->GetElementById("radial");
  auto* pattern = dom->GetElementById("tile");
  // Both stop keywords must follow changes to the referenced definition.
  if (!check(255, 0) || !dom->SetAttribute(linear, "color", "blue") ||
      !dom->SetAttribute(linear, "stop-color", "currentColor") ||
      !dom->SetAttribute(dom->GetElementById("a"), "stop-color", "inherit") ||
      !dom->SetAttribute(dom->GetElementById("b"), "stop-color",
                         "currentColor") ||
      !check(0, 255) || !dom->SetAttribute(linear, "color", "red") ||
      !check(255, 0))
    return 1;

  // A non-painting pattern must not fall back to the previous gradient.
  if (!dom->SetAttribute(linear, "id", "linear") ||
      !dom->SetAttribute(pattern, "id", "g") || !check(0, 0, 0) ||
      !dom->SetAttribute(pattern, "id", "tile") ||
      !dom->SetAttribute(radial, "id", "g") || !check(0, 255))
    return 1;

  // One remaining stop paints a solid color at any offset. Zero paints nothing.
  auto remove = [&](const char* id) {
    return dom->RemoveChild(dom->GetElementById(id));
  };
  if (!remove("c") || !check(0, 255) || !remove("d") || !check(0, 0, 0) ||
      !dom->RemoveChild(radial) || !dom->SetAttribute(linear, "id", "g") ||
      !check(255, 0) || !remove("b") || !check(255, 0) ||
      !dom->SetAttribute(dom->GetElementById("a"), "stop-opacity", "50%") ||
      !check(127, 0, 127) || !remove("a") || !check(0, 0, 0))
    return 1;
  return 0;
}
