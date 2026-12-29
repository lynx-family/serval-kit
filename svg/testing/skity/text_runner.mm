// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "parser/SrSVGDOM.h"
#include "platform/skity/SrSkityCanvas.h"
#include "skity/skity.hpp"

#ifdef SR_SKITY_TEST_METAL
#import <Metal/Metal.h>
#include "skity/gpu/gpu_context_mtl.h"
#endif

namespace {

constexpr int kWidth = 200;
constexpr int kHeight = 600;
constexpr std::string_view kSVG = R"SVG(
<svg xmlns="http://www.w3.org/2000/svg">
  <text x="100" y="35" font-size="32" fill="red" xml:space="preserve">Ag  </text>
  <text x="100" y="80" font-size="32" fill="red" xml:space="preserve" text-anchor="middle">Ag  </text>
  <text x="100" y="125" font-size="32" fill="red" text-anchor="end">Ag<tspan fill="none" xml:space="preserve">  </tspan></text>
  <text x="12" y="38" transform="translate(0 134)" font-size="24" color="blue" fill="currentColor">A<tspan color="red" font-size="36"><tspan>中</tspan></tspan>g</text>
  <g opacity=".5">
    <text x="12" y="214" font-size="28" fill="lime" opacity=".5"><tspan fill-opacity=".5">A</tspan></text>
  </g>
  <text x="12" y="260" font-size="28">🍌</text>
  <text x="72" y="260" font-size="28" opacity=".5">🍌</text>
  <text x="132" y="260" font-size="28" fill="none">🍌</text>
  <text x="12" y="303" font-size="32">HHH</text>
  <text x="12" y="341" font-size="32" font-weight="bold">HHH</text>
  <text x="12" y="379" font-size="32" fill="none" stroke="red" stroke-width="1">HHH</text>
  <text x="110" y="379" font-size="32" fill="blue" stroke="red" stroke-width="1">HHH</text>
  <text x="12" y="417" font-family="monospace" font-size="30">Mix</text>
  <text x="92" y="417" style="font-family:'Serval Missing Face', monospace; font-size:30">Mix</text>
  <text x="12" y="457" font-family="serif" font-size="30">Mix</text>
  <text x="92" y="457" font-family="serif" font-style="italic" font-size="30">Mix</text>
  <g font-family="monospace">
    <text x="50" y="512" text-anchor="middle" font-size="40"><tspan fill="lime" stroke="red" stroke-width="18">H</tspan><tspan fill="blue">H</tspan></text>
    <text x="150" y="512" text-anchor="middle" font-size="40"><tspan fill="lime" stroke="red" stroke-width="18">H</tspan><tspan fill="none">H</tspan></text>
    <text x="150" y="512" text-anchor="middle" font-size="40"><tspan fill="none">H</tspan><tspan fill="blue">H</tspan></text>
  </g>
  <text x="10" y="580" font-size="20" fill="none" stroke="red" stroke-width=".1em"><tspan font-size="50">HH</tspan></text>
  <text x="110" y="580" font-size="50" fill="none" stroke="red" stroke-width="2">HH</text>
</svg>
)SVG";

void Check(bool condition, const char* message) {
  if (!condition) {
    std::fprintf(stderr, "FAIL %s\n", message);
    std::exit(1);
  }
}

float DrawSVG(skity::Canvas* canvas) {
  auto dom =
      serval::svg::parser::SrSVGDOM::make(kSVG.data(), kSVG.size(), nullptr);
  Check(bool(dom), "parse text SVG");
  canvas->Clear(skity::Color_TRANSPARENT);
  serval::svg::skity::SrSkityCanvas svg_canvas(canvas, {});
  dom->Render(&svg_canvas, {0.f, 0.f, kWidth, kHeight});
  canvas->Flush();

  skity::Paint paint;
  paint.SetTextSize(32.f);
  const float advance = canvas->SimpleTextBounds("Ag  ", paint).x;
  Check(advance > 0.f, "default font metrics");
  return advance;
}

struct Ink {
  int left = kWidth;
  int top = kHeight;
  int right = -1;
  int bottom = -1;
  int alpha = 0;
};

Ink FindInk(const skity::Pixmap& pixels, int top, int bottom, int channel) {
  if (pixels.GetColorType() == skity::ColorType::kBGRA) {
    channel = 2 - channel;
  }
  Ink ink;
  for (int y = top; y < bottom; ++y) {
    for (int x = 0; x < kWidth; ++x) {
      const auto* color = pixels.Addr8(x, y);
      if (color[3] <= 4 || color[channel] <= 4 ||
          color[(channel + 1) % 3] > 4 || color[(channel + 2) % 3] > 4) {
        continue;
      }
      ink.left = std::min(ink.left, x);
      ink.top = std::min(ink.top, y);
      ink.right = std::max(ink.right, x);
      ink.bottom = std::max(ink.bottom, y);
      ink.alpha = std::max(ink.alpha, int(color[3]));
    }
  }
  return ink;
}

int MaxAlpha(const skity::Pixmap& pixels, int left, int top, int right,
             int bottom) {
  int alpha = 0;
  for (int y = top; y < bottom; ++y) {
    for (int x = left; x < right; ++x) {
      alpha = std::max(alpha, int(pixels.Addr8(x, y)[3]));
    }
  }
  return alpha;
}

void CheckText(const skity::Pixmap& pixels, float advance) {
  Check(pixels.Width() == kWidth && pixels.Height() == kHeight,
        "text readback dimensions");
  Check(pixels.GetColorType() == skity::ColorType::kRGBA ||
            pixels.GetColorType() == skity::ColorType::kBGRA,
        "text readback format");
  const auto start = FindInk(pixels, 0, 45, 0);
  const auto middle = FindInk(pixels, 45, 90, 0);
  const auto end = FindInk(pixels, 90, 135, 0);
  Check(std::abs(start.left - 100) <= 2 && start.top < 25 &&
            start.bottom > 35 && start.bottom < 44,
        "start anchor and alphabetic baseline");
  Check(middle.alpha && std::abs(start.left - middle.left - advance / 2) <= 2 &&
            std::abs(middle.bottom - start.bottom - 45) <= 1,
        "middle anchor includes preserved trailing spaces");
  Check(end.alpha && std::abs(start.left - end.left - advance) <= 2 &&
            std::abs(end.bottom - start.bottom - 90) <= 1,
        "end anchor includes the unpainted span's advance");

  const auto blue = FindInk(pixels, 135, 183, 2);
  const auto red = FindInk(pixels, 135, 183, 0);
  Check(red.alpha && blue.alpha && blue.left < red.left &&
            red.right < blue.right && blue.bottom > 172 && red.top < blue.top,
        "transformed nested tspan uses inherited styles and fallback font");

  const auto green = FindInk(pixels, 183, 224, 1);
  Check(std::abs(green.alpha - 32) <= 2,
        "group opacity, text opacity, and span fill-opacity compose");

  const int opaque = MaxAlpha(pixels, 0, 224, 60, 272);
  const int translucent = MaxAlpha(pixels, 60, 224, 120, 272);
  Check(opaque > 200, "single-code-point emoji glyph fallback");
  Check(std::abs(translucent * 2 - opaque) <= 2,
        "whole-text opacity applies to emoji");
  Check(MaxAlpha(pixels, 120, 224, kWidth, 272) == 0,
        "fill-none emoji stays invisible");
  auto alphaSum = [&](int top, int bottom) {
    unsigned sum = 0;
    for (int y = top; y < bottom; ++y)
      for (int x = 0; x < 100; ++x)
        sum += pixels.Addr8(x, y)[3];
    return sum;
  };
  const auto normal = alphaSum(272, 308);
  Check(normal && alphaSum(310, 346) > normal,
        "bold has more ink than regular");
  const auto outlined = alphaSum(348, 384);
  Check(outlined && outlined < normal,
        "stroke-only outlines do not fill glyph interiors");
  const auto redOutline = FindInk(pixels, 348, 384, 0);
  const auto blueFill = FindInk(pixels, 348, 384, 2);
  Check(redOutline.left < 100 && redOutline.right > 110 && blueFill.left >= 110,
        "visible red outline with and without a blue fill");
  auto different = [&](int left, int top, int dx, int dy) {
    for (int y = top; y < top + 36; ++y)
      for (int x = left; x < left + 76; ++x)
        if (pixels.Addr8(x, y)[3] != pixels.Addr8(x + dx, y + dy)[3])
          return true;
    return false;
  };
  Check(!different(6, 386, 80, 0),
        "missing first family falls back to monospace");
  Check(different(6, 386, 0, 40),
        "serif and monospace select different glyphs");
  Check(different(6, 426, 80, 0), "italic and regular select different glyphs");
  // Right: an independent layering oracle using two complete anchored lines.
  // Both keep the hidden H's advance; later blue ink must cover earlier red.
  int visible = 0;
  for (int y = 466; y < 532; ++y) {
    for (int x = 0; x < 100; ++x) {
      const auto* actual = pixels.Addr8(x, y);
      const auto* control = pixels.Addr8(x + 100, y);
      visible += actual[3] > 128;
      for (int c = 0; c < 4; ++c)
        Check(std::abs(int(actual[c]) - int(control[c])) <= 2,
              "later tspan fill covers the previous outline");
    }
  }
  Check(visible > 200, "overlap fixture drew text");
  int outline_ink = 0;
  for (int y = 532; y < kHeight; ++y) {
    for (int x = 0; x < 100; ++x) {
      const int actual = pixels.Addr8(x, y)[3];
      const int control = pixels.Addr8(x + 100, y)[3];
      Check(std::abs(actual - control) <= 2,
            "inherited .1em at 20px matches a 2px outline at 50px");
      outline_ink += actual > 128;
    }
  }
  Check(outline_ink > 100, "relative stroke fixture drew glyph outlines");
}

}  // namespace

int main(int argc, char** argv) {
  @autoreleasepool {
    if (argc == 1) {
      skity::Bitmap bitmap(kWidth, kHeight, skity::AlphaType::kPremul_AlphaType,
                           skity::ColorType::kRGBA);
      auto canvas = skity::Canvas::MakeSoftwareCanvas(&bitmap);
      Check(bool(canvas), "software canvas");
      const float advance = DrawSVG(canvas.get());
      CheckText(*bitmap.GetPixmap(), advance);
    } else {
#ifdef SR_SKITY_TEST_METAL
      Check(argc == 2 && std::string_view(argv[1]) == "--metal", "usage");
      auto device = MTLCreateSystemDefaultDevice();
      if (!device) {
        std::puts("SKIP Metal device unavailable");
        return 77;
      }
      auto gpu = skity::MTLContextCreate(device, [device newCommandQueue]);
      Check(bool(gpu), "Metal context");
      skity::GPURenderTargetDescriptor desc{};
      desc.width = kWidth;
      desc.height = kHeight;
      desc.sample_count = 4;
      auto target = gpu->CreateRenderTarget(desc);
      Check(target && target->GetCanvas(), "Metal render target");
      const float advance = DrawSVG(target->GetCanvas());
      auto image = gpu->MakeSnapshot(std::move(target));
      auto pixels = image ? image->ReadPixels(gpu.get()) : nullptr;
      Check(pixels && pixels->Addr(), "Metal readback");
      CheckText(*pixels, advance);
#else
      Check(false, "usage");
#endif
    }
    std::puts("PASS SVG text");
  }
}
