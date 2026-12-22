// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <cstdio>
#include <string>

#include "parser/SrSVGDOM.h"
#include "platform/skity/SrSkityCanvas.h"
#include "skity/skity.hpp"

using serval::svg::parser::SrSVGDOM;

int main() {
  skity::Bitmap bitmap(200, 100, skity::AlphaType::kPremul_AlphaType,
                       skity::ColorType::kRGBA);
  auto canvas = skity::Canvas::MakeSoftwareCanvas(&bitmap);
  if (!canvas)
    return 1;
  serval::svg::skity::SrSkityCanvas backend(canvas.get(), {});
  auto parse = [](const std::string& body) {
    const auto xml = R"svg(<svg viewBox="0 0 200 100"><defs>
      <clipPath id="half" clipPathUnits="objectBoundingBox">
        <rect width=".5" height="1"/>
      </clipPath>
      <clipPath id="clip"><rect width="30" height="50"/></clipPath>
      <mask id="mask" maskContentUnits="objectBoundingBox">
        <rect width=".5" height="1" fill="white"/>
      </mask>
      <rect id="r" width="60" height="50"/>
    </defs>)svg" + body +
                     "</svg>";
    return SrSVGDOM::make(xml.data(), xml.size(), nullptr);
  };
  // Check the entire visible span against independent coordinates, including
  // the pixels outside the clip. Keep the same backend across live edits.
  auto check = [&](SrSVGDOM& dom, int left, int right, double time = -1) {
    canvas->Clear(skity::Color_TRANSPARENT);
    if (time < 0)
      dom.Render(&backend);
    else
      dom.RenderAtTime(&backend, time);
    canvas->Flush();
    for (int x = 0; x < 200; ++x) {
      const int alpha = bitmap.GetPixmap()->Addr8(x, 10)[3];
      if (alpha != (x >= left && x < right ? 255 : 0)) {
        std::fprintf(stderr, "Expected [%d,%d) at t=%g, got alpha %d at x=%d\n",
                     left, right, time, alpha, x);
        return false;
      }
    }
    return true;
  };

  auto dom = parse(R"svg(<g clip-path="url(#half)">
    <svg id="inner" width="200" height="50" preserveAspectRatio="none">
      <rect width="100%" height="100%"/>
      <animate attributeName="width" from="60" to="140" dur="2s"/>
    </svg></g>)svg");
  if (!dom || !check(*dom, 0, 100))
    return 1;
  auto* inner = dom->GetElementById("inner");
  if (!dom->SetAttribute(inner, "width", "60") || !check(*dom, 0, 30) ||
      !dom->SetAttribute(inner, "viewBox", "0 0 30 25") ||
      !dom->SetAttribute(inner, "transform", "translate(40 0)") ||
      !check(*dom, 40, 70) || !check(*dom, 40, 90, 1) || !check(*dom, 40, 70) ||
      !dom->RemoveAttribute(inner, "viewBox") ||
      !dom->RemoveAttribute(inner, "width") || !check(*dom, 40, 140) ||
      !dom->SetAttribute(inner, "height", "0") || !check(*dom, 0, 0) ||
      !dom->RemoveAttribute(inner, "height") || !check(*dom, 40, 140))
    return 1;

  dom = parse(R"svg(<g style="transform-box:fill-box;transform-origin:center"
    transform="rotate(180)"><svg id="i" width="60" height="50">
    <rect width="100%" height="100%"/></svg></g>)svg");
  if (!dom || !check(*dom, 0, 60) ||
      !dom->SetAttribute(dom->GetElementById("i"), "width", "90") ||
      !check(*dom, 0, 90))
    return 1;

  dom = parse(R"svg(<rect id="a" width="60" height="50"
    transform="translate(100 0)" clip-path="url(#clip)"/>)svg");
  if (!dom || !check(*dom, 100, 130) ||
      !dom->SetAttribute(dom->GetElementById("a"), "clip-path", "url(#half)") ||
      !check(*dom, 100, 130) ||
      !dom->SetAttribute(dom->GetElementById("a"), "transform",
                         "translate(90 0) rotate(90)") ||
      !check(*dom, 40, 90))
    return 1;

  dom = parse(R"svg(<use href="#r" id="u" clip-path="url(#clip)"/>)svg");
  if (!dom || !check(*dom, 0, 30))
    return 1;
  auto* use = dom->GetElementById("u");
  if (!dom->SetAttribute(use, "x", "80") || !check(*dom, 80, 110) ||
      !dom->SetAttribute(use, "clip-path", "url(#half)") ||
      !dom->SetAttribute(use, "transform", "translate(10 0)") ||
      !check(*dom, 90, 120))
    return 1;

  // The group's bounds and the instance's transform origin both expand r.
  dom = parse(R"svg(<g clip-path="url(#half)"><use href="#r" x="20"
    style="transform-box:fill-box;transform-origin:center"
    transform="translate(80 0) rotate(180)"/></g>)svg");
  if (!dom || !check(*dom, 60, 90) || !dom->diagnostics().empty())
    return 1;

  dom =
      parse(R"svg(<g id="g" clip-path="url(#half)" transform="translate(10 0)">
    <rect id="a" width="40" height="40"/><rect x="60" width="40" height="40"/>
    </g>)svg");
  if (!dom || !check(*dom, 10, 50))
    return 1;
  auto* child = dom->GetElementById("a");
  auto* group = dom->GetElementById("g");
  if (!dom->SetAttribute(child, "clip-path", "inherit") ||
      !check(*dom, 10, 30) ||
      !dom->SetAttribute(child, "clip-path", "url(#clip)") ||
      !check(*dom, 10, 40) || !dom->RemoveAttribute(child, "clip-path") ||
      !check(*dom, 10, 50) || !dom->RemoveAttribute(group, "clip-path") ||
      !dom->SetAttribute(group, "mask", "url(#mask)") || !check(*dom, 10, 50))
    return 1;
  return 0;
}
