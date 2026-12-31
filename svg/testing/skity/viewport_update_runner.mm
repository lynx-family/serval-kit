// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <cstdio>
#include <string>
#include <vector>

#include "parser/SrSVGDOM.h"
#include "parser/SrSVGTraversalState.h"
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

  // The first child's logical rectangle fills the group, but only 20 px
  // survive the ancestor mask. The second child must not be selected.
  dom = parse(
      R"svg(<g id="selected" mask="url(#mask)" transform="translate(12 0)">
    <g><rect width="40" height="40"/><rect width="40" y="40" height="20"/></g></g>)svg");
  if (!dom || !check(*dom, 12, 32))
    return 1;
  auto* selected_group = dom->GetElementById("selected")->AsContainer();
  serval::svg::element::IDMapper ids{{"mask", dom->GetElementById("mask")}};
  serval::svg::parser::SrSVGTraversalState state;
  SrSVGRenderContext ctx{};
  ctx.id_mapper = &ids;
  ctx.traversal_state = &state;
  ctx.view_box = ctx.view_port = {0, 0, 200, 100};
  for (bool nested : {false, true}) {
    canvas->Clear(skity::Color_TRANSPARENT);
    bool drawn = nested
                     ? selected_group->RenderChildPathAt(&backend, ctx, {0, 0})
                     : selected_group->RenderChildAt(&backend, ctx, 0);
    canvas->Flush();
    if (!drawn)
      return 1;
    for (int x = 0; x < 200; ++x) {
      const int alpha = (x >= 12 && x < 32) ? 255 : 0;
      if (bitmap.GetPixmap()->Addr8(x, 10)[3] != alpha ||
          bitmap.GetPixmap()->Addr8(x, 50)[3] != (nested ? 0 : alpha))
        return 1;
    }
  }
  // The first and second compound paths have the same winding. Only the
  // first path should have a hole; the third child overlaps both rings.
  dom = parse(R"svg(<defs><path id="ring" d="M0 0H80V40H0Z M20 5H60V35H20Z"/>
    <clipPath id="mixed" clip-rule="nonzero"><use id="u" href="#ring" style="clip-rule:evenodd"/>
    <use href="#ring" x="100"/><rect x="55" width="50" height="40"/></clipPath></defs>
    <rect width="200" height="50" clip-path="url(#mixed)"/>)svg");
  if (!dom)
    return 1;
  canvas->Clear(skity::Color_TRANSPARENT);
  dom->Render(&backend);
  canvas->Flush();
  for (int x = 0; x < 200; ++x) {
    const bool ink = x < 20 || (x >= 55 && x < 180);
    if (bitmap.GetPixmap()->Addr8(x, 10)[3] != (ink ? 255 : 0))
      return 1;
  }
  if (!dom->RemoveAttribute(dom->GetElementById("u"), "clip-rule") ||
      !check(*dom, 0, 180))
    return 1;
  const std::string lines = "<path d='M5 1L10 2'/><path d='M15 1L20 2'/>";
  const std::string rect = "<rect x='40' y='4' width='80' height='30'/>";
  for (const auto& children : {lines, lines + rect, rect + lines}) {
    dom = parse("<defs><clipPath id='deg'>" + children +
                "</clipPath></defs><rect width='200' height='100' "
                "clip-path='url(#deg)'/>");
    if (!dom || !check(*dom, 40, children == lines ? 40 : 120))
      return 1;
  }
  // A circle in normalized units becomes a large ellipse on this target.
  // Adding a contained child must not change even its antialiased pixels.
  auto alpha = [&](const std::string& children) {
    auto shape = parse(
        R"svg(<defs><clipPath id="curve" clipPathUnits="objectBoundingBox">)svg" +
        children +
        R"svg(</clipPath></defs><g transform="translate(4 2) scale(2)">
        <rect width="96" height="48" clip-path="url(#curve)"/></g>)svg");
    std::vector<int> result;
    if (shape) {
      canvas->Clear(skity::Color_TRANSPARENT);
      shape->Render(&backend);
      canvas->Flush();
      for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 200; ++x)
          result.push_back(bitmap.GetPixmap()->Addr8(x, y)[3]);
    }
    return result;
  };
  const std::string circle = "<circle cx='.5' cy='.5' r='.4'/>";
  const std::string inside = "<rect x='.48' y='.48' width='.02' height='.02'/>";
  const auto reference = alpha(circle);
  if (reference.empty() || reference[50 * 200 + 100] != 255 ||
      reference != alpha(circle + inside) ||
      reference != alpha(inside + circle)) {
    std::fprintf(stderr, "Contained clip child changed the ellipse\n");
    return 1;
  }
  // This sibling actually extends the clip. Check a point inside the
  // curved edge, the overlap, the extension and the unclipped background.
  const auto overlap =
      alpha(circle + "<rect x='.8' y='.4' width='.2' height='.2'/>");
  if (overlap.empty() || overlap[25 * 200 + 150] != 255 ||
      overlap[50 * 200 + 165] != 255 || overlap[50 * 200 + 190] != 255 ||
      overlap[20 * 200 + 190] != 0) {
    std::fprintf(stderr, "Incorrect curved clip union\n");
    return 1;
  }
  return 0;
}
