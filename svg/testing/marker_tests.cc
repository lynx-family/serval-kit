// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "canvas/SrParagraph.h"
#include "element/SrSVGCircle.h"
#include "element/SrSVGClipPath.h"
#include "element/SrSVGContainer.h"
#include "element/SrSVGFilter.h"
#include "element/SrSVGFilterPrimitives.h"
#include "element/SrSVGG.h"
#include "element/SrSVGLinearGradient.h"
#include "element/SrSVGMarker.h"
#include "element/SrSVGMask.h"
#include "element/SrSVGPath.h"
#include "element/SrSVGPattern.h"
#include "element/SrSVGPatternResolver.h"
#include "element/SrSVGRadialGradient.h"
#include "element/SrSVGRect.h"
#include "element/SrSVGStop.h"
#include "element/SrSVGUse.h"
#include "gtest/gtest.h"
#include "parser/SrSVGDOM.h"
#include "parser/SrSVGParseLimits.h"
#include "parser/SrSVGTraversalState.h"
#include "renderer/SrSVGAnimatedRenderer.h"

namespace serval::svg {
namespace {
using element::SrMarkerPositions;

std::vector<element::SrSVGMarkerPosition> Positions(const char* data) {
  auto* path = make_serval_path(data, nullptr);
  auto positions = SrMarkerPositions(*path);
  release_serval_path(path);
  return positions;
}
void ExpectAngle(float actual, float expected) {
  EXPECT_NEAR(std::remainder(actual - expected, 360.f), 0.f, 0.001f);
}

class TestPath : public canvas::Path {
 public:
  explicit TestPath(SrSVGBox bounds = {0, 0, 100, 100}) : bounds_(bounds) {}
  SrSVGBox GetBounds() const override { return bounds_; }
  void Transform(const float (&)[6]) override {}
  std::unique_ptr<canvas::Path> CreateTransformCopy(
      const float (&)[6]) const override {
    return std::make_unique<TestPath>(bounds_);
  }
  void AddPath(canvas::Path*) override {}
  void SetFillType(SrSVGFillRule) override {}

 private:
  SrSVGBox bounds_;
};
class TestPathFactory : public canvas::PathFactory {
 public:
  std::unique_ptr<canvas::Path> CreateCircle(float, float, float) override {
    return CreateMutable();
  }
  std::unique_ptr<canvas::Path> CreateRect(float x, float y, float, float,
                                           float width, float height) override {
    return std::make_unique<TestPath>(SrSVGBox{x, y, width, height});
  }
  std::unique_ptr<canvas::Path> CreateLine(float, float, float,
                                           float) override {
    return CreateMutable();
  }
  std::unique_ptr<canvas::Path> CreateEllipse(float, float, float,
                                              float) override {
    return CreateMutable();
  }
  std::unique_ptr<canvas::Path> CreatePolygon(float*, uint32_t) override {
    return CreateMutable();
  }
  std::unique_ptr<canvas::Path> CreatePolyline(float*, uint32_t) override {
    return CreateMutable();
  }
  std::unique_ptr<canvas::Path> CreateMutable() override {
    return std::make_unique<TestPath>();
  }
  std::unique_ptr<canvas::Path> CreatePath(uint8_t*, uint64_t, float*,
                                           uint64_t) override {
    return CreateMutable();
  }
  void Op(canvas::Path*, canvas::Path*, canvas::OP) override {}
  std::unique_ptr<canvas::Path> CreateStrokePath(const canvas::Path*, float,
                                                 SrSVGStrokeCap,
                                                 SrSVGStrokeJoin,
                                                 float) override {
    return CreateMutable();
  }
};
// Implements only the backend operations; all primitives use shared defaults.
class DefaultPathFactory : public canvas::PathFactory {
 public:
  std::vector<uint8_t> ops;
  std::vector<float> args;
  size_t calls{0};
  std::unique_ptr<canvas::Path> CreateMutable() override {
    return std::make_unique<TestPath>();
  }
  std::unique_ptr<canvas::Path> CreatePath(uint8_t* commands, uint64_t count,
                                           float* values,
                                           uint64_t value_count) override {
    ++calls;
    ops.assign(commands, commands + count);
    args.assign(values, values + value_count);
    return CreateMutable();
  }
  void Op(canvas::Path*, canvas::Path*, canvas::OP) override {}
  std::unique_ptr<canvas::Path> CreateStrokePath(const canvas::Path*, float,
                                                 SrSVGStrokeCap,
                                                 SrSVGStrokeJoin,
                                                 float) override {
    return CreateMutable();
  }
  std::vector<element::SrSVGMarkerPosition> Positions() {
    SrPathData data{};
    data.ops = ops.data();
    data.n_ops = ops.size();
    data.args = args.data();
    data.n_args = args.size();
    return SrMarkerPositions(data);
  }
};

TEST(PathFactoryDefaults, LineAndPolylinePreserveVertices) {
  DefaultPathFactory factory;
  ASSERT_NE(factory.CreateLine(2, 3, 8, 9), nullptr);
  EXPECT_EQ(factory.ops, (std::vector<uint8_t>{SPO_MOVE_TO, SPO_LINE_TO}));
  EXPECT_EQ(factory.args, (std::vector<float>{2, 3, 8, 9}));
  float points[]{0, 0, 10, 0, 10, 10};
  ASSERT_NE(factory.CreatePolyline(points, 3), nullptr);
  EXPECT_EQ(factory.calls, 2u);
  auto positions = factory.Positions();
  ASSERT_EQ(positions.size(), 3u);
  EXPECT_FLOAT_EQ(positions[1].x, 10.f);
  EXPECT_FLOAT_EQ(positions[1].y, 0.f);
  ExpectAngle(positions[0].angle, 0);
  ExpectAngle(positions[1].angle, 45);
  ExpectAngle(positions[2].angle, 90);
}

TEST(PathFactoryDefaults, PolygonClosesAndKeepsSinglePoint) {
  DefaultPathFactory factory;
  float points[]{0, 0, 10, 0, 10, 10};
  ASSERT_NE(factory.CreatePolygon(points, 3), nullptr);
  EXPECT_EQ(factory.ops, (std::vector<uint8_t>{SPO_MOVE_TO, SPO_LINE_TO,
                                               SPO_LINE_TO, SPO_CLOSE}));
  auto positions = factory.Positions();
  ASSERT_EQ(positions.size(), 4u);
  EXPECT_FLOAT_EQ(positions.back().x, 0.f);
  EXPECT_FLOAT_EQ(positions.back().y, 0.f);
  ASSERT_NE(factory.CreatePolyline(points, 1), nullptr);
  EXPECT_EQ(factory.ops, (std::vector<uint8_t>{SPO_MOVE_TO}));
  ASSERT_EQ(factory.Positions().size(), 1u);
  ASSERT_NE(factory.CreatePolygon(points, 1), nullptr);
  EXPECT_EQ(factory.ops, (std::vector<uint8_t>{SPO_MOVE_TO, SPO_CLOSE}));
}

TEST(PathFactoryDefaults, EllipseAndCircleKeepQuarterArcTangents) {
  DefaultPathFactory factory;
  ASSERT_NE(factory.CreateEllipse(10, 20, 4, 2), nullptr);
  EXPECT_EQ(factory.ops,
            (std::vector<uint8_t>{SPO_MOVE_TO, SPO_ELLIPTICAL_ARC,
                                  SPO_ELLIPTICAL_ARC, SPO_ELLIPTICAL_ARC,
                                  SPO_ELLIPTICAL_ARC, SPO_CLOSE}));
  EXPECT_EQ(factory.args, (std::vector<float>{
                              14, 20, 14, 20, 4,  2, 0,  0, 1,  10, 22, 10, 22,
                              4,  2,  0,  0,  1,  6, 20, 6, 20, 4,  2,  0,  0,
                              1,  10, 18, 10, 18, 4, 2,  0, 0,  1,  14, 20}));
  auto positions = factory.Positions();
  // Close retains a separate vertex even when the last arc ends at the start.
  ASSERT_EQ(positions.size(), 6u);
  for (size_t i = 0; i < 5; ++i) {
    ExpectAngle(positions[i].angle, 90.f + 90.f * i);
  }
  ExpectAngle(positions.back().angle, 90);
  ASSERT_NE(factory.CreateCircle(10, 20, 4), nullptr);
  const auto circle_args = factory.args;
  ASSERT_NE(factory.CreateEllipse(10, 20, 4, 4), nullptr);
  EXPECT_EQ(factory.args, circle_args);
}

TEST(PathFactoryDefaults, RectPreservesCornersAndClampsRadii) {
  DefaultPathFactory factory;
  ASSERT_NE(factory.CreateRect(1, 2, 0, 0, 8, 6), nullptr);
  EXPECT_EQ(factory.ops,
            (std::vector<uint8_t>{SPO_MOVE_TO, SPO_LINE_TO, SPO_LINE_TO,
                                  SPO_LINE_TO, SPO_CLOSE}));
  EXPECT_EQ(factory.args, (std::vector<float>{1, 2, 9, 2, 9, 8, 1, 8}));
  ASSERT_NE(factory.CreateRect(1, 2, 100, 100, 8, 6), nullptr);
  const auto clamped_args = factory.args;
  ASSERT_NE(factory.CreateRect(1, 2, 4, 3, 8, 6), nullptr);
  EXPECT_EQ(factory.args, clamped_args);
  EXPECT_EQ(factory.ops,
            (std::vector<uint8_t>{SPO_MOVE_TO, SPO_LINE_TO, SPO_ELLIPTICAL_ARC,
                                  SPO_LINE_TO, SPO_ELLIPTICAL_ARC, SPO_LINE_TO,
                                  SPO_ELLIPTICAL_ARC, SPO_LINE_TO,
                                  SPO_ELLIPTICAL_ARC, SPO_CLOSE}));
  ASSERT_EQ(factory.Positions().size(), 10u);
  ASSERT_NE(factory.CreateRect(1, 2, -1, 3, 8, 6), nullptr);
  EXPECT_EQ(factory.args, (std::vector<float>{1, 2, 9, 2, 9, 8, 1, 8}));
}

TEST(PathFactoryDefaults, EmptyShapesDoNotCallBackend) {
  DefaultPathFactory factory;
  float points[]{1, 2};
  EXPECT_EQ(factory.CreatePolyline(nullptr, 1), nullptr);
  EXPECT_EQ(factory.CreatePolygon(nullptr, 1), nullptr);
  EXPECT_EQ(factory.CreatePolyline(points, 0), nullptr);
  EXPECT_EQ(factory.CreatePolygon(points, 0), nullptr);
  EXPECT_EQ(factory.CreateCircle(0, 0, 0), nullptr);
  EXPECT_EQ(factory.CreateEllipse(0, 0, -1, 2), nullptr);
  EXPECT_EQ(factory.CreateEllipse(0, 0, 2, 0), nullptr);
  EXPECT_EQ(factory.CreateRect(0, 0, 1, 1, 0, 10), nullptr);
  EXPECT_EQ(factory.CreateRect(0, 0, 1, 1, 10, -1), nullptr);
  EXPECT_EQ(factory.calls, 0u);
}

struct Draw {
  std::string id;
  std::array<float, 6> matrix;
  SrSVGPaintType fill_type;
  uint32_t color;
  float opacity;
  SrSVGPaintType stroke_type;
  uint32_t stroke_color;
  float stroke_width;
  float stroke_opacity;
  SrSVGStrokeCap stroke_cap;
  SrSVGStrokeJoin stroke_join;
  float stroke_miter_limit;
  float stroke_dash_offset;
  std::vector<float> stroke_dash_array;
};
class RecordingCanvas : public canvas::SrCanvas {
 public:
  std::vector<Draw> draws;
  std::vector<SrSVGBox> clips;
  std::vector<float> opacity_layers;
  std::vector<float> image_opacities;
  std::vector<float> text_x;
  std::vector<float> font_sizes;
  std::vector<uint32_t> text_colors;
  std::array<float, 6> matrix{1, 0, 0, 1, 0, 0};
  std::vector<std::array<float, 6>> stack;
  TestPathFactory factory;
  void Record(const char* id, const SrSVGRenderState& state) {
    auto type = state.fill ? state.fill->type : SERVAL_PAINT_COLOR;
    uint32_t color = state.fill && type == SERVAL_PAINT_COLOR
                         ? state.fill->content.color.color
                         : NSVG_RGBA(0, 0, 0, 255);
    const auto* stroke = state.stroke_state;
    std::vector<float> dash_array;
    if (stroke && stroke->dash_array && stroke->dash_array_length) {
      dash_array.assign(stroke->dash_array,
                        stroke->dash_array + stroke->dash_array_length);
    }
    draws.push_back(
        {id, matrix, type, color, state.fill_opacity,
         state.stroke ? state.stroke->type : SERVAL_PAINT_NONE,
         state.stroke && state.stroke->type == SERVAL_PAINT_COLOR
             ? state.stroke->content.color.color
             : 0,
         state.stroke_width, state.stroke_opacity,
         stroke ? stroke->stroke_line_cap : SR_SVG_STROKE_CAP_BUTT,
         stroke ? stroke->stroke_line_join : SR_SVG_STROKE_JOIN_MITER,
         stroke ? stroke->stroke_miter_limit : 4.f,
         stroke ? stroke->stroke_dash_offset : 0.f, std::move(dash_array)});
  }
  void SetViewBox(float, float, float, float) override {}
  void DrawRect(const char* id, float, float, float, float, float, float,
                const SrSVGRenderState& state) override {
    Record(id, state);
  }
  void DrawCircle(const char* id, float, float, float,
                  const SrSVGRenderState& state) override {
    Record(id, state);
  }
  void DrawPolygon(const char* id, float*, uint32_t,
                   const SrSVGRenderState& state) override {
    Record(id, state);
  }
  void DrawPolyline(const char* id, float*, uint32_t,
                    const SrSVGRenderState& state) override {
    Record(id, state);
  }
  void DrawLine(const char* id, float, float, float, float,
                const SrSVGRenderState& state) override {
    Record(id, state);
  }
  void DrawPath(const char* id, uint8_t*, uint32_t, float*, uint32_t,
                const SrSVGRenderState& state) override {
    Record(id, state);
  }
  void DrawEllipse(const char* id, float, float, float, float,
                   const SrSVGRenderState& state) override {
    Record(id, state);
  }
  void UpdateLinearGradient(const char*, const float (&)[6], GradientSpread,
                            float, float, float, float,
                            const std::vector<SrStop>&,
                            SrSVGObjectBoundingBoxUnitType) override {}
  void UpdateRadialGradient(const char*, const float (&)[6], GradientSpread,
                            float, float, float, float, float,
                            const std::vector<SrStop>&,
                            SrSVGObjectBoundingBoxUnitType) override {}
  void DrawUse(const char*, float, float, float, float) override {}
  void DrawImage(const char*, float, float, float, float,
                 const SrSVGPreserveAspectRatio&, float opacity) override {
    image_opacities.push_back(opacity);
  }
  void Translate(float x, float y) override {
    float transform[6]{1, 0, 0, 1, x, y};
    Transform(transform);
  }
  void Transform(const float (&form)[6]) override {
    xform_multiply(matrix.data(), form);
  }
  bool GetTransform(float (&form)[6]) const override {
    std::copy(matrix.begin(), matrix.end(), form);
    return true;
  }
  void ClipPath(canvas::Path* path, SrSVGFillRule) override {
    clips.push_back(path->GetBounds());
  }
  void Save() override { stack.push_back(matrix); }
  void Restore() override {
    ASSERT_FALSE(stack.empty());
    matrix = stack.back();
    stack.pop_back();
  }
  void BeginOpacityLayer(const SrSVGBox*, float opacity) override {
    opacity_layers.push_back(opacity);
    Save();
  }
  void EndOpacityLayer() override { Restore(); }
  canvas::PathFactory* PathFactory() override { return &factory; }
};

class RecordedParagraph : public canvas::Paragraph {
 public:
  std::vector<SrTextStyle> styles;
  void Layout(float) override {}
  void Draw(canvas::SrCanvas* canvas, float x, float) override {
    auto* recording = static_cast<RecordingCanvas*>(canvas);
    recording->text_x.push_back(x);
    for (const auto& style : styles) {
      recording->font_sizes.push_back(style.font_size);
      recording->text_colors.push_back(style.color);
    }
  }
};

class RecordingParagraphFactory : public canvas::ParagraphFactory {
 public:
  void PushTextStyle(const SrTextStyle& style) override {
    paragraph_->styles.push_back(style);
  }
  void PopTextStyle() override {}
  void SetParagraphStyle(SrParagraphStyle&&) override {}
  void AddText(const std::string&) override {}
  void Reset() override { paragraph_ = std::make_unique<RecordedParagraph>(); }
  std::unique_ptr<canvas::Paragraph> CreateParagraph() override {
    return std::move(paragraph_);
  }

 private:
  std::unique_ptr<RecordedParagraph> paragraph_ =
      std::make_unique<RecordedParagraph>();
};

std::unique_ptr<parser::SrSVGDOM> Parse(const std::string& content) {
  std::string svg = "<svg viewBox=\"0 0 200 100\">" + content + "</svg>";
  return parser::SrSVGDOM::make(svg.c_str(), svg.size(), nullptr);
}

TEST(SVGDOMUpdates, CanvasCanResolveAnonymousAndReferencedNodes) {
  class Capture : public RecordingCanvas {
   public:
    void SetRenderContext(const SrSVGRenderContext* context) override {
      const auto* state = static_cast<const parser::SrSVGTraversalState*>(
          context->traversal_state);
      if (state && state->current_node)
        nodes.push_back(state->current_node);
    }
    std::vector<const element::SrSVGNodeBase*> nodes;
  } canvas;
  auto dom = Parse(R"(<defs><circle id="dot" r="4"/></defs>)"
                   R"(<use href="#dot"/><text>abc</text><image/>)");
  ASSERT_TRUE(dom);
  auto* use = dom->NextSibling(dom->FirstChild(dom->Root()));
  auto* text = dom->NextSibling(use);
  auto* image = dom->NextSibling(text);
  parser::SrSVGTraversalState state;
  SrSVGRenderContext context{};
  context.traversal_state = &state;
  {
    parser::SrSVGRenderScope outer(&context, use);
    {
      parser::SrSVGRenderScope inner(&context, text);
      EXPECT_EQ(state.current_node, text);
    }
    EXPECT_EQ(state.current_node, use);
  }
  EXPECT_EQ(state.current_node, nullptr);
  dom->Render(&canvas, {0, 0, 200, 100});
  for (auto* node : {use, dom->GetElementById("dot"), text, image}) {
    ASSERT_TRUE(node);
    EXPECT_NE(std::find(canvas.nodes.begin(), canvas.nodes.end(), node),
              canvas.nodes.end());
  }
}

TEST(SVGDOMUpdates, EditsKeepSiblingsAndPreservePaintOrder) {
  auto dom = parser::SrSVGDOM::MakeEmpty("root");
  ASSERT_TRUE(dom->SetAttribute(dom->Root(), "viewBox", "0 0 200 100"));
  auto group = dom->CreateElement("g", "group");
  auto* g = static_cast<element::SrSVGG*>(group.get());
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), group));
  ASSERT_FALSE(group);
  auto base = dom->CreateElement("rect", "base");
  auto* original = base.get();
  ASSERT_TRUE(dom->InsertBefore(g, base));
  ASSERT_TRUE(dom->SetAttribute(original, "width", "100"));
  ASSERT_TRUE(dom->SetAttribute(original, "height", "80"));
  auto shape = dom->CreateElement("circle", "optional");
  auto* circle = shape.get();
  ASSERT_TRUE(dom->InsertBefore(g, shape, original));
  ASSERT_TRUE(dom->SetAttribute(circle, "cx", "40"));
  ASSERT_TRUE(dom->SetAttribute(circle, "cy", "40"));
  ASSERT_TRUE(dom->SetAttribute(circle, "r", "20"));
  auto duplicate = dom->CreateElement("circle", "base");
  EXPECT_FALSE(dom->InsertBefore(g, duplicate));
  EXPECT_FALSE(dom->InsertBefore(circle, duplicate));
  EXPECT_TRUE(duplicate);
  EXPECT_EQ(dom->Size(), 4u);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 0);
  ASSERT_EQ(canvas.draws.size(), 2u);
  EXPECT_EQ(canvas.draws[0].id, "optional");
  shape = dom->RemoveChild(circle);
  EXPECT_EQ(shape.get(), circle);
  EXPECT_FALSE(dom->RemoveChild(circle));
  canvas.draws.clear();
  dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 0);
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws[0].id, "base");
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), shape, g));
  shape = dom->RemoveChild(circle);
  ASSERT_TRUE(dom->InsertBefore(g, shape));
  EXPECT_EQ(g->children()[0], original);
  EXPECT_EQ(g->children()[1], circle);
  for (int i = 0; i < 80; ++i) {
    auto old = dom->RemoveChild(circle);
    shape = dom->CreateElement(i % 2 ? "rect" : "circle", "optional");
    circle = shape.get();
    ASSERT_TRUE(dom->InsertBefore(g, shape, i % 2 ? original : nullptr));
    ASSERT_EQ(g->children().size(), 2u);
    EXPECT_EQ(g->children()[i % 2], original);
  }
  // A parent may be released before its descendants get RemovedFrom().
  dom->RemoveChild(g).reset();
  ASSERT_TRUE(dom->RemoveChild(original));
  ASSERT_TRUE(dom->RemoveChild(circle));
  EXPECT_EQ(dom->Size(), 1u);
}

TEST(SVGDOMUpdates, InheritsOnlyFromTheCurrentParent) {
  auto dom = parser::SrSVGDOM::MakeEmpty("root");
  auto group = dom->CreateElement("g", "group");
  auto* g = static_cast<element::SrSVGNode*>(group.get());
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), group));
  ASSERT_TRUE(dom->SetAttribute(g, "fill", "#008080"));
  auto shape = dom->CreateElement("circle", "dot");
  auto* dot = static_cast<element::SrSVGNode*>(shape.get());
  ASSERT_TRUE(dom->InsertBefore(g, shape));
  ASSERT_TRUE(dom->SetAttribute(dot, "r", "10"));
  ASSERT_TRUE(dom->SetAttribute(dot, "fill", "#123456"));
  RecordingCanvas canvas;
  auto draw = [&] {
    canvas.draws.clear();
    dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 0);
  };
  draw();
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws.front().color, NSVG_RGB(18, 52, 86));
  ASSERT_TRUE(dom->RemoveAttribute(dot, "fill"));
  draw();
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws.front().color, NSVG_RGB(0, 128, 128));
  ASSERT_TRUE(dom->SetAttribute(g, "visibility", "hidden"));
  draw();
  EXPECT_TRUE(canvas.draws.empty());
  ASSERT_TRUE(dom->SetAttribute(dot, "visibility", "visible"));
  draw();
  ASSERT_EQ(canvas.draws.size(), 1u);
  ASSERT_TRUE(dom->RemoveAttribute(dot, "visibility"));
  draw();
  EXPECT_TRUE(canvas.draws.empty());
  dom->RemoveChild(g).reset();
  EXPECT_EQ(dot->authored_parent_, nullptr);
  shape = dom->RemoveChild(dot);
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), shape));
  draw();
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws.front().color, NSVG_RGB(0, 0, 0));
  ASSERT_TRUE(dom->RemoveAttribute(dot, "r"));
  draw();
  EXPECT_TRUE(canvas.draws.empty());
}

class SampledCircleCanvas : public RecordingCanvas {
 public:
  void DrawCircle(const char*, float x, float y, float,
                  const SrSVGRenderState&) override {
    cx = x;
    cy = y;
  }
  float cx = -1;
  float cy = -1;
};

TEST(SVGDOMUpdates, ColorInheritTracksParentAndUseAfterLiveEdits) {
  auto dom = Parse(R"(<g id="g" color="red">
    <circle id="c" r="3" style="color:inherit" color="red" fill="currentColor"/>
    </g><use href="#c" color="green"/>)");
  ASSERT_TRUE(dom);
  auto check = [&](uint32_t direct, uint32_t instance) {
    RecordingCanvas canvas;
    dom->Render(&canvas);
    ASSERT_EQ(2u, canvas.draws.size());
    EXPECT_EQ(direct, canvas.draws[0].color);
    EXPECT_EQ(instance, canvas.draws[1].color);
  };
  auto* c = dom->GetElementById("c");
  check(NSVG_RGB(255, 0, 0), NSVG_RGB(0, 128, 0));
  ASSERT_TRUE(dom->SetAttribute(c, "color", "black"));
  check(NSVG_RGB(0, 0, 0), NSVG_RGB(0, 0, 0));
  ASSERT_TRUE(dom->SetAttribute(c, "color", "inherit"));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("g"), "color", "blue"));
  check(NSVG_RGB(0, 0, 255), NSVG_RGB(0, 128, 0));
}

TEST(SVGDOMUpdates, InvalidInlinePaintPreservesDeclarationAndAnimationBase) {
  auto dom = Parse(R"(<circle r="3" style="fill:" fill="red">
      <animate attributeName="fill" to="blue" dur="2s"/>
    </circle>
    <circle r="3" stroke="red" style="stroke:bogus;fill:blue;fill: ;fill:#xyz"/>
    <circle r="3" style="color:bad-color" color="red" fill="currentColor"/>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_EQ(6u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(128, 0, 128), canvas.draws[0].color);
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[3].color);
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[4].stroke_color);
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[4].color);
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[5].color);
}

TEST(SVGDOMUpdates, SetEndBoundsImplicitAndIndefiniteDuration) {
  auto dom = Parse(R"(<circle r="3" visibility="hidden">
    <set id="s" attributeName="visibility" to="visible" begin="1s" end="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto check = [&](double end) {
    EXPECT_DOUBLE_EQ(end, dom->AnimationTimelineEndSeconds());
    for (double t : {.5, 1., 1.5, 2., 2.5, 3.}) {
      RecordingCanvas canvas;
      dom->RenderAtTime(&canvas, t);
      EXPECT_EQ(t >= 1 && t < end, !canvas.draws.empty()) << t;
    }
  };
  check(2);
  auto* s = dom->GetElementById("s");
  ASSERT_TRUE(dom->SetAttribute(s, "end", "3s"));
  check(3);
  ASSERT_TRUE(dom->SetAttribute(s, "dur", "indefinite"));
  check(3);
  ASSERT_TRUE(dom->SetAttribute(s, "max", "1s"));
  check(2);
  ASSERT_TRUE(dom->SetAttribute(s, "max", "indefinite"));
  ASSERT_TRUE(dom->SetAttribute(s, "end", "indefinite"));
  EXPECT_DOUBLE_EQ(1, dom->AnimationTimelineEndSeconds());
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 5);
  EXPECT_EQ(1u, canvas.draws.size());
}

TEST(SVGDOMUpdates, SetEndDrivesSyncbaseAndFreeze) {
  auto dom = Parse(R"(<circle cx="5" r="3">
    <set id="s" attributeName="cx" to="50" end="2s"/>
    <set attributeName="cy" to="20" begin="s.end" dur="1s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 2.5);
  EXPECT_FLOAT_EQ(5, canvas.cx);
  EXPECT_FLOAT_EQ(20, canvas.cy);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("s"), "fill", "freeze"));
  dom->RenderAtTime(&canvas, 2.5);
  EXPECT_FLOAT_EQ(50, canvas.cx);
}

TEST(SVGDOMUpdates, MotionPathLifetimeControlsFrameRequests) {
  auto dom = Parse(R"(<defs id="defs"><path id="route" d="M0 0L100 0"/></defs>
    <circle r="3"><animateMotion dur="2s" repeatCount="indefinite">
      <mpath id="link" href="#route"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  auto check = [&](bool running) {
    EXPECT_DOUBLE_EQ(running ? std::numeric_limits<double>::infinity() : 0,
                     dom->AnimationTimelineEndSeconds());
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_FLOAT_EQ(running ? 50 : 0, canvas.draws[0].matrix[4]);
  };
  auto* p = dom->GetElementById("route");
  check(true);
  auto path = dom->RemoveChild(p);
  ASSERT_TRUE(path);
  check(false);
  ASSERT_TRUE(dom->InsertBefore(dom->GetElementById("defs"), path));
  check(true);
  ASSERT_TRUE(dom->SetAttribute(p, "id", "other"));
  check(false);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("link"), "href", "#other"));
  check(true);
  ASSERT_TRUE(dom->RemoveAttribute(p, "d"));
  check(false);
  ASSERT_TRUE(dom->SetAttribute(p, "d", "M0 0L100 0"));
  check(true);
  ASSERT_TRUE(dom->RemoveChild(dom->GetElementById("defs")));
  check(false);
  renderer::SrSVGAnimatedRenderer renderer;
  renderer.SetDOM(std::move(dom));
  renderer.StartAnimation();
  EXPECT_FALSE(renderer.NeedsAnimationFrame());
}

TEST(SVGDOMUpdates, MotionWithNoPathStillHonorsOtherTracks) {
  auto dom = Parse(R"(<circle r="3" id="dot">
    <animateMotion dur="2s" repeatCount="indefinite"><mpath id="ref" href="#dot"/></animateMotion>
    <set attributeName="cx" to="5" dur="3s"/></circle>)");
  ASSERT_TRUE(dom);
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->RemoveChild(dom->GetElementById("ref")));
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, RepeatDurationAndCountConstrainEachOther) {
  auto dom = Parse(R"(<circle r="3" cx="5">
    <animate id="a" attributeName="cx" values="10;50" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto check = [&](double end, float at3) {
    EXPECT_DOUBLE_EQ(end, dom->AnimationTimelineEndSeconds());
    SampledCircleCanvas canvas;
    dom->RenderAtTime(&canvas, 3);
    EXPECT_FLOAT_EQ(at3, canvas.cx);
    dom->RenderAtTime(&canvas, 5);
    EXPECT_FLOAT_EQ(5, canvas.cx);
  };
  check(2, 5);
  ASSERT_TRUE(dom->SetAttribute(a, "repeatDur", "4s"));
  check(4, 30);
  ASSERT_TRUE(dom->SetAttribute(a, "repeatCount", "1"));
  check(2, 5);
  ASSERT_TRUE(dom->SetAttribute(a, "repeatCount", "2"));
  ASSERT_TRUE(dom->SetAttribute(a, "repeatDur", "indefinite"));
  check(4, 30);
  ASSERT_TRUE(dom->SetAttribute(a, "repeatDur", "2.5s"));
  check(2.5, 5);
  ASSERT_TRUE(dom->SetAttribute(a, "min", "4s"));
  check(4, 5);
  ASSERT_TRUE(dom->SetAttribute(a, "fill", "freeze"));
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 3);
  EXPECT_FLOAT_EQ(20, canvas.cx);
}

TEST(SVGDOMUpdates, StrokeDeclarationsCascadeThroughGroupsAndUse) {
  auto dom =
      Parse(R"(<g id="g" stroke="red"><g><path id="p" d="M0 0L10 0"/></g></g>
    <use id="u" href="#p" stroke="blue" stroke-linecap="square"
      stroke-linejoin="round" stroke-miterlimit="9" stroke-dashoffset="7"
      stroke-dasharray="3 1"/>)");
  ASSERT_TRUE(dom);
  auto* g = dom->GetElementById("g");
  auto* p = dom->GetElementById("p");
  auto draw = [&]() {
    RecordingCanvas canvas;
    dom->Render(&canvas);
    return canvas.draws;
  };
  ASSERT_TRUE(dom->SetAttribute(g, "stroke-linecap", "round"));
  ASSERT_TRUE(dom->SetAttribute(g, "stroke-linejoin", "bevel"));
  ASSERT_TRUE(dom->SetAttribute(g, "stroke-miterlimit", "6"));
  ASSERT_TRUE(dom->SetAttribute(g, "stroke-dashoffset", "2"));
  ASSERT_TRUE(dom->SetAttribute(g, "stroke-dasharray", "5 5"));
  auto inherited = [&]() {
    auto draws = draw();
    ASSERT_EQ(2u, draws.size());
    EXPECT_EQ(SR_SVG_STROKE_CAP_ROUND, draws[0].stroke_cap);
    EXPECT_EQ(SR_SVG_STROKE_JOIN_BEVEL, draws[0].stroke_join);
    EXPECT_FLOAT_EQ(6, draws[0].stroke_miter_limit);
    EXPECT_FLOAT_EQ(2, draws[0].stroke_dash_offset);
    EXPECT_EQ((std::vector<float>{5, 5}), draws[0].stroke_dash_array);
    EXPECT_EQ(SR_SVG_STROKE_CAP_SQUARE, draws[1].stroke_cap);
    EXPECT_EQ(SR_SVG_STROKE_JOIN_ROUND, draws[1].stroke_join);
    EXPECT_FLOAT_EQ(9, draws[1].stroke_miter_limit);
    EXPECT_FLOAT_EQ(7, draws[1].stroke_dash_offset);
    EXPECT_EQ((std::vector<float>{3, 1}), draws[1].stroke_dash_array);
  };
  inherited();
  ASSERT_TRUE(dom->SetAttribute(p, "stroke-linecap", "butt"));
  ASSERT_TRUE(dom->SetAttribute(p, "stroke-linejoin", "miter"));
  ASSERT_TRUE(dom->SetAttribute(p, "stroke-miterlimit", "4"));
  ASSERT_TRUE(dom->SetAttribute(p, "stroke-dashoffset", "0"));
  ASSERT_TRUE(dom->SetAttribute(p, "stroke-dasharray", "none"));
  auto draws = draw();
  ASSERT_EQ(2u, draws.size());
  for (const auto& entry : draws) {
    EXPECT_EQ(SR_SVG_STROKE_CAP_BUTT, entry.stroke_cap);
    EXPECT_EQ(SR_SVG_STROKE_JOIN_MITER, entry.stroke_join);
    EXPECT_FLOAT_EQ(4, entry.stroke_miter_limit);
    EXPECT_FLOAT_EQ(0, entry.stroke_dash_offset);
    EXPECT_TRUE(entry.stroke_dash_array.empty());
  }
  const char* names[] = {"stroke-linecap", "stroke-linejoin",
                         "stroke-miterlimit", "stroke-dashoffset",
                         "stroke-dasharray"};
  for (const char* name : names)
    ASSERT_TRUE(dom->SetAttribute(p, name, "inherit"));
  inherited();
  for (const char* name : names)
    ASSERT_TRUE(dom->RemoveAttribute(p, name));
  inherited();
}

TEST(SVGDOMUpdates, StrokeAnimationUsesCurrentInstanceAndRestoresInheritance) {
  auto dom = Parse(R"(<defs><g id="def"><path stroke="red" d="M0 0L10 0">
    <animate attributeName="stroke-dashoffset" to="10" dur="2s"/>
    <set attributeName="stroke-linecap" to="butt" dur="2s"/>
    </path></g></defs>
    <use href="#def" stroke-linecap="round" stroke-dashoffset="2"/>
    <use href="#def" stroke-linecap="square" stroke-dashoffset="6"/>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_EQ(4u, canvas.draws.size());
  EXPECT_FLOAT_EQ(6, canvas.draws[0].stroke_dash_offset);
  EXPECT_FLOAT_EQ(8, canvas.draws[1].stroke_dash_offset);
  EXPECT_EQ(SR_SVG_STROKE_CAP_BUTT, canvas.draws[0].stroke_cap);
  EXPECT_EQ(SR_SVG_STROKE_CAP_ROUND, canvas.draws[2].stroke_cap);
  EXPECT_EQ(SR_SVG_STROKE_CAP_SQUARE, canvas.draws[3].stroke_cap);
  EXPECT_FLOAT_EQ(2, canvas.draws[2].stroke_dash_offset);
  EXPECT_FLOAT_EQ(6, canvas.draws[3].stroke_dash_offset);
}

TEST(SVGDOMUpdates, FontAnimationResolvesLocalAndParentLengthsSeparately) {
  auto dom = Parse(
      R"(<text id="t" font-size="20"><tspan id="s" font-size="10">A<animate
    id="a" attributeName="font-size" to="40" dur="2s"/></tspan></text>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  auto* span = dom->GetElementById("s");
  ASSERT_TRUE(dom->SetAttribute(span, "font-size", "50%"));
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("t"), "font-size", "40"));
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->SetAttribute(span, "font-size", "10"));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("a"), "to", "150%"));
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  EXPECT_EQ((std::vector<float>{25, 25, 30, 35, 10}), canvas.font_sizes);
}

TEST(SVGDOMUpdates, PacedDistancesUseTheSameViewportAsInterpolation) {
  auto dom = Parse(R"(<circle r="4">
    <animate id="a" attributeName="cx" values="20;60;90" calcMode="paced" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto check = [&](float x) {
    SampledCircleCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    EXPECT_FLOAT_EQ(x, canvas.cx);
  };
  check(55);
  auto* a = dom->GetElementById("a");
  ASSERT_TRUE(dom->SetAttribute(a, "values", "10%;60;90"));
  check(55);
  ASSERT_TRUE(dom->SetAttribute(a, "values", "10%;30%;90px"));
  check(55);
  ASSERT_TRUE(dom->SetAttribute(dom->Root(), "viewBox", "0 0 100 100"));
  check(50);
}

TEST(SVGDOMUpdates, PacedOpacityNormalizesPercentagesBeforeMeasuring) {
  auto dom = Parse(R"(<circle r="3">
    <animate id="a" attributeName="fill-opacity" calcMode="paced"
             values="10%;30%;0.9" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_FALSE(dom->SetAttribute(a, "values", "50%;10px"));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(.5f, canvas.draws[0].opacity);
}

TEST(SVGDOMUpdates, MotionWithoutKeyPointsUsesTheSelectedMode) {
  auto dom = Parse(R"(<circle r="4"><animateMotion id="a" path="M0 0L100 0"
    keyTimes="0;1" keySplines="0 0 1 0" dur="2s" fill="freeze"/></circle>)");
  ASSERT_TRUE(dom);
  auto check = [&](const char* mode, float x) {
    ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("a"), "calcMode", mode));
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    dom->RenderAtTime(&canvas, 2);
    ASSERT_EQ(2u, canvas.draws.size());
    EXPECT_NEAR(x, canvas.draws[0].matrix[4], .01f);
    EXPECT_FLOAT_EQ(100, canvas.draws[1].matrix[4]);
  };
  check("linear", 50);
  check("discrete", 0);
  check("spline", 12.5f);
  check("paced", 50);
}

TEST(SVGDOMUpdates, DiscreteMotionStepsAtAuthoredVertices) {
  auto dom = Parse(R"(<defs><path id="p" d="M0 0Q10 10 20 0L100 0"/></defs>
    <circle r="3"><animateMotion id="a" dur="2s" calcMode="discrete">
      <mpath href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  auto check = [&](double time, float x) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, time);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_NEAR(x, canvas.draws[0].matrix[4], .001f);
    EXPECT_NEAR(0, canvas.draws[0].matrix[5], .001f);
  };
  check(.5, 0);
  check(1, 20);
  check(1.5, 100);
  auto* a = dom->GetElementById("a");
  ASSERT_TRUE(dom->SetAttribute(a, "keyTimes", "0;.25;1"));
  check(.5, 20);
  check(1.5, 20);
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("p"), "d", "M0 0L40 0L100 0"));
  check(.5, 40);
  ASSERT_TRUE(dom->SetAttribute(a, "calcMode", "paced"));
  check(1, 50);
}

TEST(SVGDOMUpdates, InvalidValuesListDoesNotReplaceLiveTrack) {
  auto dom = Parse(R"(<circle cx="5" r="4">
    <animate id="a" attributeName="cx" values="10;50" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("a");
  for (const char* bad :
       {"10;;90", "10; ;90", ";50", "", "bogus", "2;10pxjunk"}) {
    EXPECT_FALSE(dom->SetAttribute(track, "values", bad)) << bad;
    SampledCircleCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    EXPECT_FLOAT_EQ(30, canvas.cx);
    EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  }
  ASSERT_TRUE(dom->SetAttribute(track, "values", " 10 ; 90 "));
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(50, canvas.cx);
}

TEST(SVGDOMUpdates, InvalidValuesInXmlDisableOnlyTheAffectedTrack) {
  auto dom = Parse(R"(<circle cx="5" r="3">
    <animate id="a" attributeName="cx" values="10;;90" dur="5s"/>
    <animate id="paint" attributeName="fill" values="red;blue" dur="2s"/>
    <animateMotion id="move" values="0 0;100 0" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  EXPECT_FALSE(
      dom->SetAttribute(dom->GetElementById("paint"), "values", "red;bogus"));
  EXPECT_FALSE(
      dom->SetAttribute(dom->GetElementById("move"), "values", "0 0;5"));
  SampledCircleCanvas circle;
  dom->RenderAtTime(&circle, 1);
  EXPECT_FLOAT_EQ(5, circle.cx);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(128, 0, 128), canvas.draws[0].color);
  EXPECT_FLOAT_EQ(50, canvas.draws[0].matrix[4]);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("a"), "values", "10;90"));
  EXPECT_DOUBLE_EQ(5, dom->AnimationTimelineEndSeconds());
  dom->RenderAtTime(&circle, 2.5);
  EXPECT_FLOAT_EQ(50, circle.cx);
}

TEST(SVGDOMUpdates, RepeatedKeyTimesChooseTheLastValueAtTheBoundary) {
  auto dom = Parse(R"(<circle r="4"><animate id="a" attributeName="cx"
    values="10;30;50;70" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("a");
  ASSERT_TRUE(dom->SetAttribute(track, "keyTimes", "0;.5;.5;1"));
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, .999);
  EXPECT_NEAR(29.98f, canvas.cx, .001f);
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(50, canvas.cx);
  dom->RenderAtTime(&canvas, 1.001);
  EXPECT_NEAR(50.02f, canvas.cx, .001f);
  ASSERT_TRUE(dom->SetAttribute(track, "keyTimes", "0;0;.5;1"));
  dom->RenderAtTime(&canvas, 0);
  EXPECT_FLOAT_EQ(30, canvas.cx);
}

TEST(SVGDOMUpdates, ReferencedMaskAndMarkerRespectDisplayOnChildren) {
  auto dom = Parse(R"svg(<defs>
    <mask id="mask" display="none">
      <rect id="content" width="100" height="100" fill="white"/>
    </mask>
    <marker id="marker" markerUnits="userSpaceOnUse">
      <path id="tip" d="M0 0L3 1L0 2Z"/>
    </marker>
    </defs>
    <rect id="shape" width="100" height="100" mask="url(#mask)"/>
    <path id="line" d="M0 0L50 50" marker-end="url(#marker)"/>)svg");
  ASSERT_TRUE(dom);
  auto check = [&](std::vector<std::string> expected) {
    RecordingCanvas canvas;
    dom->Render(&canvas);
    std::vector<std::string> ids;
    for (const auto& draw : canvas.draws)
      ids.push_back(draw.id);
    EXPECT_EQ(expected, ids);
    EXPECT_TRUE(canvas.stack.empty());
  };
  check({"shape", "content", "line", "tip"});
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("marker"), "display", "none"));
  check({"shape", "content", "line", "tip"});
  for (auto* id : {"content", "tip"})
    ASSERT_TRUE(dom->SetAttribute(dom->GetElementById(id), "display", "none"));
  check({"shape", "line"});
  for (auto* id : {"content", "tip"})
    ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById(id), "display"));
  check({"shape", "content", "line", "tip"});
}

TEST(SVGDOMUpdates, PartialDrawKeepsAncestorClipAndMaskAroundSelectedChild) {
  auto dom = Parse(R"(<defs>
    <clipPath id="c"><rect width="20" height="100"/></clipPath>
    <mask id="m"><rect id="content" width="20" height="100" fill="white"/></mask>
    </defs><g id="group"><rect id="selected" width="100" height="100"
    clip-path="none" mask="none"/><circle id="sibling" r="4"/></g>)");
  ASSERT_TRUE(dom);
  auto* group = dom->GetElementById("group");
  auto* root = dom->Root()->AsContainer();
  element::IDMapper ids{{"m", dom->GetElementById("m")},
                        {"c", dom->GetElementById("c")}};
  parser::SrSVGTraversalState traversal;
  SrSVGRenderContext ctx{};
  ctx.view_port = ctx.view_box = {0, 0, 200, 100};
  ctx.traversal_state = &traversal;
  ctx.id_mapper = &ids;
  ASSERT_TRUE(dom->SetAttribute(group, "clip-path", "url(#c)"));
  struct ClipCanvas : RecordingCanvas {
    void DrawRect(const char* id, float, float, float, float, float, float,
                  const SrSVGRenderState& state) override {
      EXPECT_EQ(1u, clips.size());
      Record(id, state);
    }
  } clipped;
  ASSERT_TRUE(root->RenderChildPathAt(&clipped, ctx, {0, 0}));
  ASSERT_EQ(1u, clipped.clips.size());
  ASSERT_EQ(1u, clipped.draws.size());
  EXPECT_EQ("selected", clipped.draws[0].id);
  EXPECT_TRUE(clipped.stack.empty());

  ASSERT_TRUE(dom->RemoveAttribute(group, "clip-path"));
  ASSERT_TRUE(dom->SetAttribute(group, "mask", "url(#m)"));
  ctx.traversal_state = nullptr;
  RecordingCanvas masked;
  ASSERT_TRUE(root->RenderChildPathAt(&masked, ctx, {0, 0}));
  EXPECT_EQ(nullptr, ctx.traversal_state);
  ASSERT_EQ(2u, masked.draws.size());
  EXPECT_EQ("selected", masked.draws[0].id);
  EXPECT_EQ("content", masked.draws[1].id);
  EXPECT_TRUE(masked.stack.empty());
}

TEST(SVGDOMUpdates, RemovedUsePaintDoesNotLeakDefinitionAncestry) {
  auto dom = Parse(R"(<defs><g fill="red" stroke="blue"><g id="part">
    <circle r="5"><animate attributeName="fill" to="blue" dur="2s"/></circle>
    </g></g></defs><use id="u" href="#part" fill="lime" stroke="red"/>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGBA(0, 255, 0, 255), canvas.draws[0].color);
  auto* use = dom->GetElementById("u");
  ASSERT_TRUE(dom->RemoveAttribute(use, "fill"));
  ASSERT_TRUE(dom->RemoveAttribute(use, "stroke"));
  canvas.draws.clear();
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, 0);
  dom->RenderAtTime(&canvas, 2);
  ASSERT_EQ(3u, canvas.draws.size());
  for (const auto& draw : canvas.draws) {
    EXPECT_EQ(NSVG_RGBA(0, 0, 0, 255), draw.color);
    EXPECT_EQ(SERVAL_PAINT_NONE, draw.stroke_type);
  }
}

TEST(SVGDOMUpdates, ExplicitPaintInheritanceFollowsLiveParentAfterAnimation) {
  auto dom = Parse(R"(<g id="g" fill="red" stroke="lime">
    <circle id="c" r="5" fill="blue" stroke="none">
    <animate attributeName="fill" to="blue" dur="2s"/></circle></g>)");
  ASSERT_TRUE(dom);
  auto* c = dom->GetElementById("c");
  ASSERT_TRUE(dom->SetAttribute(c, "fill", "inherit"));
  ASSERT_TRUE(dom->SetAttribute(c, "stroke", "inherit"));
  RecordingCanvas canvas;
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, 0);
  auto* g = dom->GetElementById("g");
  ASSERT_TRUE(dom->SetAttribute(g, "fill", "lime"));
  ASSERT_TRUE(dom->SetAttribute(g, "stroke", "none"));
  dom->Render(&canvas);
  ASSERT_EQ(3u, canvas.draws.size());
  for (size_t i : {0, 1}) {
    EXPECT_EQ(NSVG_RGBA(255, 0, 0, 255), canvas.draws[i].color);
    EXPECT_EQ(NSVG_RGBA(0, 255, 0, 255), canvas.draws[i].stroke_color);
  }
  EXPECT_EQ(NSVG_RGBA(0, 255, 0, 255), canvas.draws[2].color);
  EXPECT_EQ(SERVAL_PAINT_NONE, canvas.draws[2].stroke_type);
}

TEST(SVGDOMUpdates, MixedLengthTracksUseCurrentViewBoxAndAxis) {
  auto dom = Parse(R"(<circle id="c" cx="10" cy="10" r="3">
    <animate attributeName="cx" to="50" dur="2s"/>
    <animate attributeName="cy" to="50px" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* c = dom->GetElementById("c");
  SampledCircleCanvas canvas;
  ASSERT_TRUE(dom->SetAttribute(c, "cx", "10px"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(30, canvas.cx);
  EXPECT_FLOAT_EQ(30, canvas.cy);
  for (auto* name : {"cx", "cy"})
    ASSERT_TRUE(dom->SetAttribute(c, name, "10%"));
  dom->RenderAtTime(&canvas, {0, 0, 400, 400}, 1);
  EXPECT_FLOAT_EQ(35, canvas.cx);
  EXPECT_FLOAT_EQ(30, canvas.cy);
  ASSERT_TRUE(dom->RemoveAttribute(dom->Root(), "viewBox"));
  dom->RenderAtTime(&canvas, {0, 0, 100, 300}, 1);
  EXPECT_FLOAT_EQ(30, canvas.cx);
  EXPECT_FLOAT_EQ(40, canvas.cy);
  dom->Render(&canvas, {0, 0, 100, 300});
  EXPECT_FLOAT_EQ(10, canvas.cx);
  EXPECT_FLOAT_EQ(30, canvas.cy);
}

TEST(SVGDOMUpdates, MixedLengthsUseAnimatedViewportAndAdditiveBase) {
  auto dom = Parse(
      R"(<animate attributeName="viewBox" values="0 0 200 100;0 0 400 200" dur="2s"/>
    <circle id="c" cx="10" cy="10" r="3">
      <animate attributeName="cx" by="20px" dur="2s"/>
      <animate attributeName="cy" from="10%" by="20" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("c"), "cx", "10%"));
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(40, canvas.cx);
  EXPECT_FLOAT_EQ(25, canvas.cy);
  dom->RenderAtTime(&canvas, 2);
  EXPECT_FLOAT_EQ(20, canvas.cx);
  EXPECT_FLOAT_EQ(10, canvas.cy);
}

TEST(SVGDOMUpdates, MixedLengthsFollowTargetThroughNestedViewports) {
  auto dom = Parse(R"(<animate href="#dot" attributeName="cx" to="50" dur="2s"/>
    <svg id="inner" viewBox="0 0 100 100"><g>
      <circle id="dot" cx="10%" cy="10%" r="3">
        <animate attributeName="cy" by="20" dur="2s"/>
      </circle>
    </g></svg>
    <svg id="other" viewBox="0 0 100 200">
      <animate attributeName="viewBox" values="0 0 100 200;0 0 500 600" dur="2s"/>
    </svg>)");
  ASSERT_TRUE(dom);
  auto* dot = dom->GetElementById("dot");
  SampledCircleCanvas canvas;
  auto check = [&](float x, float y) {
    dom->RenderAtTime(&canvas, {0, 0, 800, 500}, 1);
    EXPECT_FLOAT_EQ(x, canvas.cx);
    EXPECT_FLOAT_EQ(y, canvas.cy);
  };
  check(30, 20);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("inner"), "viewBox",
                                "0 0 400 300"));
  check(45, 40);
  ASSERT_TRUE(dom->MoveBefore(dom->GetElementById("other"), dot));
  check(40, 50);
  ASSERT_TRUE(dom->MoveBefore(dom->Root(), dot));
  check(35, 20);
}

TEST(SVGDOMUpdates, InvalidKeysDoNotRequestFramesAndCanRecover) {
  auto dom = Parse(R"(<circle cx="5" r="3">
    <animate id="a" attributeName="cx" values="10;50" keyTimes=".2;1"
             dur="2s" repeatCount="indefinite"/></circle>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("a");
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(track, "calcMode", "paced"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  ASSERT_TRUE(dom->SetAttribute(track, "calcMode", "linear"));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(track, "keyTimes", "0;1"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(30, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(track, "values", "10;30;50"));
  renderer::SrSVGAnimatedRenderer renderer;
  renderer.SetDOM(std::move(dom));
  renderer.StartAnimationAtTimeSeconds(0);
  EXPECT_FALSE(renderer.NeedsAnimationFrame());
  EXPECT_FALSE(renderer.OnFrameTimeSeconds(2001));
  renderer.Render(&canvas);
  EXPECT_FLOAT_EQ(5, canvas.cx);
}

TEST(SVGDOMUpdates, MotionPathChangesRefreshKeyValidationAndPlayback) {
  auto dom = Parse(R"(<defs><path id="path" d="M0 0L100 0"/></defs>
    <circle r="3">
      <animateMotion id="motion" values="0 0;50 0" calcMode="linear"
          rotate="90" keyTimes="0;bad" dur="2s" repeatCount="indefinite">
        <mpath id="link" href="#path"/>
      </animateMotion>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* motion = dom->GetElementById("motion");
  auto* link = dom->GetElementById("link");
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  ASSERT_TRUE(dom->RemoveAttribute(link, "href"));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(link, "href", "#path"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  EXPECT_FALSE(dom->SetAttribute(motion, "rotate", "90bad"));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_NEAR(1, canvas.draws[0].matrix[1], .001f);
  EXPECT_NEAR(50, canvas.draws[0].matrix[4], .001f);
  ASSERT_TRUE(dom->SetAttribute(motion, "rotate", "auto-reverse"));
  ASSERT_TRUE(dom->SetAttribute(motion, "rotate", "-15.5"));
  ASSERT_TRUE(dom->RemoveChild(link));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, UnboundTracksSupplySyncTimesWithoutExtendingPlayback) {
  auto dom = Parse(R"(<circle id="dot" cx="5" r="3">
    <animate id="driver" href="#absent" attributeName="cy" values="10;50" dur="2s"/>
    <animate id="loop" href="#missing" attributeName="cy" values="10;50"
             dur="2s" repeatCount="indefinite"/>
    <animate id="follower" attributeName="cx" values="10;50" begin="driver.end" dur="1s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 2.5);
  EXPECT_FLOAT_EQ(30, canvas.cx);
  auto* loop = dom->GetElementById("loop");
  ASSERT_TRUE(dom->SetAttribute(loop, "href", "#dot"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  ASSERT_TRUE(dom->SetAttribute(loop, "href", "#missing"));
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("driver"), "dur", "4s"));
  EXPECT_DOUBLE_EQ(5, dom->AnimationTimelineEndSeconds());
  auto* follower = dom->GetElementById("follower");
  ASSERT_TRUE(dom->SetAttribute(follower, "begin", "driver.end + 00:01.5"));
  EXPECT_DOUBLE_EQ(6.5, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(follower, "begin", "driver.end - 00:01.5"));
  EXPECT_DOUBLE_EQ(3.5, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, ClockFieldsAndSyncOffsetsAreValidatedBeforeEditing) {
  auto dom = Parse(R"(<circle r="3"><animate id="a" attributeName="cx"
    values="10;50" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  for (auto* name : {"dur", "repeatDur", "min", "max", "begin", "end"}) {
    for (auto* bad : {"1::2", "01::02", ":01:02", "01:02:", "1:2", "01:60",
                      "60:00", "01:02:03:04", "01:0 2", "00:01.2.3"})
      EXPECT_FALSE(dom->SetAttribute(a, name, bad)) << name << " " << bad;
  }
  EXPECT_FALSE(dom->SetAttribute(a, "begin", "1s;other.end+1::2"));
  EXPECT_FALSE(dom->SetAttribute(a, "end", "other.begin-01:99"));
  EXPECT_FALSE(dom->SetAttribute(a, "dur", "0s"));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(30, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(a, "dur", "01:02.5"));
  EXPECT_DOUBLE_EQ(62.5, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(a, "dur", "1:02:03.25"));
  ASSERT_TRUE(dom->SetAttribute(a, "begin", "-00:01.5"));
  EXPECT_DOUBLE_EQ(3721.75, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, KeySplinesRequireFourNumbersPerSegment) {
  auto dom = Parse(R"(<circle r="3" cx="5">
    <animate id="a" attributeName="cx" values="10;50" dur="2s"
      calcMode="spline" keyTimes="0;1" keySplines="0;0;1;1"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(5, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(a, "keySplines", "0, 0 1,0"));
  for (auto* bad : {"0;0;1;1", "0 0 1;1 0 0 1 1", "0 0 1 1 0 0 1 1",
                    "0 0 1 1;;0 0 1 1", "0 0 1 1;", "0+0 1 1"})
    EXPECT_FALSE(dom->SetAttribute(a, "keySplines", bad)) << bad;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_NEAR(15, canvas.cx, .01f);
  ASSERT_TRUE(dom->SetAttribute(a, "keySplines", "0,0,1,1 ; 0 0 1 0"));
  ASSERT_TRUE(dom->SetAttribute(a, "keyTimes", "0;.5;1"));
  ASSERT_TRUE(dom->SetAttribute(a, "values", "10;30;50"));
  dom->RenderAtTime(&canvas, 1.5);
  EXPECT_NEAR(32.5, canvas.cx, .01f);
}

TEST(SVGDOMUpdates, InvalidAnimationEnumsPreservePreviousBehavior) {
  auto dom = Parse(R"(<circle r="3" cx="5">
    <animate id="a" attributeName="cx" values="10;50" dur="2s"
      calcMode="discrete" fill="freeze" restart="never"/>
    <animateTransform id="t" attributeName="transform" type="scale"
      values="1;3" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  for (auto* name : {"calcMode", "fill", "restart", "additive", "accumulate"})
    EXPECT_FALSE(dom->SetAttribute(a, name, "bogus")) << name;
  EXPECT_FALSE(dom->SetAttribute(dom->GetElementById("t"), "type", "bogus"));
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(50, canvas.cx);
  dom->RenderAtTime(&canvas, 3);
  EXPECT_FLOAT_EQ(50, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(a, "fill", "remove"));
  ASSERT_TRUE(dom->SetAttribute(a, "restart", "whenNotActive"));
  ASSERT_TRUE(dom->SetAttribute(a, "additive", "replace"));
  ASSERT_TRUE(dom->SetAttribute(a, "accumulate", "none"));
  dom->RenderAtTime(&canvas, 3);
  EXPECT_FLOAT_EQ(5, canvas.cx);
}

TEST(SVGDOMUpdates, InvalidTimingListEditsAreAtomic) {
  auto dom = Parse(R"(<circle r="4" cx="10">
    <animate id="a" attributeName="cx" values="0;50" keyTimes="0;1"
      begin="0s" end="1.5s" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  SampledCircleCanvas canvas;
  EXPECT_DOUBLE_EQ(1.5, dom->AnimationTimelineEndSeconds());
  for (auto* name : {"keyTimes", "keyPoints", "keySplines"})
    EXPECT_FALSE(dom->SetAttribute(a, name, "0;bogus")) << name;
  EXPECT_FALSE(dom->SetAttribute(a, "keyTimes", "0;0.7;0.3;1"));
  EXPECT_FALSE(dom->SetAttribute(a, "keyPoints", "0;1.1"));
  EXPECT_FALSE(dom->SetAttribute(a, "keySplines", "0 0 1"));
  for (auto* name : {"begin", "end"}) {
    EXPECT_FALSE(dom->SetAttribute(a, name, "1..2s"));
    EXPECT_FALSE(dom->SetAttribute(a, name, "0.25s;clock.end+bad"));
  }
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(25, canvas.cx);
  EXPECT_DOUBLE_EQ(1.5, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(a, "end", "indefinite"));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, KeyTimesUseEffectiveModeRegardlessOfAttributeOrder) {
  for (const char* keys : {"keyTimes=\"0.2;1\" calcMode=\"paced\"",
                           "calcMode=\"paced\" keyTimes=\"0;bad\""}) {
    auto dom = Parse(std::string(R"(<circle cx="5" r="4">
      <animate id="a" attributeName="cx" values="10;50" dur="2s" )") +
                     keys + "/></circle>");
    ASSERT_TRUE(dom);
    auto* track = dom->GetElementById("a");
    SampledCircleCanvas canvas;
    auto check = [&](float expected) {
      dom->RenderAtTime(&canvas, 1);
      EXPECT_FLOAT_EQ(expected, canvas.cx) << keys;
    };
    check(30);
    ASSERT_TRUE(dom->SetAttribute(track, "calcMode", "linear"));
    check(5);
    ASSERT_TRUE(dom->SetAttribute(track, "calcMode", "paced"));
    check(30);
    ASSERT_TRUE(dom->SetAttribute(track, "keyTimes", "0;1"));
    EXPECT_FALSE(dom->SetAttribute(track, "keyTimes", "0.2;1"));
    ASSERT_TRUE(dom->SetAttribute(track, "calcMode", "linear"));
    check(30);
  }
}

TEST(SVGDOMUpdates, OnlySplineInterpolationUsesKeySplines) {
  auto dom = Parse(R"(<circle cx="5" r="4">
    <animate id="a" attributeName="cx" values="10;50" keyTimes="0;1"
             keySplines="bad" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("a");
  SampledCircleCanvas canvas;
  auto check = [&](const char* mode, float expected) {
    ASSERT_TRUE(dom->SetAttribute(track, "calcMode", mode));
    dom->RenderAtTime(&canvas, 1);
    EXPECT_NEAR(expected, canvas.cx, .01f) << mode;
  };
  check("linear", 30);
  check("discrete", 10);
  check("paced", 30);
  check("spline", 5);
  ASSERT_TRUE(dom->SetAttribute(track, "keySplines", "0 0 1 1"));
  check("spline", 30);
  EXPECT_FALSE(dom->SetAttribute(track, "keySplines", "0 0 1"));
  check("spline", 30);
}

TEST(SVGDOMUpdates, KeyCountsFollowLiveValuesAndInterpolationMode) {
  auto dom = Parse(R"(<circle cx="5" r="4">
    <animate id="a" attributeName="cx" values="10;50" dur="2s"
             keyTimes="0;.5;1" keySplines="0 0 1 1"/></circle>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("a");
  SampledCircleCanvas canvas;
  auto check = [&](float expected) {
    dom->RenderAtTime(&canvas, 1);
    EXPECT_NEAR(expected, canvas.cx, .01f);
  };
  check(5);
  ASSERT_TRUE(dom->SetAttribute(track, "values", "10;20;50"));
  check(20);
  ASSERT_TRUE(dom->SetAttribute(track, "calcMode", "spline"));
  check(5);
  ASSERT_TRUE(dom->SetAttribute(track, "keySplines", "0 0 1 1;0 0 1 1"));
  check(20);
  ASSERT_TRUE(dom->SetAttribute(track, "keyTimes", "0;.25;.75"));
  check(5);
  ASSERT_TRUE(dom->SetAttribute(track, "calcMode", "discrete"));
  check(20);
}

TEST(SVGDOMUpdates, MotionKeyPointsKeepTheirOwnTimingInPacedMode) {
  auto dom = Parse(R"(<circle r="4">
    <animateMotion id="a" path="M0 0L100 0" keyTimes=".2;1"
                   keySplines="bad" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("a");
  auto check = [&](float expected) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_NEAR(expected, canvas.draws[0].matrix[4], .01f);
  };
  check(50);
  ASSERT_TRUE(dom->SetAttribute(track, "calcMode", "linear"));
  check(50);
  ASSERT_TRUE(dom->SetAttribute(track, "calcMode", "paced"));
  ASSERT_TRUE(dom->SetAttribute(track, "keyPoints", "0;.25;1"));
  check(0);
  ASSERT_TRUE(dom->SetAttribute(track, "keyTimes", "0;1"));
  check(0);
  ASSERT_TRUE(dom->SetAttribute(track, "keyTimes", "0;.5;1"));
  check(25);
}

TEST(SVGDOMUpdates, PacedMotionDoesNotHideMalformedKeyPoints) {
  auto dom = Parse(R"(<circle r="4">
    <animateMotion id="a" values="0 0;100 0" keyPoints="bad"
                   keyTimes="0;1" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("a"), "keyPoints", "0;1"));
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_FLOAT_EQ(0, canvas.draws[0].matrix[4]);
  EXPECT_FLOAT_EQ(50, canvas.draws[1].matrix[4]);
}

TEST(SVGDOMUpdates, HigherPriorityValuesDisableImplicitByAddition) {
  auto dom = Parse(R"(<circle r="4" cx="10">
    <animate id="a" attributeName="cx" by="20" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("a");
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(20, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(track, "to", "50"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(30, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(track, "values", "10;70"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(40, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(track, "additive", "sum"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(50, canvas.cx);
}

TEST(SVGDOMUpdates, AnimationTracksPreserveAndRestoreEditedBase) {
  SampledCircleCanvas canvas;
  auto dom = parser::SrSVGDOM::MakeEmpty("svg");
  auto shape = dom->CreateElement("circle", "dot");
  auto* dot = shape.get();
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), shape));
  ASSERT_TRUE(dom->SetAttribute(dot, "cx", "20"));
  ASSERT_TRUE(dom->SetAttribute(dot, "cy", "40"));
  ASSERT_TRUE(dom->SetAttribute(dot, "r", "10"));
  auto track = dom->CreateElement("animate", "track");
  auto* anim = track.get();
  ASSERT_TRUE(dom->InsertBefore(dot, track));
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 0);
  ASSERT_TRUE(dom->SetAttribute(anim, "attributeName", "cx"));
  ASSERT_TRUE(dom->SetAttribute(anim, "values", "20;120;20"));
  ASSERT_TRUE(dom->SetAttribute(anim, "dur", "2s"));
  ASSERT_TRUE(dom->HasAnimations());
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 2);
  dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 1);
  EXPECT_FLOAT_EQ(canvas.cx, 120);
  ASSERT_TRUE(dom->SetAttribute(dot, "cx", "35"));
  auto other = dom->CreateElement("g", "g");
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), other));
  dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 1);
  EXPECT_FLOAT_EQ(canvas.cx, 120);
  track = dom->RemoveChild(anim);
  EXPECT_FALSE(dom->HasAnimations());
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 0);
  dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 1);
  EXPECT_FLOAT_EQ(canvas.cx, 35);
  ASSERT_TRUE(dom->InsertBefore(dot, track));
  ASSERT_TRUE(dom->SetAttribute(anim, "dur", "3s"));
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 3);
  ASSERT_TRUE(dom->SetAttribute(anim, "dur", "4s"));
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 4);
  dom->RemoveChild(dot).reset();
  EXPECT_FALSE(dom->HasAnimations());
  ASSERT_TRUE(dom->RemoveChild(anim));
  EXPECT_EQ(dom->Size(), 2u);
}

TEST(SVGDOMUpdates, TargetRemainsActiveUntilTheLastTrackIsRemoved) {
  SampledCircleCanvas canvas;
  auto dom = parser::SrSVGDOM::MakeEmpty();
  auto circle = dom->CreateElement("circle", "dot");
  auto* dot = circle.get();
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), circle));
  ASSERT_TRUE(dom->SetAttribute(dot, "cy", "30"));
  ASSERT_TRUE(dom->SetAttribute(dot, "r", "10"));
  auto first = dom->CreateElement("animate", "");
  auto* x = first.get();
  ASSERT_TRUE(dom->InsertBefore(dot, first));
  ASSERT_TRUE(dom->SetAttribute(x, "attributeName", "cx"));
  ASSERT_TRUE(dom->SetAttribute(x, "values", "0;100"));
  ASSERT_TRUE(dom->SetAttribute(x, "dur", "2s"));
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 2);
  auto second = dom->CreateElement("animate", "");
  auto* y = second.get();
  ASSERT_TRUE(dom->InsertBefore(dot, second, x));
  ASSERT_TRUE(dom->SetAttribute(y, "attributeName", "cy"));
  ASSERT_TRUE(dom->SetAttribute(y, "values", "0;100"));
  ASSERT_TRUE(dom->SetAttribute(y, "dur", "5s"));
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 5);
  ASSERT_TRUE(dom->SetAttribute(dot, "cx", "40"));
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 5);
  dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 1);
  EXPECT_FLOAT_EQ(canvas.cx, 50);
  EXPECT_FLOAT_EQ(canvas.cy, 20);
  ASSERT_TRUE(dom->RemoveChild(y));
  EXPECT_TRUE(dom->HasAnimations());
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 2);
  dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 1.5);
  EXPECT_FLOAT_EQ(canvas.cx, 75);
  EXPECT_FLOAT_EQ(canvas.cy, 30);
  ASSERT_TRUE(dom->RemoveChild(x));
  EXPECT_FALSE(dom->HasAnimations());
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 0);
  dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 1.5);
  EXPECT_FLOAT_EQ(canvas.cx, 40);
  EXPECT_FLOAT_EQ(canvas.cy, 30);
}

TEST(SVGDOMUpdates, RejectsInvalidLinksWithoutTakingOwnership) {
  auto dom = parser::SrSVGDOM::MakeEmpty("root");
  auto other = parser::SrSVGDOM::MakeEmpty("other");
  EXPECT_FALSE(dom->CreateElement("path", std::string("x\0y", 3)));
  EXPECT_FALSE(dom->CreateElement("unknown", "key"));
  EXPECT_TRUE(dom->CreateElement("rect"));
  EXPECT_FALSE(dom->RemoveChild(dom->Root()));
  auto group = dom->CreateElement("g", "group");
  auto* parent = group.get();
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), group));
  auto track = dom->CreateElement("animate", "");
  auto* anim = track.get();
  ASSERT_TRUE(dom->InsertBefore(parent, track));
  auto rect = dom->CreateElement("rect", "box");
  EXPECT_FALSE(dom->InsertBefore(other->Root(), rect));
  EXPECT_FALSE(dom->InsertBefore(parent, rect, other->Root()));
  EXPECT_FALSE(dom->InsertBefore(parent, rect, parent));
  ASSERT_TRUE(dom->InsertBefore(parent, rect, anim));
  EXPECT_TRUE(dom->SetAttribute(parent, "id", "changed"));
  EXPECT_FALSE(dom->SetAttribute(parent, "style", "id:changed"));
  EXPECT_FALSE(dom->SetAttribute(anim, "attributeName", "id"));
  EXPECT_EQ(parent->Id(), "changed");
  EXPECT_FALSE(dom->SetAttribute(other->Root(), "fill", "red"));
  EXPECT_TRUE(dom->SetAttribute(anim, "href", "#box"));
  EXPECT_FALSE(rect);
  EXPECT_EQ(dom->Size(), 4u);
}

TEST(SVGDOMUpdates, HonorsXmlNestingLimit) {
  auto dom = parser::SrSVGDOM::MakeEmpty("root");
  auto* parent = dom->Root();
  for (int i = 1; i < parser::kSVGMaxDepth; ++i) {
    auto group = dom->CreateElement("g", std::to_string(i));
    auto* child = group.get();
    ASSERT_TRUE(dom->InsertBefore(parent, group));
    parent = child;
  }
  auto extra = dom->CreateElement("rect", "extra");
  EXPECT_FALSE(dom->InsertBefore(parent, extra));
  EXPECT_TRUE(extra);
}

TEST(SVGDOMUpdates, CurrentColorAndDisplayFollowLiveParents) {
  auto dom = parser::SrSVGDOM::MakeEmpty("root");
  auto group = dom->CreateElement("g", "group");
  auto* g = group.get();
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), group));
  auto rect = dom->CreateElement("rect", "box");
  auto* box = rect.get();
  ASSERT_TRUE(dom->InsertBefore(g, rect));
  ASSERT_TRUE(dom->SetAttribute(box, "width", "10"));
  ASSERT_TRUE(dom->SetAttribute(box, "height", "20"));
  ASSERT_TRUE(dom->SetAttribute(box, "fill", "currentColor"));
  RecordingCanvas canvas;
  auto draw = [&] {
    canvas.draws.clear();
    dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 0);
  };
  dom->SetComputedColor(g, NSVG_RGB(1, 2, 3));
  draw();
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws[0].color, NSVG_RGB(1, 2, 3));
  dom->SetComputedColor(box, NSVG_RGB(4, 5, 6));
  dom->SetComputedColor(g, NSVG_RGB(7, 8, 9));
  draw();
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws[0].color, NSVG_RGB(4, 5, 6));
  dom->SetComputedColor(box, std::nullopt);
  ASSERT_TRUE(dom->SetAttribute(g, "display", "none"));
  ASSERT_TRUE(dom->SetAttribute(box, "visibility", "visible"));
  draw();
  EXPECT_TRUE(canvas.draws.empty());
  ASSERT_TRUE(dom->RemoveAttribute(g, "display"));
  draw();
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws[0].color, NSVG_RGB(7, 8, 9));
}

TEST(SVGDOMUpdates, AnimatedColorRestoresTheLatestComputedValue) {
  auto dom = parser::SrSVGDOM::MakeEmpty("root");
  auto shape = dom->CreateElement("circle", "dot");
  auto* dot = shape.get();
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), shape));
  ASSERT_TRUE(dom->SetAttribute(dot, "r", "10"));
  ASSERT_TRUE(dom->SetAttribute(dot, "fill", "currentColor"));
  auto track = dom->CreateElement("animate", "");
  auto* anim = track.get();
  ASSERT_TRUE(dom->InsertBefore(dot, track));
  ASSERT_TRUE(dom->SetAttribute(anim, "attributeName", "color"));
  ASSERT_TRUE(dom->SetAttribute(anim, "values", "#001122;#001122"));
  ASSERT_TRUE(dom->SetAttribute(anim, "dur", "1s"));
  RecordingCanvas canvas;
  for (uint32_t color : {NSVG_RGB(4, 5, 6), NSVG_RGB(7, 8, 9)}) {
    dom->SetComputedColor(dot, color);
    canvas.draws.clear();
    dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 0.5);
    dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 2);
    ASSERT_EQ(canvas.draws.size(), 2u);
    EXPECT_EQ(canvas.draws[0].color, NSVG_RGB(0, 17, 34));
    EXPECT_EQ(canvas.draws[1].color, color);
  }
}

TEST(SVGDOMUpdates, XmlUsesTheSameShapeVisibilityRules) {
  auto doc = Parse(R"(<g visibility="hidden">
    <rect width="5" height="5"/>
    <circle id="dot" visibility="visible" r="4"/>
    <g display="none"><circle visibility="visible" r="5"/></g>
  </g>)");
  ASSERT_TRUE(doc);
  RecordingCanvas canvas;
  doc->Render(&canvas, {0, 0, 200, 100});
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws[0].id, "dot");
}

TEST(SVGDOMUpdates, EmptyDocumentSharesTheXmlRenderingPath) {
  auto dom = parser::SrSVGDOM::MakeEmpty();
  ASSERT_TRUE(dom);
  ASSERT_EQ(dom->Size(), 1u);
  ASSERT_NE(dom->Root(), nullptr);
  EXPECT_FALSE(dom->HasAnimations());
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 0);
  EXPECT_FALSE(dom->RemoveChild(dom->Root()));
  EXPECT_FALSE(dom->SetAttribute(nullptr, "fill", "red"));
  EXPECT_FALSE(dom->RemoveAttribute(nullptr, "fill"));
  EXPECT_FALSE(dom->SetAttribute(dom->Root(), "fill", nullptr));
  auto shape = dom->CreateElement("rect", "tile");
  auto* tile = shape.get();
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), shape));
  ASSERT_TRUE(dom->SetAttribute(tile, "width", "20"));
  ASSERT_TRUE(dom->SetAttribute(tile, "height", "10"));
  ASSERT_TRUE(dom->SetAttribute(tile, "fill", "currentColor"));
  dom->SetDefaultColor(NSVG_RGB(8, 9, 10));
  RecordingCanvas canvas;
  dom->Render(&canvas, {0, 0, 200, 100});
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws[0].id, "tile");
  EXPECT_EQ(canvas.draws[0].color, NSVG_RGB(8, 9, 10));
}

TEST(SVGDOMUpdates, EditsParsedElementsWithoutRebuildingTheDocument) {
  auto dom = Parse(R"(<g fill="#008080"><circle id="dot" r="10" fill="red">
    <animate attributeName="cx" from="0" to="20" dur="2s"/>
  </circle></g>)");
  ASSERT_TRUE(dom);
  ASSERT_TRUE(dom->HasAnimations());
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 2);
  auto* root = static_cast<element::SrSVGSVG*>(dom->Root());
  ASSERT_EQ(root->ChildCount(), 1u);
  auto* group = static_cast<element::SrSVGG*>(root->children()[0]);
  ASSERT_EQ(group->ChildCount(), 1u);
  auto* dot = group->children()[0];
  ASSERT_TRUE(dom->RemoveAttribute(dot, "fill"));
  auto rect = dom->CreateElement("rect", "tile");
  auto* tile = rect.get();
  ASSERT_TRUE(dom->InsertBefore(group, rect, dot));
  ASSERT_TRUE(dom->SetAttribute(tile, "width", "10"));
  ASSERT_TRUE(dom->SetAttribute(tile, "height", "20"));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 1);
  ASSERT_EQ(canvas.draws.size(), 2u);
  EXPECT_EQ(canvas.draws[0].id, "tile");
  EXPECT_EQ(canvas.draws[1].id, "dot");
  EXPECT_EQ(canvas.draws[1].color, NSVG_RGB(0, 128, 128));
  EXPECT_EQ(group->children()[1], dot);
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 2);
  auto removed = dom->RemoveChild(dot);
  ASSERT_TRUE(removed);
  EXPECT_FALSE(dom->HasAnimations());
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 0);
  canvas.draws.clear();
  dom->Render(&canvas, {0, 0, 200, 100});
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws[0].id, "tile");
}

struct XmlTagCase {
  const char* tag;
  const char* parent;
  const char* attribute;
  const char* value;
};
constexpr XmlTagCase kXmlTagCases[] = {
    {"svg", "g", "width", "30"},
    {"g", "svg", "visibility", "hidden"},
    {"path", "g", "d", "M0 0L8 8Z"},
    {"rect", "g", "width", "20"},
    {"circle", "g", "cx", "12"},
    {"ellipse", "g", "rx", "10"},
    {"polygon", "g", "points", "0,0 5,0 5,5"},
    {"polyline", "g", "points", "0,0 5,5"},
    {"line", "g", "x2", "10"},
    {"defs", "svg", "color", "red"},
    {"use", "g", "href", "#shape"},
    {"linearGradient", "defs", "x1", "0.25"},
    {"radialGradient", "defs", "cx", "0.2"},
    {"stop", "linearGradient", "stop-opacity", "0.25"},
    {"pattern", "defs", "width", "6"},
    {"mask", "defs", "x", "6"},
    {"clipPath", "defs", "transform", "translate(2 3)"},
    {"marker", "defs", "refX", "4"},
    {"filter", "defs", "x", "5"},
    {"feGaussianBlur", "filter", "stdDeviation", "3"},
    {"feOffset", "filter", "dx", "6"},
    {"feColorMatrix", "filter", "x", "4"},
    {"feComposite", "filter", "x", "4"},
    {"feBlend", "filter", "x", "4"},
    {"feFlood", "filter", "x", "4"},
    {"image", "g", "href", "asset.png"},
    {"text", "g", "x", "6"},
    {"tspan", "text", "fill", "teal"},
    {"animate", "circle", "href", "#shape"},
    {"animateColor", "circle", "href", "#shape"},
    {"animateTransform", "circle", "href", "#shape"},
    {"animateMotion", "circle", "href", "#shape"},
    {"mpath", "animateMotion", "href", "#shape"},
    {"set", "circle", "href", "#shape"},
};
class SvgNodeLifecycle : public ::testing::TestWithParam<XmlTagCase> {};

TEST_P(SvgNodeLifecycle, InsertEditRemoveAndReinsert) {
  const auto test = GetParam();
  std::string content = "<path id=\"shape\" d=\"M0 0L8 8Z\"/>";
  std::string parent(test.parent);
  const bool root = parent == "svg";
  if (!root) {
    if (parent == "animateMotion")
      content += "<circle>";
    if (parent == "linearGradient" || parent == "filter")
      content += "<defs>";
    content += "<" + parent + " id=\"p\"/>";
    if (parent == "linearGradient" || parent == "filter")
      content += "</defs>";
    if (parent == "animateMotion")
      content += "</circle>";
  }
  auto dom = Parse(content);
  ASSERT_TRUE(dom);
  auto* container = root ? dom->Root() : dom->GetElementById("p");
  ASSERT_TRUE(container);
  const auto initial = dom->Size();
  auto child = dom->CreateElement(test.tag);
  ASSERT_TRUE(child);
  auto* node = child.get();
  EXPECT_TRUE(node->Id().empty());
  ASSERT_TRUE(dom->InsertBefore(container, child));
  EXPECT_EQ(dom->Size(), initial + 1);
  ASSERT_TRUE(dom->SetAttribute(node, "id", "added"));
  ASSERT_EQ(dom->GetElementById("added"), node);
  ASSERT_TRUE(dom->SetAttribute(node, test.attribute, test.value));
  ASSERT_TRUE(dom->RemoveAttribute(node, test.attribute));
  ASSERT_TRUE(dom->SetAttribute(node, test.attribute, test.value));
  child = dom->RemoveChild(node);
  ASSERT_EQ(child.get(), node);
  EXPECT_EQ(dom->Size(), initial);
  EXPECT_FALSE(dom->GetElementById("added"));
  ASSERT_TRUE(dom->InsertBefore(container, child));
  ASSERT_EQ(dom->GetElementById("added"), node);
  ASSERT_TRUE(dom->RemoveAttribute(node, "id"));
  EXPECT_FALSE(dom->GetElementById("added"));
  ASSERT_TRUE(dom->RemoveChild(node));
  EXPECT_EQ(dom->Size(), initial);
}

INSTANTIATE_TEST_SUITE_P(XmlFactory, SvgNodeLifecycle,
                         ::testing::ValuesIn(kXmlTagCases),
                         [](const auto& info) { return info.param.tag; });

TEST(SVGDOMUpdates, RejectsElementsOutsideTheXmlFactory) {
  auto dom = parser::SrSVGDOM::MakeEmpty();
  EXPECT_FALSE(dom->CreateElement("script"));
  EXPECT_FALSE(dom->CreateElement(nullptr));
}

TEST(SVGDOMUpdates, MixedXmlCanEditPathAndSiblingAcrossNonPaintingNodes) {
  auto dom = Parse(R"(<path id="p" d="M0 0L10 0L10 10Z"/>
    <defs id="defs"><linearGradient id="grad"><stop id="s"/></linearGradient></defs>
    <circle id="dot" cx="20" cy="20" r="8"/>)");
  ASSERT_TRUE(dom);
  auto* dot = dom->GetElementById("dot");
  auto* path = dom->GetElementById("p");
  auto* defs = dom->GetElementById("defs");
  ASSERT_TRUE(defs);
  ASSERT_TRUE(dom->SetAttribute(dot, "cx", "48"));
  ASSERT_TRUE(dom->SetAttribute(path, "d", "M0 0L20 0L10 20Z"));
  auto rect = dom->CreateElement("rect");
  auto* tile = rect.get();
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), rect, defs));
  ASSERT_TRUE(dom->SetAttribute(tile, "id", "tile"));
  ASSERT_TRUE(dom->SetAttribute(tile, "width", "12"));
  ASSERT_TRUE(dom->SetAttribute(tile, "height", "8"));
  RecordingCanvas draw;
  dom->Render(&draw, {0, 0, 200, 100});
  ASSERT_EQ(draw.draws.size(), 3u);
  EXPECT_EQ(draw.draws[0].id, "p");
  EXPECT_EQ(draw.draws[1].id, "tile");
  EXPECT_EQ(draw.draws[2].id, "dot");
  SampledCircleCanvas sampled;
  dom->Render(&sampled, {0, 0, 200, 100});
  EXPECT_FLOAT_EQ(sampled.cx, 48);
  ASSERT_TRUE(dom->RemoveAttribute(path, "d"));
  draw.draws.clear();
  dom->Render(&draw, {0, 0, 200, 100});
  ASSERT_EQ(draw.draws.size(), 2u);
  ASSERT_TRUE(dom->RemoveChild(dot));
  ASSERT_TRUE(dom->RemoveChild(path));
  EXPECT_FALSE(dom->GetElementById("p"));
}

TEST(SVGDOMUpdates, AnonymousNodesFollowDocumentOrderAcrossPaintLists) {
  auto dom = Parse(R"(<defs><linearGradient><stop/></linearGradient></defs>
      <g><path d="M0 0L10 10"/><animate attributeName="opacity" dur="2s"/></g>
      <use href="#a"/>)");
  ASSERT_TRUE(dom);
  auto* defs = dom->FirstChild(dom->Root());
  ASSERT_TRUE(defs);
  auto* group = dom->NextSibling(defs);
  ASSERT_TRUE(group);
  auto* path = dom->FirstChild(group);
  ASSERT_TRUE(path);
  auto* anim = dom->NextSibling(path);
  ASSERT_TRUE(anim);
  auto* use = dom->NextSibling(group);
  ASSERT_TRUE(use);
  EXPECT_FALSE(dom->NextSibling(use));
  EXPECT_EQ(use->Tag(), element::SrSVGTag::kUse);
  ASSERT_TRUE(dom->RemoveAttribute(use, "href"));
  EXPECT_TRUE(static_cast<element::SrSVGUse*>(use)->href().empty());
  auto* stop = dom->FirstChild(dom->FirstChild(defs));
  ASSERT_TRUE(dom->SetAttribute(stop, "stop-color", "red"));
  ASSERT_TRUE(dom->MoveBefore(group, anim, path));
  EXPECT_EQ(dom->FirstChild(group), anim);
  EXPECT_EQ(dom->NextSibling(anim), path);
  EXPECT_FALSE(dom->NextSibling(path));
  ASSERT_TRUE(dom->RemoveChild(defs));
  EXPECT_EQ(dom->FirstChild(dom->Root()), group);
  EXPECT_FALSE(dom->NextSibling(stop));
  EXPECT_TRUE(dom->HasAnimations());
  ASSERT_TRUE(dom->RemoveChild(anim));
  EXPECT_FALSE(dom->HasAnimations());
}

TEST(SVGDOMUpdates, MovePreservesTheWholeSubtreeAndItsAnimation) {
  auto dom = Parse(R"(<g id="a" fill="red"><g id="part">
    <circle id="dot" cx="7" r="4"><animate attributeName="cx" values="0;100" dur="2s"/></circle>
    </g></g><g id="b" fill="blue"><defs id="defs"/><path id="p" d="M0 0L8 8Z"/></g>)");
  ASSERT_TRUE(dom);
  auto* part = dom->GetElementById("part");
  auto* a = dom->GetElementById("a");
  auto* b = dom->GetElementById("b");
  auto* dot = dom->GetElementById("dot");
  auto* defs = dom->GetElementById("defs");
  auto* path = dom->GetElementById("p");
  const auto count = dom->Size();
  ASSERT_TRUE(dom->MoveBefore(b, part, defs));
  ASSERT_FALSE(dom->MoveBefore(part, b));
  ASSERT_FALSE(dom->MoveBefore(a, part, defs));
  ASSERT_FALSE(dom->MoveBefore(part, dom->Root()));
  EXPECT_EQ(dom->GetElementById("dot"), dot);
  EXPECT_EQ(dom->Size(), count);
  for (int i = 0; i < 20; ++i) {
    ASSERT_TRUE(dom->MoveBefore(b, part, i % 2 ? nullptr : defs));
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 1);
    ASSERT_EQ(canvas.draws.size(), 2u);
    EXPECT_EQ(canvas.draws[i % 2].id, "dot");
    EXPECT_EQ(canvas.draws[i % 2].color, NSVG_RGB(0, 0, 255));
    SampledCircleCanvas sampled;
    dom->RenderAtTime(&sampled, {0, 0, 200, 100}, 1);
    EXPECT_FLOAT_EQ(sampled.cx, 50);
  }
  ASSERT_TRUE(dom->MoveBefore(a, part));
  ASSERT_TRUE(dom->MoveBefore(a, path, part));
  ASSERT_TRUE(dom->MoveBefore(b, path));
  ASSERT_TRUE(dom->MoveBefore(dom->Root(), part, b));
  auto removed = dom->RemoveChild(part);
  ASSERT_TRUE(removed);
  EXPECT_FALSE(dom->HasAnimations());
  EXPECT_FALSE(dom->GetElementById("dot"));
  EXPECT_EQ(dom->GetElementById("p"), path);
  ASSERT_TRUE(dom->RemoveChild(dot));
  ASSERT_TRUE(dom->RemoveChild(b));
  ASSERT_TRUE(dom->RemoveChild(defs));
  ASSERT_TRUE(dom->RemoveChild(path));
  ASSERT_TRUE(dom->InsertBefore(a, removed));
  EXPECT_EQ(dom->GetElementById("part"), part);
}

TEST(SVGDOMUpdates, MoveRejectsExcessDepthBeforeChangingAnyLinks) {
  auto dom = Parse(R"(<g id="a"><g id="b"/></g>)");
  ASSERT_TRUE(dom);
  auto* parent = dom->Root();
  for (int i = 1; i < parser::kSVGMaxDepth - 1; ++i) {
    auto group = dom->CreateElement("g");
    auto* next = group.get();
    ASSERT_TRUE(dom->InsertBefore(parent, group));
    parent = next;
  }
  auto* a = dom->GetElementById("a");
  EXPECT_FALSE(dom->MoveBefore(parent, a));
  EXPECT_EQ(a->authored_parent_, dom->Root());
  EXPECT_EQ(dom->GetElementById("b")->authored_parent_, a);
}

TEST(SVGDOMUpdates, DefinitionLifetimeAndAnimatedStops) {
  auto dom = parser::SrSVGDOM::MakeEmpty();
  auto append = [&](auto* parent, const char* tag, const char* id) {
    auto item = dom->CreateElement(tag, id);
    auto* node = item.get();
    EXPECT_TRUE(dom->InsertBefore(parent, item));
    return node;
  };
  auto* defs = append(dom->Root(), "defs", "defs");
  auto* gradient = append(defs, "linearGradient", "paint");
  auto* stop = append(gradient, "stop", "s");
  auto* anim = append(stop, "animate", "track");
  ASSERT_TRUE(dom->SetAttribute(stop, "stop-color", "red"));
  ASSERT_TRUE(dom->SetAttribute(anim, "attributeName", "stop-opacity"));
  ASSERT_TRUE(dom->SetAttribute(anim, "values", "0;1"));
  ASSERT_TRUE(dom->SetAttribute(anim, "dur", "2s"));
  ASSERT_TRUE(dom->HasAnimations());
  ASSERT_TRUE(dom->RemoveAttribute(stop, "stop-color"));
  EXPECT_EQ(dom->GetElementById("paint"), gradient);
  EXPECT_FALSE(dom->SetAttribute(stop, "id", "paint"));
  EXPECT_EQ(dom->GetElementById("s"), stop);
  ASSERT_TRUE(dom->SetAttribute(gradient, "id", "other"));
  EXPECT_FALSE(dom->GetElementById("paint"));
  EXPECT_EQ(dom->GetElementById("other"), gradient);
  EXPECT_EQ(static_cast<element::SrSVGSVG*>(dom->Root())->ChildCount(), 0u);
  auto shape = append(dom->Root(), "path", "shape");
  ASSERT_TRUE(dom->SetAttribute(shape, "fill", "url(#other)"));
  ASSERT_TRUE(dom->SetAttribute(shape, "d", "M0 0L20 0L10 20Z"));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 1);
  ASSERT_EQ(canvas.draws.size(), 1u);
  dom->RemoveChild(defs).reset();
  EXPECT_FALSE(dom->GetElementById("other"));
  EXPECT_FALSE(dom->GetElementById("s"));
  EXPECT_FALSE(dom->HasAnimations());
  EXPECT_FALSE(dom->SetAttribute(stop, "id", "orphan"));
  dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 1);
  ASSERT_TRUE(dom->RemoveChild(stop));
  ASSERT_TRUE(dom->RemoveChild(anim));
  ASSERT_TRUE(dom->RemoveChild(gradient));
}

TEST(SVGDOMUpdates, SharedAnimationTargetSurvivesIdChangesInTrackOrder) {
  std::string xml = R"(<circle id="target" r="2" fill="red"/><g id="other"/>)";
  for (int i = 0; i < 512; ++i)
    xml += R"(<set href="#target" attributeName="fill" to="green" dur="2s"/>)";
  xml += R"(<set href="#target" attributeName="fill" to="blue" dur="2s"/>)";
  auto dom = Parse(xml);
  ASSERT_TRUE(dom);
  auto* other = dom->GetElementById("other");
  auto* target = dom->GetElementById("target");
  auto expect_color = [&](uint32_t color) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_EQ(color, canvas.draws.front().color);
  };
  for (int i = 0; i < 64; ++i)
    ASSERT_TRUE(dom->SetAttribute(other, "id", i % 2 ? "other" : "renamed"));
  expect_color(NSVG_RGB(0, 0, 255));
  ASSERT_TRUE(dom->SetAttribute(target, "id", "unbound"));
  EXPECT_FALSE(dom->HasAnimations());
  expect_color(NSVG_RGB(255, 0, 0));
  ASSERT_TRUE(dom->SetAttribute(target, "id", "target"));
  EXPECT_TRUE(dom->HasAnimations());
  expect_color(NSVG_RGB(0, 0, 255));
}

TEST(SVGDOMUpdates, HrefBindsLateAndRetargetsWithoutRebuilding) {
  auto dom = Parse(R"(<animate id="track" href="#dot" attributeName="cx"
     values="0;100" dur="2s"/><circle id="dot" cx="7" r="4"/>)");
  ASSERT_TRUE(dom);
  auto* dot = dom->GetElementById("dot");
  auto* anim = dom->GetElementById("track");
  ASSERT_TRUE(anim);
  auto sample = [&]() {
    SampledCircleCanvas canvas;
    dom->RenderAtTime(&canvas, {0, 0, 200, 100}, 1);
    return canvas.cx;
  };
  EXPECT_FLOAT_EQ(sample(), 50);
  ASSERT_TRUE(dom->SetAttribute(dot, "id", "other"));
  EXPECT_FALSE(dom->HasAnimations());
  EXPECT_FLOAT_EQ(sample(), 7);
  ASSERT_TRUE(dom->SetAttribute(anim, "href", "#other"));
  EXPECT_FLOAT_EQ(sample(), 50);
  auto detached = dom->RemoveChild(dot);
  EXPECT_FALSE(dom->HasAnimations());
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), detached));
  EXPECT_FLOAT_EQ(sample(), 50);
  ASSERT_TRUE(dom->RemoveChild(anim));
  EXPECT_FLOAT_EQ(sample(), 7);
}

TEST(SVGDOMUpdates, TextAndMotionChildrenCanBeRemovedInEitherOrder) {
  auto dom = Parse(R"(<text id="label">A<tspan id="part">B</tspan></text>
    <path id="route" d="M0 0L20 0"/><circle id="dot" r="2">
    <animateMotion id="motion" dur="2s"><mpath id="ref" href="#route"/></animateMotion>
    </circle>)");
  ASSERT_TRUE(dom);
  auto part = dom->RemoveChild(dom->GetElementById("part"));
  ASSERT_TRUE(part);
  auto* label = dom->GetElementById("label");
  ASSERT_TRUE(dom->InsertBefore(label, part));
  auto literal = dom->CreateTextNode("C");
  ASSERT_TRUE(dom->InsertBefore(label, literal, dom->GetElementById("part")));
  ASSERT_TRUE(dom->RemoveChild(label));
  auto* ref = dom->GetElementById("ref");
  ASSERT_TRUE(dom->SetAttribute(ref, "href", "#route"));
  ASSERT_TRUE(dom->RemoveAttribute(ref, "href"));
  ASSERT_TRUE(dom->RemoveChild(ref));
  ASSERT_TRUE(dom->RemoveChild(dom->GetElementById("motion")));
  EXPECT_FALSE(dom->HasAnimations());
}

const char* kMarker =
    "<marker id=\"m\" markerUnits=\"userSpaceOnUse\" overflow=\"visible\" "
    "orient=\"auto\"><path id=\"tip\" d=\"M0 0L3 1L0 2Z\"/></marker>";

TEST(SVGDOMUpdates, RemovingParentStylesClearsInheritedValues) {
  auto dom =
      Parse(R"(<g id="g" color="red" stroke-width="7" fill-opacity=".4" )"
            R"(stroke-opacity=".6">)"
            R"(<circle r="5" fill="currentColor" stroke="blue"/></g>)");
  ASSERT_TRUE(dom);
  auto* g = dom->GetElementById("g");
  dom->SetComputedColor(g, std::nullopt);
  ASSERT_TRUE(dom->RemoveAttribute(g, "stroke-width"));
  ASSERT_TRUE(dom->RemoveAttribute(g, "fill-opacity"));
  ASSERT_TRUE(dom->RemoveAttribute(g, "stroke-opacity"));
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(0, 0, 0), canvas.draws[0].color);
  EXPECT_FLOAT_EQ(1, canvas.draws[0].stroke_width);
  EXPECT_FLOAT_EQ(1, canvas.draws[0].opacity);
  EXPECT_FLOAT_EQ(1, canvas.draws[0].stroke_opacity);
}

TEST(SVGDOMUpdates, RemovingMarkersRestoresRemainingDeclarations) {
  auto dom =
      Parse(std::string(kMarker) +
            R"svg(<path id="p" d="M10 10L20 10" marker-end="url(#m)"/>)svg");
  ASSERT_TRUE(dom);
  auto* path = dom->GetElementById("p");
  ASSERT_TRUE(dom->RemoveAttribute(path, "marker-end"));
  RecordingCanvas canvas;
  dom->Render(&canvas);
  EXPECT_EQ(1u, canvas.draws.size());

  ASSERT_TRUE(dom->SetAttribute(path, "marker", "url(#m)"));
  ASSERT_TRUE(dom->SetAttribute(path, "marker-start", "none"));
  ASSERT_TRUE(dom->RemoveAttribute(path, "marker-start"));
  canvas.draws.clear();
  dom->Render(&canvas);
  EXPECT_EQ(3u, canvas.draws.size());
  ASSERT_TRUE(dom->SetAttribute(path, "marker-end", "url(#m)"));
  ASSERT_TRUE(dom->RemoveAttribute(path, "marker"));
  canvas.draws.clear();
  dom->Render(&canvas);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_FLOAT_EQ(20, canvas.draws[1].matrix[4]);
}

TEST(SVGDOMUpdates, UseVisibilityIsScopedAndAllowsExplicitOverrides) {
  auto dom = Parse(R"(<defs><g id="shape"><circle id="c" r="5"/></g></defs>)"
                   R"(<g visibility="hidden"><use href="#shape"/></g>)"
                   R"(<use href="#shape" x="20"/>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(20, canvas.draws[0].matrix[4]);
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("c"), "visibility", "visible"));
  canvas.draws.clear();
  dom->Render(&canvas);
  EXPECT_EQ(2u, canvas.draws.size());
}

TEST(SVGDOMUpdates, MovingGroupsUpdatesAnimationPriorityInDocumentOrder) {
  auto dom = Parse(
      R"(<circle id="c" r="5"/>)"
      R"(<g id="a"><set href="#c" attributeName="fill" to="red" dur="5s"/></g>)"
      R"(<g id="b"><set href="#c" attributeName="fill" to="blue" dur="5s"/></g>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[0].color);
  ASSERT_TRUE(dom->MoveBefore(dom->Root(), dom->GetElementById("b"),
                              dom->GetElementById("a")));
  canvas.draws.clear();
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[0].color);

  // Appending under an earlier group still precedes the later group's track.
  auto* a = dom->GetElementById("a");
  auto* b = dom->GetElementById("b");
  auto track = dom->RemoveChild(dom->FirstChild(b));
  ASSERT_TRUE(dom->InsertBefore(b, track));
  canvas.draws.clear();
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[0].color);
  ASSERT_TRUE(dom->MoveBefore(a, dom->FirstChild(b)));
  canvas.draws.clear();
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[0].color);
}

TEST(SVGDOMUpdates, MovingNestedTracksPreservesPriorityWithinTheBlock) {
  auto dom = Parse(R"(<circle id="c" r="5"/>
    <g id="outer"><g/><defs/><g id="block">
      <set href="#c" attributeName="fill" to="red" dur="6s"/>
      <g><set href="#c" attributeName="fill" to="blue" dur="2s"/></g>
    </g><g/></g>
    <g id="other"><g>
      <set href="#c" attributeName="fill" to="#00ff00" dur="4s"/>
    </g><defs id="slot"/></g>)");
  ASSERT_TRUE(dom);
  auto* block = dom->GetElementById("block");
  auto* other = dom->GetElementById("other");
  auto expect_fill = [&](double time, uint32_t color) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, time);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_EQ(color, canvas.draws[0].color);
  };
  expect_fill(1, NSVG_RGB(0, 255, 0));
  // Move two tracks past one track, with a non-painting sibling after them.
  ASSERT_TRUE(dom->MoveBefore(other, block, dom->GetElementById("slot")));
  expect_fill(1, NSVG_RGB(0, 0, 255));
  expect_fill(3, NSVG_RGB(255, 0, 0));
  ASSERT_TRUE(dom->MoveBefore(dom->Root(), block, other));
  expect_fill(1, NSVG_RGB(0, 255, 0));
  expect_fill(5, NSVG_RGB(255, 0, 0));
}

TEST(SVGDOMUpdates, RemovingMiddleTracksAndReinsertingAfterParentRemoval) {
  auto dom = Parse(R"(<circle id="c" r="5"/>
    <set href="#c" attributeName="fill" to="red" dur="6s"/>
    <g/><defs/><g id="block">
      <set id="blue" href="#c" attributeName="fill" to="blue" dur="9s"/>
      <set id="white" href="#c" attributeName="fill" to="white" dur="8s"/>
    </g><defs id="slot"/>
    <g><g><set href="#c" attributeName="fill" to="#00ff00" dur="2s"/></g></g>)");
  ASSERT_TRUE(dom);
  auto* blue = dom->GetElementById("blue");
  auto* white = dom->GetElementById("white");
  ASSERT_TRUE(dom->RemoveChild(dom->GetElementById("block")));
  EXPECT_DOUBLE_EQ(6, dom->AnimationTimelineEndSeconds());
  auto track = dom->RemoveChild(blue);
  ASSERT_TRUE(
      dom->InsertBefore(dom->Root(), track, dom->GetElementById("slot")));
  ASSERT_TRUE(dom->RemoveChild(white));
  dom->BindTargetAnimations();
  EXPECT_DOUBLE_EQ(9, dom->AnimationTimelineEndSeconds());
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->RenderAtTime(&canvas, 3);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(0, 255, 0), canvas.draws[0].color);
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[1].color);
  ASSERT_TRUE(dom->RemoveChild(blue));
  dom->RenderAtTime(&canvas, 3);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[2].color);
}

TEST(SVGDOMUpdates, ReparentingTrackAtSameOffsetChangesImplicitTarget) {
  auto dom = Parse(R"(<circle id="a" r="5">
    <set id="track" attributeName="fill" to="blue" dur="5s"/>
    </circle><circle id="b" r="5"/>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto* b = dom->GetElementById("b");
  ASSERT_TRUE(a->HasAnimations());
  ASSERT_TRUE(dom->MoveBefore(b, dom->GetElementById("track")));
  EXPECT_FALSE(a->HasAnimations());
  EXPECT_TRUE(b->HasAnimations());
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(0, 0, 0), canvas.draws[0].color);
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[1].color);
}

TEST(SVGDOMUpdates, ReorderAdjacentTracksInMiddleOfWideContainer) {
  std::string pad;
  for (int i = 0; i < 4096; ++i)
    pad += "<rect/>";
  auto dom = Parse(
      R"(<circle id="c" r="5"/><g id="g">)" + pad +
      R"(<set id="red" href="#c" attributeName="fill" to="red" dur="2s"/>)"
      R"(<defs id="left"/>)"
      R"(<set href="#c" attributeName="fill" to="blue" dur="2s"/>)"
      R"(<defs id="right"/>)" +
      pad + "</g>");
  ASSERT_TRUE(dom);
  auto* group = dom->GetElementById("g");
  auto* red = dom->GetElementById("red");
  auto* left = dom->GetElementById("left");
  auto* right = dom->GetElementById("right");
  ASSERT_TRUE(red && left && right);
  // Exhaust the initial gap and force relabeling around a live track.
  for (int i = 0; i < 96; ++i) {
    auto item = dom->CreateElement("defs");
    ASSERT_TRUE(dom->InsertBefore(group, item, left));
  }
  for (int i = 0; i < 256; ++i)
    ASSERT_TRUE(dom->MoveBefore(group, red, i % 2 ? left : right));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->MoveBefore(group, red, right));
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[0].color);
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[1].color);
}

TEST(SVGDOMUpdates, AnimatedMotionPathSurvivesUnrelatedIdChange) {
  auto dom = Parse(R"(<defs><path id="route" d="M0 0 L20 0"/></defs>
    <circle r="2"><animateMotion dur="2s"><mpath href="#route"/></animateMotion></circle>
    <animate href="#route" attributeName="d" from="M0 0 L20 0" to="M0 0 L100 0" dur="2s"/>
    <g id="other"/>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("other"), "id", "new"));
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_FLOAT_EQ(30, canvas.draws[0].matrix[4]);
  EXPECT_FLOAT_EQ(canvas.draws[0].matrix[4], canvas.draws[1].matrix[4]);
}

TEST(SVGDOMUpdates, ClickHandlersBelongToHostElements) {
  auto dom = Parse(R"(<circle id="c" r="1" onclick="ignored"/>)");
  ASSERT_TRUE(dom);
  auto* circle = dom->GetElementById("c");
  ASSERT_TRUE(circle);
  for (auto name : {"onclick", "onClick", "data-click", "data-action"})
    EXPECT_FALSE(dom->SetAttribute(circle, name, "clicked"));
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_EQ("c", canvas.draws[0].id);
}

TEST(SVGDOMUpdates, RemovalRestoresResourceCoordinateSystems) {
  auto dom = Parse(R"(<defs><linearGradient id="g"/><radialGradient id="r"/>
      <clipPath id="cp"/><mask id="m"/><filter id="f"/></defs>)");
  ASSERT_TRUE(dom);
  auto* g =
      static_cast<element::SrSVGLinearGradient*>(dom->GetElementById("g"));
  auto* r =
      static_cast<element::SrSVGRadialGradient*>(dom->GetElementById("r"));
  auto* cp = static_cast<element::SrSVGClipPath*>(dom->GetElementById("cp"));
  auto* mask = static_cast<element::SrSVGMask*>(dom->GetElementById("m"));
  auto* filter = static_cast<element::SrSVGFilter*>(dom->GetElementById("f"));
  auto edit = [&](parser::SrSVGDOM::Node* node, const char* name,
                  const char* value) {
    ASSERT_TRUE(dom->SetAttribute(node, name, value));
    ASSERT_TRUE(dom->RemoveAttribute(node, name));
  };
  edit(g, "gradientUnits", "userSpaceOnUse");
  edit(r, "gradientUnits", "userSpaceOnUse");
  edit(cp, "clipPathUnits", "objectBoundingBox");
  edit(mask, "maskUnits", "userSpaceOnUse");
  edit(mask, "maskContentUnits", "objectBoundingBox");
  edit(mask, "mask-type", "alpha");
  edit(filter, "filterUnits", "userSpaceOnUse");
  edit(filter, "primitiveUnits", "objectBoundingBox");
  EXPECT_EQ(SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX, g->gradient_units());
  EXPECT_EQ(SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX, r->gradient_units());
  EXPECT_EQ(SR_SVG_OBB_UNIT_TYPE_USER_SPACE_ON_USE, cp->clip_path_units());
  EXPECT_EQ(SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX, mask->mask_units());
  EXPECT_EQ(SR_SVG_OBB_UNIT_TYPE_USER_SPACE_ON_USE, mask->mask_content_units());
  EXPECT_TRUE(mask->mask_is_luminance());
  EXPECT_EQ(SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX, filter->filter_units());
  EXPECT_EQ(SR_SVG_OBB_UNIT_TYPE_USER_SPACE_ON_USE, filter->primitive_units());
}

TEST(SVGDOMUpdates, ClipGeometrySkipsHiddenChildrenGroupsAndUseTargets) {
  struct CountingFactory : TestPathFactory {
    int circles = 0;
    std::unique_ptr<canvas::Path> CreateCircle(float, float, float) override {
      ++circles;
      return CreateMutable();
    }
  };
  struct ClipCanvas : RecordingCanvas {
    CountingFactory path;
    canvas::PathFactory* PathFactory() override { return &path; }
  } canvas;
  auto dom = Parse(R"SVG(<defs><circle id="target" r="3"/>
    <clipPath id="cp"><circle id="clip" r="8"/><g id="group"><circle r="4"/></g>
    <use href="#target"/></clipPath></defs>
    <rect width="15" height="15" clip-path="url(#cp)"/>)SVG");
  ASSERT_TRUE(dom);
  dom->Render(&canvas);
  EXPECT_EQ(3, canvas.path.circles);
  for (auto id : {"clip", "group", "target"})
    ASSERT_TRUE(dom->SetAttribute(dom->GetElementById(id), "display", "none"));
  canvas.path.circles = 0;
  dom->Render(&canvas);
  EXPECT_EQ(0, canvas.path.circles);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("target"), "display"));
  dom->Render(&canvas);
  EXPECT_EQ(1, canvas.path.circles);
}

TEST(SVGDOMUpdates, ContentAppliesInlineStyleAfterPresentationAttributes) {
  const std::string svg = R"(<svg viewBox="0 0 100 100">
    <g style="fill-opacity: .6">
      <circle id="first" r="4" style="fill: red; fill: blue" fill="red"/>
      <circle id="second" r="4" fill="red" style="fill: blue;"/>
    </g></svg>)";
  renderer::SrSVGAnimatedRenderer renderer;
  ASSERT_TRUE(renderer.SetContent(svg.data(), svg.size(), nullptr));
  RecordingCanvas canvas;
  renderer.Render(&canvas);
  ASSERT_EQ(2u, canvas.draws.size());
  for (const auto& draw : canvas.draws) {
    EXPECT_EQ(NSVG_RGB(0, 0, 255), draw.color);
    EXPECT_FLOAT_EQ(.6f, draw.opacity);
  }
}

TEST(SVGDOMUpdates, XmlStyleSetsAnimationBaseAndRejectsLiveStyleChanges) {
  auto dom = Parse(R"(<circle id="c" r="5" style="fill:blue" fill="red">
    <animate attributeName="fill" to="black" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* c = dom->GetElementById("c");
  auto check = [&](uint32_t color, uint32_t half) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    dom->Render(&canvas);
    ASSERT_EQ(2u, canvas.draws.size());
    EXPECT_EQ(half, canvas.draws[0].color);
    EXPECT_EQ(color, canvas.draws[1].color);
  };
  EXPECT_FALSE(dom->SetAttribute(c, "style", "fill:red"));
  EXPECT_FALSE(dom->SetAttribute(c, "style", ""));
  EXPECT_FALSE(dom->RemoveAttribute(c, "style"));
  check(NSVG_RGB(0, 0, 255), NSVG_RGB(0, 0, 128));
  // After parsing there is one editable base value per property.
  ASSERT_TRUE(dom->SetAttribute(c, "fill", "#00c800"));
  check(NSVG_RGB(0, 200, 0), NSVG_RGB(0, 100, 0));
  ASSERT_TRUE(dom->RemoveAttribute(c, "fill"));
  check(NSVG_RGB(0, 0, 0), NSVG_RGB(0, 0, 0));
}

TEST(SVGDOMUpdates, HostEditsUseIndividualAttributesForInheritance) {
  auto dom = parser::SrSVGDOM::MakeEmpty();
  auto group = dom->CreateElement("g");
  auto* parent = group.get();
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), group));
  auto circle = dom->CreateElement("circle");
  ASSERT_TRUE(dom->InsertBefore(parent, circle));
  ASSERT_TRUE(dom->SetAttribute(dom->FirstChild(parent), "r", "4"));
  ASSERT_TRUE(dom->SetAttribute(parent, "fill-opacity", ".4"));
  ASSERT_TRUE(dom->SetAttribute(parent, "fill", "red"));
  EXPECT_FALSE(dom->SetAttribute(parent, "style", "fill:blue;fill-opacity:.8"));
  EXPECT_FALSE(dom->RemoveAttribute(parent, "style"));
  RecordingCanvas canvas;
  dom->Render(&canvas, {0, 0, 100, 100});
  ASSERT_TRUE(dom->SetAttribute(parent, "fill", "#00c800"));
  dom->Render(&canvas, {0, 0, 100, 100});
  ASSERT_TRUE(dom->RemoveAttribute(parent, "fill-opacity"));
  dom->Render(&canvas, {0, 0, 100, 100});
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[0].color);
  EXPECT_FLOAT_EQ(.4f, canvas.draws[0].opacity);
  EXPECT_EQ(NSVG_RGB(0, 200, 0), canvas.draws[1].color);
  EXPECT_FLOAT_EQ(.4f, canvas.draws[1].opacity);
  EXPECT_EQ(NSVG_RGB(0, 200, 0), canvas.draws[2].color);
  EXPECT_FLOAT_EQ(1.f, canvas.draws[2].opacity);
}

TEST(SVGDOMUpdates, ClearingHostColorResumesInheritanceFromXmlStyle) {
  auto dom = Parse(R"(<g color="red" style="color:blue;fill:currentColor">
    <circle id="c" r="4"><animate attributeName="color" to="black" dur="2s"/>
    </circle></g>)");
  ASSERT_TRUE(dom);
  auto* c = dom->GetElementById("c");
  dom->SetComputedColor(c, NSVG_RGB(0, 200, 0));
  EXPECT_FALSE(dom->SetAttribute(c, "style", "color:red"));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  dom->SetComputedColor(c, std::nullopt);
  dom->Render(&canvas);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(0, 100, 0), canvas.draws[0].color);
  EXPECT_EQ(NSVG_RGB(0, 200, 0), canvas.draws[1].color);
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[2].color);
}

TEST(SVGDOMUpdates, XmlStopStyleSurvivesAnimationAndRejectsLiveStyleChanges) {
  auto dom = Parse(R"(<defs><linearGradient>
    <stop id="s" stop-opacity=".3" style="stop-opacity:.7">
      <set attributeName="stop-opacity" to=".9" dur="2s"/>
    </stop></linearGradient></defs>)");
  ASSERT_TRUE(dom);
  auto* stop = static_cast<element::SrSVGStop*>(dom->GetElementById("s"));
  ASSERT_TRUE(stop);
  EXPECT_FALSE(dom->SetAttribute(stop, "style", "stop-opacity:.2"));
  EXPECT_FALSE(dom->RemoveAttribute(stop, "style"));
  EXPECT_FLOAT_EQ(.7f, stop->stop_.stopOpacity.value);
  stop->ApplyAnimations(1, nullptr);
  EXPECT_FLOAT_EQ(.9f, stop->stop_.stopOpacity.value);
  stop->RestoreAnimatedAttributes();
  EXPECT_FLOAT_EQ(.7f, stop->stop_.stopOpacity.value);
  ASSERT_TRUE(dom->SetAttribute(stop, "stop-opacity", ".4"));
  stop->ApplyAnimations(1, nullptr);
  stop->RestoreAnimatedAttributes();
  EXPECT_FLOAT_EQ(.4f, stop->stop_.stopOpacity.value);
}

TEST(SVGDOMUpdates, XmlMarkerStyleOverridesPresentationShorthand) {
  auto dom = Parse(std::string(kMarker) +
                   R"svg(<path id="p" d="M10 10L20 10" style="marker-end:none"
               marker="url(#m)"/>)svg");
  ASSERT_TRUE(dom);
  auto* path = dom->GetElementById("p");
  EXPECT_FALSE(dom->SetAttribute(path, "style", "marker:none"));
  EXPECT_FALSE(dom->RemoveAttribute(path, "style"));
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_FLOAT_EQ(10, canvas.draws[1].matrix[4]);
}

TEST(SVGDOMUpdates, InlineStyleRestoredAfterDynamicAnimation) {
  auto dom = Parse(
      R"(<circle id="c" r="5" style="fill:green;fill:red" fill="white"/>)");
  ASSERT_TRUE(dom);
  auto* c = dom->GetElementById("c");
  auto animation = dom->CreateElement("set");
  auto* track = animation.get();
  ASSERT_TRUE(dom->InsertBefore(c, animation));
  ASSERT_TRUE(dom->SetAttribute(track, "attributeName", "fill"));
  ASSERT_TRUE(dom->SetAttribute(track, "to", "blue"));
  ASSERT_TRUE(dom->SetAttribute(track, "dur", "2s"));
  RecordingCanvas canvas;
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->RemoveChild(track));
  dom->Render(&canvas);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[0].color);
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[1].color);
  EXPECT_EQ(canvas.draws[0].color, canvas.draws[2].color);
}

TEST(SVGDOMUpdates, RootCssTransformIsNotRestoredTwiceAfterAnimation) {
  const std::string svg =
      R"SVG(<svg viewBox="0 0 100 100" style="transform:translate(10 0)">
    <set attributeName="transform" to="translate(20 0)" dur="2s"/>
    <circle r="2"/></svg>)SVG";
  auto dom = parser::SrSVGDOM::make(svg.data(), svg.size(), nullptr);
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_FLOAT_EQ(10, canvas.draws[0].matrix[4]);
  EXPECT_FLOAT_EQ(30, canvas.draws[1].matrix[4]);
  EXPECT_FLOAT_EQ(10, canvas.draws[2].matrix[4]);
  EXPECT_FALSE(
      dom->SetAttribute(dom->Root(), "style", "transform:translate(40 0)"));
  EXPECT_FALSE(dom->RemoveAttribute(dom->Root(), "style"));
  dom->Render(&canvas);
  ASSERT_EQ(4u, canvas.draws.size());
  EXPECT_FLOAT_EQ(10, canvas.draws[3].matrix[4]);
}

TEST(SVGDOMUpdates, HrefHasPriorityAndFallsBackToXlink) {
  auto dom = Parse(R"(<defs><circle id="a" r="5"/><circle id="b" r="4"/>
    <pattern id="p" href="#a" xlink:href="#b"/></defs>
    <use id="u" href="#a"><set attributeName="xlink:href" to="#b" dur="2s"/></use>
    <image id="img" width="2" height="2" href="#a" xlink:href="#b"/>)");
  ASSERT_TRUE(dom);
  auto* use = static_cast<element::SrSVGUse*>(dom->GetElementById("u"));
  auto* pattern = static_cast<element::SrSVGPattern*>(dom->GetElementById("p"));
  auto* img = dom->GetElementById("img");
  ASSERT_TRUE(dom->RemoveAttribute(use, "xlink:href"));
  EXPECT_EQ("a", use->href());
  ASSERT_TRUE(dom->SetAttribute(use, "xlink:href", "#b"));
  EXPECT_EQ("a", use->href());
  EXPECT_EQ("a", pattern->href());
  struct ImageCanvas : RecordingCanvas {
    std::string src;
    void DrawImage(const char* url, float, float, float, float,
                   const SrSVGPreserveAspectRatio&, float) override {
      src = url;
    }
  } canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_EQ("a", use->href());
  EXPECT_EQ("#a", canvas.src);
  for (auto* node : {dom->GetElementById("u"), dom->GetElementById("p"), img})
    ASSERT_TRUE(dom->RemoveAttribute(node, "href"));
  dom->Render(&canvas);
  EXPECT_EQ("#b", canvas.src);
  EXPECT_EQ("b", use->href());
  EXPECT_EQ("b", pattern->href());
}

TEST(SVGDOMUpdates, RemovingHrefRebindsAnimationAndMotionPathFallbacks) {
  auto dom = Parse(
      R"(<defs><path id="p" d="M0 0L20 0"/><path id="q" d="M0 0L80 0"/></defs>
    <circle id="a" r="3"><animateMotion dur="2s">
      <mpath id="mp" href="#p" xlink:href="#q"/></animateMotion></circle>
    <circle id="b" r="3"/>
    <set id="track" href="#a" xlink:href="#b" attributeName="fill" to="blue" dur="2s"/>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("track"), "href"));
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("mp"), "href"));
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(4u, canvas.draws.size());
  EXPECT_FLOAT_EQ(10, canvas.draws[0].matrix[4]);
  EXPECT_FLOAT_EQ(40, canvas.draws[2].matrix[4]);
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[0].color);
  EXPECT_EQ(NSVG_RGB(0, 0, 0), canvas.draws[2].color);
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[3].color);
}

TEST(SVGDOMUpdates, PartialDrawingRespectsDisplayNoneOnRootAndGroup) {
  auto dom = Parse(R"(<g id="g"><circle r="5"/></g>)");
  ASSERT_TRUE(dom);
  auto* group = dom->GetElementById("g");
  auto* root = dom->Root()->AsContainer();
  RecordingCanvas canvas;
  SrSVGRenderContext ctx{};
  ctx.view_port = {0, 0, 200, 100};
  ctx.view_box = ctx.view_port;
  ASSERT_TRUE(dom->SetAttribute(group, "display", "none"));
  EXPECT_FALSE(root->RenderChildPathAt(&canvas, ctx, {0, 0}));
  ASSERT_TRUE(dom->RemoveAttribute(group, "display"));
  ASSERT_TRUE(dom->SetAttribute(root, "display", "none"));
  EXPECT_FALSE(root->RenderChildAt(&canvas, ctx, 0));
  EXPECT_FALSE(root->RenderChildPathAt(&canvas, ctx, {0, 0}));
  EXPECT_TRUE(canvas.draws.empty());
  ASSERT_TRUE(dom->RemoveAttribute(root, "display"));
  EXPECT_TRUE(root->RenderChildPathAt(&canvas, ctx, {0, 0}));
  EXPECT_EQ(1u, canvas.draws.size());
}

TEST(SVGDOMUpdates, ClipVisibilityFollowsGroupsAndUseInstances) {
  struct ClipFactory : TestPathFactory {
    int circles = 0;
    std::unique_ptr<canvas::Path> CreateCircle(float, float, float) override {
      ++circles;
      return CreateMutable();
    }
  };
  struct ClipCanvas : RecordingCanvas {
    ClipFactory factory;
    canvas::PathFactory* PathFactory() override { return &factory; }
  } canvas;
  auto dom = Parse(R"svg(<defs><circle id="source" r="2"/>
      <clipPath id="cp"><circle id="c" r="10"/>
        <g visibility="hidden"><circle r="4"/><circle visibility="visible" r="5"/></g>
        <use href="#source" visibility="hidden"/>
      </clipPath></defs><rect width="20" height="20" clip-path="url(#cp)"/>)svg");
  ASSERT_TRUE(dom);
  auto count = [&]() {
    canvas.factory.circles = 0;
    dom->Render(&canvas);
    return canvas.factory.circles;
  };
  EXPECT_EQ(2, count());
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("c"), "visibility", "hidden"));
  EXPECT_EQ(1, count());
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("source"), "visibility",
                                "visible"));
  EXPECT_EQ(2, count());
}

TEST(SVGDOMUpdates, RemovingPreserveAspectRatioRestoresMeet) {
  struct AspectCanvas : RecordingCanvas {
    std::vector<SrSVGScale> scales;
    void DrawImage(const char*, float, float, float, float,
                   const SrSVGPreserveAspectRatio& ratio, float) override {
      scales.push_back(ratio.scale);
    }
  } canvas;
  auto dom = Parse(R"svg(<marker id="m" markerUnits="userSpaceOnUse"
      markerWidth="20" markerHeight="10" viewBox="0 0 10 10">
      <path d="M0 0L3 0"/></marker>
      <path d="M10 10L20 10" marker-end="url(#m)"/>
      <image id="img" href="test.png" width="20" height="10"/>)svg");
  ASSERT_TRUE(dom);
  const auto nodes = {dom->Root(), dom->GetElementById("img"),
                      dom->GetElementById("m")};
  dom->Render(&canvas, {0, 0, 200, 200});
  for (auto* node : nodes)
    ASSERT_TRUE(dom->SetAttribute(node, "preserveAspectRatio", "none"));
  dom->Render(&canvas, {0, 0, 200, 200});
  for (auto* node : nodes)
    ASSERT_TRUE(dom->RemoveAttribute(node, "preserveAspectRatio"));
  dom->Render(&canvas, {0, 0, 200, 200});
  ASSERT_EQ(canvas.draws.size(), 6u);
  EXPECT_NE(canvas.draws[0].matrix[3], canvas.draws[2].matrix[3]);
  EXPECT_EQ(canvas.draws[0].matrix, canvas.draws[4].matrix);
  EXPECT_NE(canvas.draws[1].matrix[0], canvas.draws[3].matrix[0]);
  EXPECT_EQ(canvas.draws[1].matrix, canvas.draws[5].matrix);
  EXPECT_EQ(canvas.scales,
            (std::vector<SrSVGScale>{SR_SVG_SCALE_MEET, SR_SVG_SCALE_NONE,
                                     SR_SVG_SCALE_MEET}));
}

TEST(SVGDOMUpdates, FilterPrimitiveRemovalRestoresSubregionAndFloodStyle) {
  auto dom = Parse(R"(<filter id="f"><feFlood id="flood"/></filter>)");
  ASSERT_TRUE(dom);
  auto* filter = static_cast<element::SrSVGFilter*>(dom->GetElementById("f"));
  auto* flood =
      static_cast<element::SrSVGFeFlood*>(dom->GetElementById("flood"));
  ASSERT_TRUE(filter && flood);
  SrSVGRenderContext ctx{};
  ctx.view_box = {0, 0, 200, 100};
  ctx.view_port = ctx.view_box;
  canvas::SrFilterModel before, after;
  ASSERT_TRUE(filter->BuildFilterModel({0, 0, 100, 100}, true, ctx, &before));
  for (auto* name : {"x", "y", "width", "height"})
    ASSERT_TRUE(dom->SetAttribute(flood, name, "50"));
  ASSERT_TRUE(dom->SetAttribute(flood, "flood-color", "red"));
  ASSERT_TRUE(dom->SetAttribute(flood, "flood-opacity", "0.2"));
  for (auto* name :
       {"x", "y", "width", "height", "flood-color", "flood-opacity"})
    ASSERT_TRUE(dom->RemoveAttribute(flood, name));
  EXPECT_FALSE(flood->x() || flood->y() || flood->width() || flood->height());
  EXPECT_EQ(nullptr, flood->flood_color());
  ASSERT_TRUE(filter->BuildFilterModel({0, 0, 100, 100}, true, ctx, &after));
  ASSERT_EQ(1u, before.primitives.size());
  ASSERT_EQ(1u, after.primitives.size());
  EXPECT_FLOAT_EQ(before.primitives[0].subregion.width,
                  after.primitives[0].subregion.width);
  EXPECT_FLOAT_EQ(before.primitives[0].flood_opacity,
                  after.primitives[0].flood_opacity);
}

TEST(SVGDOMUpdates, FilterPrimitiveRemovalRestoresInputsAndOperators) {
  auto dom =
      Parse(R"(<filter><feColorMatrix id="matrix" type="saturate" values=".3"/>
      <feBlend id="blend" in="SourceGraphic" in2="SourceAlpha" mode="screen" result="mix"/>
      <feComposite id="op" operator="arithmetic" in2="mix" k1="2" k2="3" k3="4" k4="5"/></filter>)");
  ASSERT_TRUE(dom);
  auto* matrix =
      static_cast<element::SrSVGFeColorMatrix*>(dom->GetElementById("matrix"));
  auto* blend =
      static_cast<element::SrSVGFeBlend*>(dom->GetElementById("blend"));
  auto* op = static_cast<element::SrSVGFeComposite*>(dom->GetElementById("op"));
  ASSERT_TRUE(matrix && blend && op);
  for (auto* name : {"type", "values"})
    ASSERT_TRUE(dom->RemoveAttribute(matrix, name));
  EXPECT_EQ("matrix", matrix->type());
  EXPECT_TRUE(matrix->values().empty());
  for (auto* name : {"in", "in2", "result", "mode"})
    ASSERT_TRUE(dom->RemoveAttribute(blend, name));
  EXPECT_TRUE(blend->input().empty() && blend->input2().empty() &&
              blend->result().empty());
  EXPECT_EQ("normal", blend->mode());
  for (auto* name : {"in2", "operator", "k1", "k2", "k3", "k4"})
    ASSERT_TRUE(dom->RemoveAttribute(op, name));
  EXPECT_TRUE(op->input2().empty());
  EXPECT_EQ("over", op->composite_operator());
  for (float k : {op->k1(), op->k2(), op->k3(), op->k4()})
    EXPECT_FLOAT_EQ(0.f, k);
}

TEST(SVGDOMUpdates, RemovedGradientFocusFollowsCenter) {
  struct GradientCanvas : RecordingCanvas {
    float focus_x = -1, focus_y = -1;
    void UpdateRadialGradient(const char*, const float (&)[6], GradientSpread,
                              float, float, float, float fx, float fy,
                              const std::vector<SrStop>&,
                              SrSVGObjectBoundingBoxUnitType) override {
      focus_x = fx;
      focus_y = fy;
    }
  } canvas;
  auto dom = Parse(R"svg(<defs><radialGradient id="g" cx=".4" cy=".5"/></defs>
      <circle r="5" fill="url(#g)"/>)svg");
  ASSERT_TRUE(dom);
  auto* gradient = dom->GetElementById("g");
  ASSERT_TRUE(dom->SetAttribute(gradient, "fx", ".9"));
  ASSERT_TRUE(dom->SetAttribute(gradient, "fy", ".8"));
  dom->Render(&canvas);
  EXPECT_FLOAT_EQ(.9f, canvas.focus_x);
  EXPECT_FLOAT_EQ(.8f, canvas.focus_y);
  ASSERT_TRUE(dom->RemoveAttribute(gradient, "fx"));
  ASSERT_TRUE(dom->RemoveAttribute(gradient, "fy"));
  ASSERT_TRUE(dom->SetAttribute(gradient, "cx", ".3"));
  ASSERT_TRUE(dom->SetAttribute(gradient, "cy", ".6"));
  dom->Render(&canvas);
  EXPECT_FLOAT_EQ(.3f, canvas.focus_x);
  EXPECT_FLOAT_EQ(.6f, canvas.focus_y);
}

TEST(SVGDOMUpdates, MarkerInheritsSampledDefinitionColorAndOpacity) {
  auto dom = Parse(R"svg(<defs id="d" color="red" fill-opacity=".75">
      <set attributeName="fill-opacity" to=".25" dur="2s"/>
      <g><marker id="m" overflow="visible">
        <path d="M0 0L3 0" fill="currentColor"/>
      </marker></g></defs>
      <path d="M10 10L20 10" marker-end="url(#m)"/>)svg");
  ASSERT_TRUE(dom);
  auto* defs = dom->GetElementById("d");
  auto track = dom->CreateElement("set");
  auto* color = track.get();
  ASSERT_TRUE(dom->InsertBefore(defs, track));
  ASSERT_TRUE(dom->SetAttribute(color, "attributeName", "color"));
  ASSERT_TRUE(dom->SetAttribute(color, "to", "blue"));
  ASSERT_TRUE(dom->SetAttribute(color, "dur", "2s"));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_EQ(4u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[1].color);
  EXPECT_FLOAT_EQ(.25f, canvas.draws[1].opacity);
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[3].color);
  EXPECT_FLOAT_EQ(.75f, canvas.draws[3].opacity);
}

TEST(SVGDOMUpdates, AnimatedXlinkHrefIsFallbackForExplicitHref) {
  auto dom = Parse(R"(<defs><circle id="a" r="3"/><circle id="b" r="4"/></defs>
      <use id="u" href="#a" xlink:href="#a">
        <set attributeName="xlink:href" to="#b" dur="2s"/>
      </use>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("u"), "href"));
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_EQ("a", canvas.draws[0].id);
  EXPECT_EQ("b", canvas.draws[1].id);
  EXPECT_EQ("a", canvas.draws[2].id);
}

TEST(SVGDOMUpdates,
     ToOnlyAnimationStartsFromRemovedGeometryAndOpacityDefaults) {
  auto dom = Parse(R"(<circle id="dot" cx="20" opacity=".75" r="3">
      <animate attributeName="cx" to="100" dur="2s"/>
      <animate attributeName="opacity" to="0" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* dot = dom->GetElementById("dot");
  ASSERT_TRUE(dom->RemoveAttribute(dot, "cx"));
  ASSERT_TRUE(dom->RemoveAttribute(dot, "opacity"));
  struct CircleCanvas : RecordingCanvas {
    float cx = -1;
    void DrawCircle(const char* id, float x, float, float,
                    const SrSVGRenderState& state) override {
      cx = x;
      Record(id, state);
    }
  } canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(50, canvas.cx);
  EXPECT_FLOAT_EQ(.5f, canvas.draws.back().opacity);
  dom->Render(&canvas);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_FLOAT_EQ(0, canvas.cx);
  EXPECT_FLOAT_EQ(1, canvas.draws.back().opacity);
}

TEST(SVGDOMUpdates, ToOnlyHrefAnimationStartsFromXlinkFallback) {
  auto dom = Parse(R"(<defs><circle id="a" r="3"/><circle id="b" r="4"/></defs>
    <use id="u" href="#b" xlink:href="#a">
      <animate attributeName="href" to="#b" dur="2s" calcMode="discrete"/>
    </use>)");
  ASSERT_TRUE(dom);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("u"), "href"));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, .25);
  dom->RenderAtTime(&canvas, 1.75);
  dom->Render(&canvas);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_EQ("a", canvas.draws[0].id);
  EXPECT_EQ("b", canvas.draws[1].id);
  EXPECT_EQ("a", canvas.draws[2].id);
}

TEST(SVGDOMUpdates, OnlyMissingAnimationReferencesSelectTheParent) {
  auto dom = Parse(R"(<g fill="red"><circle id="a" r="2"/><circle id="b" r="3"/>
    <set id="s" href="" xlink:href="#a" attributeName="fill" to="blue" dur="2s"/>
    </g>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("s");
  auto sample = [&](uint32_t first, uint32_t second) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    ASSERT_EQ(2u, canvas.draws.size());
    EXPECT_EQ(first, canvas.draws[0].color);
    EXPECT_EQ(second, canvas.draws[1].color);
  };
  const auto red = NSVG_RGB(255, 0, 0);
  const auto blue = NSVG_RGB(0, 0, 255);
  EXPECT_FALSE(dom->HasAnimations());
  sample(red, red);
  ASSERT_TRUE(dom->RemoveAttribute(track, "href"));
  sample(blue, red);
  ASSERT_TRUE(dom->SetAttribute(track, "href", "#b"));
  sample(red, blue);
  ASSERT_TRUE(dom->SetAttribute(track, "href", ""));
  sample(red, red);
  ASSERT_TRUE(dom->SetAttribute(track, "xlink:href", ""));
  ASSERT_TRUE(dom->RemoveAttribute(track, "href"));
  sample(red, red);
  ASSERT_TRUE(dom->RemoveAttribute(track, "xlink:href"));
  sample(blue, blue);
}

TEST(SVGDOMUpdates, IndefiniteMaxReleasesPreviousTimeLimit) {
  auto dom = Parse(R"(<circle r="3">
    <animate id="a" attributeName="cx" values="0;100" dur="5s" max="1s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("a");
  EXPECT_DOUBLE_EQ(1, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(track, "max", "indefinite"));
  EXPECT_DOUBLE_EQ(5, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 2.5);
  EXPECT_FLOAT_EQ(50, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(track, "max", "3s"));
  EXPECT_FALSE(dom->SetAttribute(track, "max", "invalid"));
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, RemovedGeometryInterpolatesFromZeroInTargetUnits) {
  auto dom = Parse(R"(<circle id="c" cx="20%" cy="20px" r="2">
    <animate attributeName="cx" to="100%" dur="2s"/>
    <animate attributeName="cy" to="100px" dur="2s"/>
  </circle>)");
  ASSERT_TRUE(dom);
  auto* circle = dom->GetElementById("c");
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(120, canvas.cx);
  EXPECT_FLOAT_EQ(60, canvas.cy);
  ASSERT_TRUE(dom->RemoveAttribute(circle, "cx"));
  ASSERT_TRUE(dom->RemoveAttribute(circle, "cy"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(100, canvas.cx);
  EXPECT_FLOAT_EQ(50, canvas.cy);
  dom->Render(&canvas);
  EXPECT_FLOAT_EQ(0, canvas.cx);
  EXPECT_FLOAT_EQ(0, canvas.cy);
}

TEST(SVGDOMUpdates, RemovedRectRadiusStartsAtOtherRadius) {
  struct RadiusCanvas : RecordingCanvas {
    std::vector<float> radii;
    void DrawRect(const char* id, float, float, float rx, float ry, float,
                  float, const SrSVGRenderState&) override {
      radii.push_back(std::strcmp(id, "x") == 0 ? rx : ry);
    }
  } canvas;
  auto dom = Parse(R"(<rect id="x" width="100" height="100" rx="4" ry="10">
    <animate attributeName="rx" to="30" dur="2s"/></rect>
    <rect id="y" width="100" height="100" rx="12" ry="4">
    <animate attributeName="ry" to="30" dur="2s"/></rect>)");
  ASSERT_TRUE(dom);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("x"), "rx"));
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("y"), "ry"));
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  EXPECT_EQ((std::vector<float>{10, 12, 20, 21, 10, 12}), canvas.radii);
}

TEST(SVGDOMUpdates, ToAnimationsFollowInheritedOpacityAndVisibility) {
  auto dom = Parse(R"(<g id="p" fill-opacity=".6" stroke-opacity=".8"
      visibility="hidden"><g><circle id="c" r="3" stroke="red"
      fill-opacity=".9" stroke-opacity=".9" visibility="visible">
    <animate attributeName="fill-opacity" to=".2" dur="2s"/>
    <animate attributeName="stroke-opacity" to="40%" dur="2s"/>
    <animate attributeName="visibility" calcMode="discrete" to="visible" dur="2s"/>
    </circle></g></g>)");
  ASSERT_TRUE(dom);
  for (auto* name : {"fill-opacity", "stroke-opacity", "visibility"})
    ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("c"), name));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, .25);
  EXPECT_TRUE(canvas.draws.empty());
  dom->RenderAtTime(&canvas, 1.5);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(.3f, canvas.draws.back().opacity);
  EXPECT_FLOAT_EQ(.5f, canvas.draws.back().stroke_opacity);
  auto* parent = dom->GetElementById("p");
  ASSERT_TRUE(dom->SetAttribute(parent, "visibility", "visible"));
  ASSERT_TRUE(dom->SetAttribute(parent, "fill-opacity", ".4"));
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_FLOAT_EQ(.3f, canvas.draws[1].opacity);
  EXPECT_FLOAT_EQ(.4f, canvas.draws[2].opacity);
}

TEST(SVGDOMUpdates, ToPaintAndWidthFollowOnlyMissingDeclarations) {
  auto dom =
      Parse(R"(<g id="a" fill="#c80000" stroke="#00c800" stroke-width="10">
    <g><circle id="c" r="4" fill="blue" stroke="blue" stroke-width="6">
      <animate attributeName="fill" to="black" dur="2s"/>
      <animate attributeName="stroke" to="black" dur="2s"/>
      <animate attributeName="stroke-width" to="30px" dur="2s"/>
    </circle></g></g>
    <g id="b" fill="#0000c8" stroke="#c80000" stroke-width="4px"/>)");
  ASSERT_TRUE(dom);
  auto* c = dom->GetElementById("c");
  auto check = [&](double seconds, uint32_t fill, uint32_t stroke,
                   float width) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, seconds);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_EQ(fill, canvas.draws.front().color);
    EXPECT_EQ(stroke, canvas.draws.front().stroke_color);
    EXPECT_FLOAT_EQ(width, canvas.draws.front().stroke_width);
  };
  check(1, NSVG_RGB(0, 0, 128), NSVG_RGB(0, 0, 128), 18);
  for (auto* attr : {"fill", "stroke", "stroke-width"})
    ASSERT_TRUE(dom->RemoveAttribute(c, attr));
  check(1, NSVG_RGB(100, 0, 0), NSVG_RGB(0, 100, 0), 20);
  check(3, NSVG_RGB(200, 0, 0), NSVG_RGB(0, 200, 0), 10);
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("a"), "stroke-width", "14"));
  check(1, NSVG_RGB(100, 0, 0), NSVG_RGB(0, 100, 0), 22);
  ASSERT_TRUE(dom->MoveBefore(dom->GetElementById("b"), c));
  check(1, NSVG_RGB(0, 0, 100), NSVG_RGB(100, 0, 0), 17);
  check(3, NSVG_RGB(0, 0, 200), NSVG_RGB(200, 0, 0), 4);
}

TEST(SVGDOMUpdates, ChildToAnimationReadsSampledParentIndependentOfTrackOrder) {
  auto dom = Parse(
      R"(<animate href="#c" attributeName="stroke-width" to="30" dur="2s"/>
    <g id="p" stroke-width="4">
      <circle id="c" r="4" stroke="red"/>
      <animate attributeName="stroke-width" to="16" dur="2s"/>
    </g><g id="other" stroke-width="2"><g id="inner">
      <animate attributeName="stroke-width" to="10" dur="2s"/>
    </g></g>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_FLOAT_EQ(20, canvas.draws[0].stroke_width);
  EXPECT_FLOAT_EQ(4, canvas.draws[1].stroke_width);
  ASSERT_TRUE(
      dom->MoveBefore(dom->GetElementById("inner"), dom->GetElementById("c")));
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_EQ(4u, canvas.draws.size());
  EXPECT_FLOAT_EQ(18, canvas.draws[2].stroke_width);
  EXPECT_FLOAT_EQ(2, canvas.draws[3].stroke_width);
}

TEST(SVGDOMUpdates, ComputedColorWinsUntilHostClearsIt) {
  auto dom = Parse(R"(<g id="g" color="#c80000">
    <circle id="c" r="4" fill="currentColor">
      <animate attributeName="color" to="black" dur="2s"/>
    </circle>
    <circle id="d" r="4" fill="currentColor">
      <animate attributeName="fill" to="black" dur="2s"/>
    </circle></g>)");
  ASSERT_TRUE(dom);
  auto* parent = dom->GetElementById("g");
  auto nodes = {dom->GetElementById("c"), dom->GetElementById("d")};
  auto check = [&](uint32_t half, uint32_t original) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    dom->Render(&canvas);
    ASSERT_EQ(4u, canvas.draws.size());
    for (size_t i = 0; i < 2; ++i) {
      EXPECT_EQ(half, canvas.draws[i].color);
      EXPECT_EQ(original, canvas.draws[i + 2].color);
    }
  };
  for (auto* node : nodes)
    dom->SetComputedColor(node, NSVG_RGB(0, 200, 0));
  dom->SetComputedColor(parent, NSVG_RGB(0, 0, 200));
  check(NSVG_RGB(0, 100, 0), NSVG_RGB(0, 200, 0));
  for (auto* node : nodes)
    dom->SetComputedColor(node, std::nullopt);
  check(NSVG_RGB(0, 0, 100), NSVG_RGB(0, 0, 200));
  dom->SetComputedColor(parent, std::nullopt);
  dom->SetDefaultColor(NSVG_RGB(100, 200, 40));
  check(NSVG_RGB(50, 100, 20), NSVG_RGB(100, 200, 40));
  dom->ResetDefaultColor();
  check(NSVG_RGB(0, 0, 0), NSVG_RGB(0, 0, 0));
}

TEST(SVGDOMUpdates, RemovedStrokeAndFillUseInitialValuesBetweenFrames) {
  auto dom = Parse(R"(<circle id="c" r="4" fill="blue" stroke="red"
      stroke-width="6" stroke-miterlimit="10" stroke-dashoffset="30"
      stroke-linecap="square" stroke-linejoin="bevel">
    <animate attributeName="fill" to="#c80000" dur="2s"/>
    <animate attributeName="stroke-width" to="9" dur="2s"/>
    <animate attributeName="stroke-miterlimit" to="8" dur="2s"/>
    <animate attributeName="stroke-dashoffset" to="10" dur="2s"/>
    <animate attributeName="stroke-linecap" calcMode="discrete" to="round" dur="2s"/>
    <animate attributeName="stroke-linejoin" calcMode="discrete" to="round" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  for (auto* attr : {"fill", "stroke-width", "stroke-miterlimit",
                     "stroke-dashoffset", "stroke-linecap", "stroke-linejoin"})
    ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("c"), attr));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, .25);
  dom->RenderAtTime(&canvas, 1);
  dom->RenderAtTime(&canvas, 1.5);
  dom->Render(&canvas);
  ASSERT_EQ(4u, canvas.draws.size());
  EXPECT_EQ(SR_SVG_STROKE_CAP_BUTT, canvas.draws[0].stroke_cap);
  EXPECT_EQ(SR_SVG_STROKE_JOIN_MITER, canvas.draws[0].stroke_join);
  EXPECT_EQ(NSVG_RGB(100, 0, 0), canvas.draws[1].color);
  EXPECT_FLOAT_EQ(5, canvas.draws[1].stroke_width);
  EXPECT_FLOAT_EQ(6, canvas.draws[1].stroke_miter_limit);
  EXPECT_FLOAT_EQ(5, canvas.draws[1].stroke_dash_offset);
  EXPECT_EQ(SR_SVG_STROKE_CAP_ROUND, canvas.draws[2].stroke_cap);
  EXPECT_EQ(SR_SVG_STROKE_JOIN_ROUND, canvas.draws[2].stroke_join);
  EXPECT_EQ(NSVG_RGB(0, 0, 0), canvas.draws[3].color);
  EXPECT_FLOAT_EQ(1, canvas.draws[3].stroke_width);
  EXPECT_FLOAT_EQ(4, canvas.draws[3].stroke_miter_limit);
  EXPECT_FLOAT_EQ(0, canvas.draws[3].stroke_dash_offset);
  EXPECT_EQ(SR_SVG_STROKE_CAP_BUTT, canvas.draws[3].stroke_cap);
  EXPECT_EQ(SR_SVG_STROKE_JOIN_MITER, canvas.draws[3].stroke_join);
}

TEST(SVGDOMUpdates, GradientFocusAndStopsShareRemovalAndAnimationDefaults) {
  auto dom = Parse(R"svg(<defs><radialGradient id="g" cx=".4" fx=".9">
    <animate attributeName="fx" to=".8" dur="2s"/>
    <animate attributeName="fy" to=".9" dur="2s"/>
    <stop id="s" offset=".2" stop-opacity=".6" stop-color="blue">
      <animate attributeName="offset" to="80%" dur="2s"/>
      <animate attributeName="stop-opacity" to="20%" dur="2s"/>
      <animate attributeName="stop-color" to="#c80000" dur="2s"/>
    </stop></radialGradient></defs><circle r="3" fill="url(#g)"/>)svg");
  ASSERT_TRUE(dom);
  auto* g = dom->GetElementById("g");
  ASSERT_TRUE(dom->RemoveAttribute(g, "fx"));
  for (auto* attr : {"offset", "stop-opacity", "stop-color"})
    ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("s"), attr));
  struct GradientCanvas : RecordingCanvas {
    float x = -1, y = -1;
    SrStop stop{};
    void UpdateRadialGradient(const char*, const float (&)[6], GradientSpread,
                              float, float, float, float fx, float fy,
                              const std::vector<SrStop>& stops,
                              SrSVGObjectBoundingBoxUnitType) override {
      x = fx;
      y = fy;
      ASSERT_EQ(1u, stops.size());
      stop = stops.front();
    }
  } canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(.6f, canvas.x);
  EXPECT_FLOAT_EQ(.7f, canvas.y);
  EXPECT_FLOAT_EQ(.4f, canvas.stop.offset.value);
  EXPECT_FLOAT_EQ(.6f, canvas.stop.stopOpacity.value);
  EXPECT_EQ(NSVG_RGB(100, 0, 0), canvas.stop.stopColor.color);
  ASSERT_TRUE(dom->SetAttribute(g, "cx", ".2"));
  dom->Render(&canvas);
  EXPECT_FLOAT_EQ(.2f, canvas.x);
  EXPECT_FLOAT_EQ(.5f, canvas.y);
  EXPECT_FLOAT_EQ(0, canvas.stop.offset.value);
  EXPECT_FLOAT_EQ(1, canvas.stop.stopOpacity.value);
  EXPECT_EQ(NSVG_RGB(0, 0, 0), canvas.stop.stopColor.color);
}

TEST(SVGDOMUpdates, ToAnimationsRespectFilterPrimitiveDefaults) {
  auto dom = Parse(R"(<filter><feFlood id="f" flood-opacity=".8">
    <animate attributeName="flood-opacity" to="20%" dur="2s"/>
    <animate attributeName="flood-color" to="#00c800" dur="2s"/></feFlood>
    <feComposite id="op" operator="arithmetic" k2=".4">
    <animate attributeName="k2" to=".8" dur="2s"/></feComposite></filter>)");
  ASSERT_TRUE(dom);
  auto* flood = static_cast<element::SrSVGFeFlood*>(dom->GetElementById("f"));
  auto* op = static_cast<element::SrSVGFeComposite*>(dom->GetElementById("op"));
  ASSERT_TRUE(dom->RemoveAttribute(flood, "flood-opacity"));
  ASSERT_TRUE(dom->RemoveAttribute(op, "k2"));
  flood->ApplyAnimations(1, nullptr);
  op->ApplyAnimations(1, nullptr);
  EXPECT_FLOAT_EQ(.6f, flood->flood_opacity());
  ASSERT_TRUE(flood->flood_color());
  EXPECT_EQ(NSVG_RGB(0, 100, 0), flood->flood_color()->content.color.color);
  EXPECT_FLOAT_EQ(.4f, op->k2());
  flood->RestoreAnimatedAttributes();
  op->RestoreAnimatedAttributes();
  EXPECT_FLOAT_EQ(1, flood->flood_opacity());
  EXPECT_EQ(nullptr, flood->flood_color());
  EXPECT_FLOAT_EQ(0, op->k2());
}

TEST(SVGDOMUpdates, PatternAnimationFollowsReferenceAfterRemoval) {
  auto dom = Parse(R"(<defs><pattern id="base" width="60%"/>
    <pattern id="p" href="#base" width="40%">
      <animate attributeName="width" to="100%" dur="2s"/>
    </pattern></defs>)");
  ASSERT_TRUE(dom);
  auto* p = static_cast<element::SrSVGPattern*>(dom->GetElementById("p"));
  auto* base = dom->GetElementById("base");
  element::IDMapper ids{{"p", p}, {"base", base}};
  ASSERT_TRUE(dom->RemoveAttribute(p, "width"));
  p->ApplyAnimations(1, &ids);
  ASSERT_TRUE(p->width());
  EXPECT_FLOAT_EQ(80, p->width()->value);
  p->RestoreAnimatedAttributes();
  EXPECT_FALSE(p->width());
  ASSERT_TRUE(dom->SetAttribute(base, "width", "20%"));
  p->ApplyAnimations(1, &ids);
  ASSERT_TRUE(p->width());
  EXPECT_FLOAT_EQ(60, p->width()->value);
  p->RestoreAnimatedAttributes();
  EXPECT_FALSE(p->width());
}

TEST(SVGDOMUpdates, MarkerViewportUsesInitialDimensionsDuringAnimation) {
  auto dom = Parse(R"svg(<marker id="m" markerWidth="10" markerHeight="10">
    <animate attributeName="markerWidth" to="7" dur="2s"/>
    <animate attributeName="markerHeight" to="9" dur="2s"/>
    <path d="M0 0L3 0"/></marker>
    <path d="M10 10L20 10" marker-end="url(#m)"/>)svg");
  ASSERT_TRUE(dom);
  for (auto* attr : {"markerWidth", "markerHeight"})
    ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("m"), attr));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_EQ(2u, canvas.clips.size());
  EXPECT_FLOAT_EQ(5, canvas.clips[0].width);
  EXPECT_FLOAT_EQ(6, canvas.clips[0].height);
  EXPECT_FLOAT_EQ(3, canvas.clips[1].width);
  EXPECT_FLOAT_EQ(3, canvas.clips[1].height);
}

TEST(SVGDOMUpdates, InvalidStopUpdatesPreserveBaseAfterSampling) {
  auto dom = Parse(R"(<defs><linearGradient><stop id="s" offset=".2"
      stop-opacity=".7"><set attributeName="offset" to=".8" dur="1s"/>
      <set attributeName="stop-opacity" to=".3" dur="1s"/>
    </stop></linearGradient></defs>)");
  ASSERT_TRUE(dom);
  auto* stop = static_cast<element::SrSVGStop*>(dom->GetElementById("s"));
  ASSERT_TRUE(stop);
  for (auto* invalid : {"bad", "2px"}) {
    EXPECT_FALSE(dom->SetAttribute(stop, "offset", invalid));
    EXPECT_FALSE(dom->SetAttribute(stop, "stop-opacity", invalid));
  }
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, .25);
  EXPECT_FLOAT_EQ(.2f, stop->stop_.offset.value);
  EXPECT_FLOAT_EQ(.7f, stop->stop_.stopOpacity.value);
}

TEST(SVGDOMUpdates, InvalidPointsPreserveShapesUntilExplicitlyCleared) {
  auto dom = Parse(R"(<polygon id="p" points="0,0 10,0 5,10"/>
    <polyline id="l" points="0,0 10,0 5,10"/>)");
  ASSERT_TRUE(dom);
  for (auto* id : {"p", "l"})
    EXPECT_FALSE(dom->SetAttribute(dom->GetElementById(id), "points", "oops"));
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(2u, canvas.draws.size());
  for (auto* id : {"p", "l"})
    ASSERT_TRUE(dom->SetAttribute(dom->GetElementById(id), "points", ""));
  canvas.draws.clear();
  dom->Render(&canvas);
  EXPECT_TRUE(canvas.draws.empty());
}

TEST(SVGDOMUpdates, InvalidDurationPreservesTimingAndSampling) {
  auto dom = Parse(R"(<circle r="3"><animate id="a" attributeName="cx"
    values="0;100" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("a");
  for (auto* invalid : {"bogus", "-1s", "3s;4s"})
    EXPECT_FALSE(dom->SetAttribute(track, "dur", invalid));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(50, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(track, "dur", "indefinite"));
  EXPECT_FALSE(dom->SetAttribute(track, "dur", "bad"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  ASSERT_TRUE(dom->SetAttribute(track, "dur", "500ms"));
  EXPECT_DOUBLE_EQ(.5, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, ReusedCanvasNeverReceivesStalePaintServerKeys) {
  auto dom = Parse(R"svg(<defs><linearGradient id="g">
    <stop stop-color="red"/><stop offset="1" stop-color="blue"/>
    </linearGradient></defs><g fill="url(#g)">
    <rect width="10" height="10" stroke="url(#g)"/></g>)svg");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  auto expect_paints = [&](SrSVGPaintType type) {
    canvas.draws.clear();
    dom->Render(&canvas);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_EQ(type, canvas.draws[0].fill_type);
    EXPECT_EQ(type, canvas.draws[0].stroke_type);
  };
  auto* gradient = dom->GetElementById("g");
  expect_paints(SERVAL_PAINT_IRI);
  ASSERT_TRUE(dom->SetAttribute(gradient, "id", "renamed"));
  expect_paints(SERVAL_PAINT_NONE);
  auto other = dom->CreateElement("g", "g");
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), other));
  expect_paints(SERVAL_PAINT_NONE);
  ASSERT_TRUE(dom->RemoveChild(dom->GetElementById("g")));
  ASSERT_TRUE(dom->SetAttribute(gradient, "id", "g"));
  expect_paints(SERVAL_PAINT_IRI);
  ASSERT_TRUE(dom->RemoveChild(gradient));
  expect_paints(SERVAL_PAINT_NONE);
}

TEST(SVGDOMUpdates, UseAnimationsSampleEachInstanceAndRestoreDefinition) {
  auto dom = Parse(R"svg(
    <defs><g id="symbol"><circle id="dot" r="3" fill="currentColor" stroke="red">
      <animate attributeName="fill" to="black" dur="2s"/>
      <animate attributeName="stroke-width" to="30" dur="2s"/>
    </circle></g><use id="nested" href="#symbol"/></defs>
    <use id="a" href="#nested" stroke-width="10"/>
    <use id="b" href="#symbol" stroke-width="20"/>)svg");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto* b = dom->GetElementById("b");
  ASSERT_TRUE(dom->SetAttribute(a, "stroke-width", "14"));
  dom->SetComputedColor(a, NSVG_RGB(200, 0, 0));
  dom->SetComputedColor(b, NSVG_RGB(0, 0, 200));
  auto check = [&](double time, float first, float second, uint32_t red,
                   uint32_t blue) {
    RecordingCanvas canvas;
    if (time < 0)
      dom->Render(&canvas);
    else
      dom->RenderAtTime(&canvas, time);
    ASSERT_EQ(2u, canvas.draws.size());
    EXPECT_FLOAT_EQ(first, canvas.draws[0].stroke_width);
    EXPECT_FLOAT_EQ(second, canvas.draws[1].stroke_width);
    EXPECT_EQ(red, canvas.draws[0].color);
    EXPECT_EQ(blue, canvas.draws[1].color);
  };
  check(0, 14, 20, NSVG_RGB(200, 0, 0), NSVG_RGB(0, 0, 200));
  check(1, 22, 25, NSVG_RGB(100, 0, 0), NSVG_RGB(0, 0, 100));
  auto* dot = dom->GetElementById("dot");
  dom->SetComputedColor(dot, NSVG_RGB(0, 200, 0));
  check(1, 22, 25, NSVG_RGB(0, 100, 0), NSVG_RGB(0, 100, 0));
  dom->SetComputedColor(dot, std::nullopt);
  check(-1, 14, 20, NSVG_RGB(200, 0, 0), NSVG_RGB(0, 0, 200));
}

TEST(SVGDOMUpdates, DirectAndReferencedPaintTracksRemainIndependent) {
  auto dom = Parse(R"svg(
    <use href="#c" stroke="red" fill-opacity=".2" stroke-opacity=".4"/>
    <circle id="c" r="5">
      <animate attributeName="stroke" to="black" dur="2s"/>
      <animate attributeName="fill-opacity" to="0" dur="2s"/>
      <animate attributeName="stroke-opacity" to="0" dur="2s"/>
    </circle>
    <use href="#c" stroke="blue" fill-opacity=".8" stroke-opacity=".6"/>)svg");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(128, 0, 0), canvas.draws[0].stroke_color);
  EXPECT_FLOAT_EQ(.1f, canvas.draws[0].opacity);
  EXPECT_FLOAT_EQ(.2f, canvas.draws[0].stroke_opacity);
  EXPECT_FLOAT_EQ(.5f, canvas.draws[1].opacity);
  EXPECT_EQ(NSVG_RGB(0, 0, 128), canvas.draws[2].stroke_color);
  EXPECT_FLOAT_EQ(.4f, canvas.draws[2].opacity);
  EXPECT_FLOAT_EQ(.3f, canvas.draws[2].stroke_opacity);
}

TEST(SVGDOMUpdates, ReferencedTextSamplesEachSpanWithItsInstanceColor) {
  auto dom =
      Parse(R"(<defs><text id="label"><tspan fill="currentColor">X<animate
      attributeName="fill" to="black" dur="2s"/></tspan></text></defs>
    <use id="a" href="#label"/><use id="b" href="#label"/>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  dom->SetComputedColor(a, NSVG_RGB(200, 0, 0));
  dom->SetComputedColor(dom->GetElementById("b"), NSVG_RGB(0, 0, 200));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->SetComputedColor(a, NSVG_RGB(0, 200, 0));
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  EXPECT_EQ((std::vector<uint32_t>{NSVG_RGB(100, 0, 0), NSVG_RGB(0, 0, 100),
                                   NSVG_RGB(0, 100, 0), NSVG_RGB(0, 0, 100),
                                   NSVG_RGB(0, 200, 0), NSVG_RGB(0, 0, 200)}),
            canvas.text_colors);
}

TEST(SVGDOMUpdates, ChainedMorphUsesSampledPathAndUpdatedEndpoint) {
  auto dom = Parse(R"(<path id="p" d="M0 0L10 0">
    <animate attributeName="d" from="M0 0L10 0" to="M0 0L50 0" dur="2s"/>
    </path>)");
  ASSERT_TRUE(dom);
  struct Paths : RecordingCanvas {
    std::vector<float> ends;
    void DrawPath(const char*, uint8_t*, uint32_t, float* args, uint32_t count,
                  const SrSVGRenderState&) override {
      ASSERT_EQ(4u, count);
      ends.push_back(args[2]);
    }
  } canvas;
  dom->RenderAtTime(&canvas, 1);
  auto track = dom->CreateElement("animate");
  auto* morph = track.get();
  ASSERT_TRUE(dom->InsertBefore(dom->GetElementById("p"), track));
  ASSERT_TRUE(dom->SetAttribute(morph, "attributeName", "d"));
  ASSERT_TRUE(dom->SetAttribute(morph, "to", "M0 0L90 0"));
  ASSERT_TRUE(dom->SetAttribute(morph, "dur", "2s"));
  dom->RenderAtTime(&canvas, 0);
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->SetAttribute(morph, "to", "M0 0L70 0"));
  dom->RenderAtTime(&canvas, .5);
  dom->Render(&canvas);
  EXPECT_EQ((std::vector<float>{30, 10, 60, 32.5f, 10}), canvas.ends);
}

TEST(SVGDOMUpdates, PartialDrawAppliesEditedAncestorOpacity) {
  auto dom = Parse(R"(<g id="g"><circle r="4"/></g>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  SrSVGRenderContext ctx{};
  ctx.view_port = ctx.view_box = {0, 0, 200, 100};
  auto* root = dom->Root()->AsContainer();
  auto* group = dom->GetElementById("g");
  ASSERT_TRUE(dom->SetAttribute(group, "opacity", "0"));
  EXPECT_FALSE(root->RenderChildPathAt(&canvas, ctx, {0, 0}));
  ASSERT_TRUE(dom->RemoveAttribute(group, "opacity"));
  ASSERT_TRUE(dom->SetAttribute(root, "opacity", "0"));
  EXPECT_FALSE(root->RenderChildAt(&canvas, ctx, 0));
  EXPECT_TRUE(canvas.draws.empty());
  ASSERT_TRUE(dom->SetAttribute(root, "opacity", ".5"));
  ASSERT_TRUE(dom->SetAttribute(group, "opacity", ".2"));
  EXPECT_TRUE(root->RenderChildPathAt(&canvas, ctx, {0, 0}));
  EXPECT_EQ((std::vector<float>{.5, .2f}), canvas.opacity_layers);
  EXPECT_TRUE(canvas.stack.empty());
  ASSERT_TRUE(dom->RemoveAttribute(root, "opacity"));
  ASSERT_TRUE(dom->RemoveAttribute(group, "opacity"));
  EXPECT_TRUE(root->RenderChildAt(&canvas, ctx, 0));
  EXPECT_EQ(2u, canvas.opacity_layers.size());
  EXPECT_EQ(2u, canvas.draws.size());
}

TEST(SVGDOMUpdates, ReferencedPatternPrecedesConsumerAfterMoveAndRetarget) {
  auto dom = Parse(R"svg(<defs id="defs">
    <pattern id="base" width="20%" height="20%">
      <animate attributeName="width" to="60%" dur="2s"/>
      <rect width="3" height="4"/></pattern>
    <pattern id="link" href="#base"/>
    <pattern id="p" href="#link">
      <animate attributeName="width" to="100%" dur="2s"/></pattern>
    </defs><circle r="3" fill="url(#p)"/>)svg");
  ASSERT_TRUE(dom);
  struct Capture : RecordingCanvas {
    element::SrSVGPattern* pattern;
    std::vector<float> widths;
    void DrawCircle(const char*, float, float, float,
                    const SrSVGRenderState&) override {
      ASSERT_TRUE(pattern->width());
      widths.push_back(pattern->width()->value);
    }
  } canvas;
  auto* p = static_cast<element::SrSVGPattern*>(dom->GetElementById("p"));
  canvas.pattern = p;
  auto* base = dom->GetElementById("base");
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->MoveBefore(dom->GetElementById("defs"), p, base));
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->SetAttribute(p, "href", "#base"));
  ASSERT_TRUE(dom->SetAttribute(base, "width", "40%"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_EQ((std::vector<float>{70, 70, 75}), canvas.widths);
  EXPECT_FALSE(p->width());
  ASSERT_TRUE(dom->SetAttribute(base, "href", "#p"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FALSE(p->width());
}

TEST(SVGDOMUpdates, CurrentColorIgnoresOrderOfDifferentProperties) {
  auto dom = Parse(R"(<circle id="c" color="red" fill="currentColor" r="4">
    <set id="blue" attributeName="color" to="blue" dur="2s"/>
    <animate id="paint" attributeName="fill" to="black" dur="2s"/>
    <set id="green" attributeName="color" to="#00c800" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  auto* circle = dom->GetElementById("c");
  auto* blue = dom->GetElementById("blue");
  auto* green = dom->GetElementById("green");
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->MoveBefore(circle, dom->GetElementById("paint"), blue));
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->MoveBefore(circle, green, blue));
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_EQ(4u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(0, 100, 0), canvas.draws[0].color);
  EXPECT_EQ(canvas.draws[0].color, canvas.draws[1].color);
  EXPECT_EQ(NSVG_RGB(0, 0, 128), canvas.draws[2].color);
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[3].color);
}

TEST(SVGDOMUpdates, RemovedPercentRadiusUsesResolvedOppositeAxis) {
  struct Capture : RecordingCanvas {
    std::vector<float> radii;
    void DrawRect(const char*, float, float, float rx, float, float, float,
                  const SrSVGRenderState&) override {
      radii.push_back(rx);
    }
  } canvas;
  auto dom = Parse(R"(<rect id="r" width="180" height="90" rx="3" ry="20%">
    <animate attributeName="rx" to="30%" dur="2s"/></rect>)");
  ASSERT_TRUE(dom);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("r"), "rx"));
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, 0);
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  EXPECT_EQ((std::vector<float>{20, 20, 40, 20}), canvas.radii);
}

TEST(SVGDOMUpdates, InheritedFontSizeIsResolvedOnceBeforeSampling) {
  auto dom = Parse(R"(<text id="t" font-size="200%">
    <tspan id="s" font-size="100%">hello<animate attributeName="font-size"
      to="150%" dur="2s"/></tspan></text>)");
  ASSERT_TRUE(dom);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("s"), "font-size"));
  RecordingCanvas canvas;
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, 0);
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("t"), "font-size", "20"));
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  EXPECT_EQ((std::vector<float>{28, 28, 35, 25, 20}), canvas.font_sizes);
}

TEST(SVGDOMUpdates, FilterAnimationUsesInputRegionInPrimitiveUnits) {
  auto dom = Parse(R"(<filter id="f" filterUnits="userSpaceOnUse"
      x="10" y="20" width="100" height="100">
    <feFlood id="flood" width="70" result="paint">
      <animate attributeName="width" to="60" dur="2s"/></feFlood>
    <feOffset id="off" in="paint">
      <animate attributeName="width" to="40" dur="2s"/></feOffset>
    </filter>)");
  ASSERT_TRUE(dom);
  auto* filter = static_cast<element::SrSVGFilter*>(dom->GetElementById("f"));
  auto* flood = dom->GetElementById("flood");
  auto* offset = dom->GetElementById("off");
  EXPECT_FALSE(dom->SetAttribute(filter, "x", "bad"));
  EXPECT_FALSE(dom->SetAttribute(filter, "y", "bad"));
  ASSERT_TRUE(dom->RemoveAttribute(flood, "width"));
  SrSVGRenderContext ctx{};
  ctx.view_port = ctx.view_box = {0, 0, 200, 100};
  auto check = [&](float first, float second) {
    canvas::SrFilterModel model;
    ASSERT_TRUE(
        filter->BuildFilterModel({10, 20, 100, 100}, true, ctx, &model));
    ASSERT_EQ(2u, model.primitives.size());
    EXPECT_FLOAT_EQ(first, model.primitives[0].subregion.width);
    EXPECT_FLOAT_EQ(second, model.primitives[1].subregion.width);
  };
  check(100, 100);
  for (double seconds : {0., 1.}) {
    flood->ApplyAnimations(seconds, nullptr);
    offset->ApplyAnimations(seconds, nullptr);
    check(seconds ? 80 : 100, seconds ? 60 : 100);
    offset->RestoreAnimatedAttributes();
    flood->RestoreAnimatedAttributes();
  }
  ASSERT_TRUE(dom->SetAttribute(filter, "primitiveUnits", "objectBoundingBox"));
  ASSERT_TRUE(dom->SetAttribute(dom->FirstChild(flood), "to", "50%"));
  flood->ApplyAnimations(1, nullptr);
  check(75, 75);
  flood->RestoreAnimatedAttributes();
  check(100, 100);
}

TEST(SVGDOMUpdates, RemovedGradientCoordinatesInterpolateToPercent) {
  struct Gradients : RecordingCanvas {
    std::vector<float> xs, radii;
    void UpdateLinearGradient(const char*, const float (&)[6], GradientSpread,
                              float, float x2, float, float,
                              const std::vector<SrStop>&,
                              SrSVGObjectBoundingBoxUnitType) override {
      xs.push_back(x2);
    }
    void UpdateRadialGradient(const char*, const float (&)[6], GradientSpread,
                              float, float, float r, float, float,
                              const std::vector<SrStop>&,
                              SrSVGObjectBoundingBoxUnitType) override {
      radii.push_back(r);
    }
  } canvas;
  auto dom = Parse(R"svg(<defs>
    <linearGradient id="l" x2="20%">
      <animate attributeName="x2" to="0%" dur="2s"/></linearGradient>
    <radialGradient id="r" r="20%">
      <animate attributeName="r" to="0%" dur="2s"/></radialGradient>
    </defs><circle r="3" fill="url(#l)" stroke="url(#r)"/>)svg");
  ASSERT_TRUE(dom);
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("l"), "x2"));
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("r"), "r"));
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  EXPECT_EQ((std::vector<float>{.1f, .5f, 1}), canvas.xs);
  EXPECT_EQ((std::vector<float>{.1f, .25f, .5f}), canvas.radii);
}

TEST(SVGDOMUpdates, AnimatedGradientUnitsAndCenterPrecedeFocus) {
  auto dom =
      Parse(R"svg(<defs><radialGradient id="g" gradientUnits="userSpaceOnUse">
    <animate attributeName="fx" to="100%" dur="2s"/>
    <animate attributeName="cx" to="0%" dur="2s"/>
    <set id="units" attributeName="gradientUnits" to="objectBoundingBox" dur="2s"/>
    </radialGradient></defs><circle r="5" fill="url(#g)"/>)svg");
  ASSERT_TRUE(dom);
  struct Capture : RecordingCanvas {
    float center = 0, focus = 0;
    void UpdateRadialGradient(const char*, const float (&)[6], GradientSpread,
                              float cx, float, float, float fx, float,
                              const std::vector<SrStop>&,
                              SrSVGObjectBoundingBoxUnitType) override {
      center = cx;
      focus = fx;
    }
  } canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(.25f, canvas.center);
  EXPECT_FLOAT_EQ(.625f, canvas.focus);
  auto* gradient = dom->GetElementById("g");
  ASSERT_TRUE(dom->MoveBefore(gradient, dom->GetElementById("units"),
                              dom->FirstChild(gradient)));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(.25f, canvas.center);
  EXPECT_FLOAT_EQ(.625f, canvas.focus);
  dom->Render(&canvas);
  EXPECT_FLOAT_EQ(.5f, canvas.center);
  EXPECT_FLOAT_EQ(.5f, canvas.focus);
}

TEST(SVGDOMUpdates, InvalidTextAndMarkerEditsPreserveValidDeclarations) {
  auto dom = Parse(R"svg(<text id="t" x="10">hello
      <set attributeName="x" to="80" dur="1s"/></text>
    <marker id="m" markerWidth="12" markerHeight="10" viewBox="0 0 10 10">
      <circle r="3"/></marker>
    <path d="M0 0L50 0" marker-end="url(#m)"/>)svg");
  ASSERT_TRUE(dom);
  for (auto* name : {"x", "y", "text-anchor"})
    EXPECT_FALSE(dom->SetAttribute(dom->GetElementById("t"), name, "bad"));
  for (auto* name : {"markerWidth", "markerHeight", "refX", "refY", "viewBox",
                     "preserveAspectRatio"})
    EXPECT_FALSE(dom->SetAttribute(dom->GetElementById("m"), name, "bad"));
  RecordingCanvas canvas;
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, .5);
  dom->RenderAtTime(&canvas, 2);
  EXPECT_EQ((std::vector<float>{10, 80, 10}), canvas.text_x);
  EXPECT_EQ(6u, canvas.draws.size());
}

TEST(SVGDOMUpdates, InvalidTimingChangesPreserveRepeatAndLimits) {
  auto dom = Parse(R"(<circle r="3"><animate id="a" attributeName="cx"
    values="0;100" dur="2s" repeatCount="3" min="3s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_DOUBLE_EQ(6, dom->AnimationTimelineEndSeconds());
  for (auto* bad : {"invalid", "2s", "0", "-1", "2;3"})
    EXPECT_FALSE(dom->SetAttribute(a, "repeatCount", bad));
  EXPECT_FALSE(dom->SetAttribute(a, "min", "indefinite"));
  for (auto* name : {"min", "max", "repeatDur"}) {
    EXPECT_FALSE(dom->SetAttribute(a, name, "-1s"));
    EXPECT_FALSE(dom->SetAttribute(a, name, "1s;2s"));
  }
  EXPECT_DOUBLE_EQ(6, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 3);
  EXPECT_FLOAT_EQ(50, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(a, "repeatCount", "1"));
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, EditingEndTimeReplacesThePreviousList) {
  auto dom = Parse(R"(<circle r="3" cx="7">
    <animate id="a" attributeName="cx" values="0;100" dur="10s" end="5s;2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 3);
  EXPECT_FLOAT_EQ(7, canvas.cx);
  auto* a = dom->GetElementById("a");
  ASSERT_TRUE(dom->SetAttribute(a, "end", "8s;4s"));
  EXPECT_DOUBLE_EQ(4, dom->AnimationTimelineEndSeconds());
  dom->RenderAtTime(&canvas, 3);
  EXPECT_FLOAT_EQ(30, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(a, "end", "indefinite"));
  EXPECT_DOUBLE_EQ(10, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, RetargetingTouchesOnlyOldAndNewTargetsInTrackOrder) {
  struct CountingGroup final : element::SrSVGContainer {
    CountingGroup() : SrSVGContainer(element::SrSVGTag::kG) {}
    bool IsSVGNode() const override {
      ++visits;
      return true;
    }
    mutable int visits = 0;
  };
  auto dom = Parse(R"(<circle id="c" r="3"/>
    <set id="first" href="#c" attributeName="cx" to="10" dur="2s"/>
    <set id="mid" href="#missing" attributeName="cx" to="20" dur="2s"/>
    <set id="last" href="#c" attributeName="cx" to="30" dur="2s"/>)");
  ASSERT_TRUE(dom);
  std::unique_ptr<parser::SrSVGDOM::Node> group =
      std::make_unique<CountingGroup>();
  auto* other = static_cast<CountingGroup*>(group.get());
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), group));
  auto track = dom->CreateElement("set");
  ASSERT_TRUE(dom->InsertBefore(other, track));
  auto* mid = dom->GetElementById("mid");
  other->visits = 0;
  ASSERT_TRUE(dom->SetAttribute(mid, "xlink:href", "#c"));
  ASSERT_TRUE(dom->RemoveAttribute(mid, "href"));
  EXPECT_EQ(0, other->visits);
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(30, canvas.cx);
  ASSERT_TRUE(dom->RemoveChild(dom->GetElementById("last")));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(20, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(mid, "href", ""));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(10, canvas.cx);
}

TEST(SVGDOMUpdates, RemovingOneTrackKeepsSharedTargetReferences) {
  auto dom = Parse(R"(<circle id="c" r="3"/>
    <set id="first" href="#c" attributeName="cx" to="10" dur="2s"/>
    <set id="middle" href="#c" attributeName="cx" to="20" dur="9s"/>
    <set id="last" xlink:href="#c" attributeName="cx" to="30" dur="4s"/>)");
  ASSERT_TRUE(dom);
  auto* circle = dom->GetElementById("c");
  EXPECT_DOUBLE_EQ(9, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->RemoveChild(dom->GetElementById("middle")));
  EXPECT_DOUBLE_EQ(4, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(30, canvas.cx);
  ASSERT_TRUE(dom->SetAttribute(circle, "id", "other"));
  EXPECT_FALSE(dom->HasAnimations());
  ASSERT_TRUE(dom->RemoveChild(dom->GetElementById("last")));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(circle, "id", "c"));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(10, canvas.cx);
  ASSERT_TRUE(dom->RemoveChild(dom->GetElementById("first")));
  EXPECT_FALSE(dom->HasAnimations());
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(0, canvas.cx);
}

TEST(SVGDOMUpdates, SingleTrackRemovalSkipsUnrelatedAnimationTargets) {
  // Binding inspects the target type. Count visits instead of timing the edit.
  struct CountingGroup final : element::SrSVGContainer {
    CountingGroup() : SrSVGContainer(element::SrSVGTag::kG) {}
    bool IsSVGNode() const override {
      ++visits;
      return true;
    }
    mutable int visits = 0;
  };
  auto dom = Parse(R"(<circle r="2">
    <set id="remove" attributeName="cx" to="10" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  std::unique_ptr<parser::SrSVGDOM::Node> group =
      std::make_unique<CountingGroup>();
  auto* other = static_cast<CountingGroup*>(group.get());
  ASSERT_TRUE(dom->InsertBefore(dom->Root(), group));
  auto track = dom->CreateElement("set");
  ASSERT_TRUE(dom->InsertBefore(other, track));
  ASSERT_TRUE(other->HasAnimations());
  other->visits = 0;
  ASSERT_TRUE(dom->RemoveChild(dom->GetElementById("remove")));
  EXPECT_EQ(0, other->visits);
  EXPECT_TRUE(other->HasAnimations());
}

TEST(SVGDOMUpdates, RemovingTrailingTracksRetiresImplicitTargets) {
  std::string xml = R"(<linearGradient><stop id="s">
    <set attributeName="offset" to=".8" dur="1s"/>
    </stop></linearGradient><circle id="c" r="3">)";
  for (int i = 0; i < 1000; ++i)
    xml += R"(<set attributeName="cx" to="10" dur="2s"/>)";
  auto dom = Parse(xml + "</circle>");
  ASSERT_TRUE(dom);
  auto* circle = dom->GetElementById("c");
  auto* stop = dom->GetElementById("s");
  ASSERT_TRUE(circle && stop);
  std::vector<parser::SrSVGDOM::Node*> tracks;
  for (auto* t = dom->FirstChild(circle); t; t = dom->NextSibling(t))
    tracks.push_back(t);
  ASSERT_EQ(1000u, tracks.size());
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  for (auto it = tracks.rbegin(); it != tracks.rend(); ++it)
    ASSERT_TRUE(dom->RemoveChild(*it));
  EXPECT_FALSE(circle->HasAnimations());
  EXPECT_TRUE(stop->HasAnimations());
  EXPECT_DOUBLE_EQ(1, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->RemoveChild(dom->FirstChild(stop)));
  EXPECT_FALSE(stop->HasAnimations());
  EXPECT_FALSE(dom->HasAnimations());
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, InvalidPathKeepsGeometryAndAnimationBase) {
  auto dom = Parse(R"(<path id="p" d="M0 0L10 0">
    <animate attributeName="d" to="M0 0L50 0" dur="2s"/></path>)");
  ASSERT_TRUE(dom);
  auto* path = dom->GetElementById("p");
  ASSERT_FALSE(dom->SetAttribute(path, "d", "bogus"));
  struct PathCanvas : RecordingCanvas {
    std::vector<float> ends;
    void DrawPath(const char*, uint8_t*, uint32_t, float* args, uint32_t count,
                  const SrSVGRenderState&) override {
      ASSERT_EQ(4u, count);
      ends.push_back(args[2]);
    }
  } canvas;
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_TRUE(dom->SetAttribute(path, "d", ""));
  dom->Render(&canvas);
  EXPECT_EQ((std::vector<float>{10, 30, 10}), canvas.ends);
}

TEST(SVGDOMUpdates, UnknownAnimationAttributesAreRejected) {
  auto dom = Parse(R"(<circle r="3"><animate id="a" attributeName="cx"
    values="0;10" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("a");
  for (auto* name :
       {"onclick", "onClick", "data-click", "data-action", "unknown"})
    EXPECT_FALSE(dom->SetAttribute(track, name, "ignored"));
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(5, canvas.cx);
}

TEST(SVGDOMUpdates, DirectClipQueryPreservesNestedVisibilityWithoutState) {
  auto dom = Parse(R"(<clipPath id="clip"><g visibility="hidden">
      <circle r="2"/><g><circle r="3" visibility="visible"/></g>
    </g></clipPath>)");
  ASSERT_TRUE(dom);
  struct ClipFactory : TestPathFactory {
    std::vector<float> radii;
    std::unique_ptr<canvas::Path> CreateCircle(float, float,
                                               float radius) override {
      radii.push_back(radius);
      return CreateMutable();
    }
  } factory;
  SrSVGRenderContext context{};
  context.view_box = context.view_port = {0, 0, 200, 100};
  ASSERT_TRUE(dom->GetElementById("clip")->AsPath(&factory, &context));
  EXPECT_EQ((std::vector<float>{3}), factory.radii);
  EXPECT_EQ(nullptr, context.traversal_state);
}

TEST(SVGDOMUpdates, DuplicateXmlIdFallbackSurvivesRenameAndDisconnect) {
  auto dom = Parse(R"(<circle id="a" r="2"/><circle id="a" r="3"/>
    <circle id="a" r="4"/><circle id="a" r="5"/>
    <set href="#a" attributeName="fill" to="blue" dur="2s"/>)");
  ASSERT_TRUE(dom);
  auto* first = dom->FirstChild(dom->Root());
  auto* second = dom->NextSibling(first);
  auto* third = dom->NextSibling(second);
  auto* last = dom->NextSibling(third);
  ASSERT_EQ(last, dom->GetElementById("a"));
  ASSERT_TRUE(dom->SetAttribute(last, "id", "renamed"));
  EXPECT_EQ(third, dom->GetElementById("a"));
  EXPECT_TRUE(third->HasAnimations());
  EXPECT_FALSE(last->HasAnimations());
  ASSERT_TRUE(dom->RemoveChild(second));
  EXPECT_EQ(third, dom->GetElementById("a"));
  ASSERT_TRUE(dom->RemoveChild(third));
  EXPECT_EQ(first, dom->GetElementById("a"));
  EXPECT_TRUE(first->HasAnimations());
  EXPECT_FALSE(dom->SetAttribute(last, "id", "a"));
  ASSERT_TRUE(dom->RemoveAttribute(first, "id"));
  EXPECT_EQ(nullptr, dom->GetElementById("a"));
  EXPECT_FALSE(dom->HasAnimations());
  ASSERT_TRUE(dom->SetAttribute(last, "id", "a"));
  EXPECT_TRUE(last->HasAnimations());
}

TEST(SVGDOMUpdates, DisconnectingDuplicateIdsRestoresTheSurvivingTarget) {
  auto dom = Parse(R"(<circle id="a" r="2"/>
    <g id="group"><circle id="a" r="3"/><animate id="a" dur="1s"/></g>
    <set href="#a" attributeName="fill" to="blue" dur="2s"/>)");
  ASSERT_TRUE(dom);
  auto* circle = dom->FirstChild(dom->Root());
  auto* group = dom->GetElementById("group");
  auto* shadow = dom->FirstChild(group);
  auto* winner = dom->GetElementById("a");
  ASSERT_NE(winner, circle);
  EXPECT_FALSE(circle->HasAnimations());
  ASSERT_TRUE(dom->RemoveChild(group));
  EXPECT_EQ(circle, dom->GetElementById("a"));
  EXPECT_TRUE(circle->HasAnimations());
  ASSERT_TRUE(dom->RemoveChild(winner));
  ASSERT_TRUE(dom->RemoveChild(shadow));
  EXPECT_EQ(circle, dom->GetElementById("a"));
}

TEST(SVGDOMUpdates, RemovingDuplicateIdRevealsTimingReference) {
  auto dom = Parse(R"(<circle r="2">
    <animate id="clock" attributeName="cx" values="0;10" dur="1s"/>
    <animate attributeName="cy" values="0;20" begin="clock.end" dur="2s"/>
    </circle><g id="clock"/>)");
  ASSERT_TRUE(dom);
  auto* clock = dom->FirstChild(dom->FirstChild(dom->Root()));
  auto* group = dom->GetElementById("clock");
  ASSERT_NE(clock, group);
  EXPECT_DOUBLE_EQ(1, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->RemoveChild(group));
  EXPECT_EQ(clock, dom->GetElementById("clock"));
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, AnimationCannotOverrideRenamedNodeOrLeaveStaleId) {
  auto dom = Parse(R"(<circle id="c" r="5">)"
                   R"(<set attributeName="id" to="z" dur="5s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* circle = dom->GetElementById("c");
  ASSERT_TRUE(dom->SetAttribute(circle, "id", "new"));
  auto* track = dom->FirstChild(circle);
  ASSERT_TRUE(track);
  EXPECT_FALSE(dom->SetAttribute(track, "attributeName", "id"));
  EXPECT_FALSE(dom->SetAttribute(track, "attributeName", "style"));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_EQ("new", canvas.draws[0].id);
  EXPECT_EQ("new", circle->Id());
  EXPECT_EQ(nullptr, dom->GetElementById("c"));
  EXPECT_EQ(circle, dom->GetElementById("new"));
  auto owned = dom->RemoveChild(circle);
  ASSERT_EQ(circle, owned.get());
  EXPECT_EQ(nullptr, dom->GetElementById("new"));
}

TEST(SVGDOMUpdates, BindAfterDisconnect) {
  auto dom = Parse(R"(<circle id="c" r="10"/><g id="g">
    <set id="t" href="#c" attributeName="fill" to="red" dur="5s"/>
    </g>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("t");
  ASSERT_TRUE(dom->HasAnimations());
  dom->RemoveChild(dom->GetElementById("g")).reset();
  ASSERT_FALSE(dom->HasAnimations());
  dom->BindTargetAnimations();
  ASSERT_FALSE(dom->HasAnimations());
  ASSERT_TRUE(dom->RemoveChild(track));
  ASSERT_FALSE(dom->GetElementById("c")->HasAnimations());
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws[0].color, NSVG_RGB(0, 0, 0));
}

TEST(SVGDOMUpdates, ForwardReferencePriorityStable) {
  auto dom = Parse(R"(<set href="#c" attributeName="fill" to="red" dur="2s"/>
    <circle id="c" r="4">
      <set attributeName="fill" to="blue" dur="2s"/>
    </circle><g id="x"/>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("x"), "id", "y"));
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(canvas.draws.size(), 2u);
  EXPECT_EQ(canvas.draws[0].color, NSVG_RGB(0, 0, 255));
  EXPECT_EQ(canvas.draws[0].color, canvas.draws[1].color);
}

TEST(SVGDOMUpdates, DefinitionInheritance) {
  auto dom = Parse(R"svg(<defs id="d" color="red">
    <marker id="m" overflow="visible">
      <path d="M0 0L3 0" fill="currentColor"/>
    </marker></defs>
    <path d="M10 10L20 10" marker-end="url(#m)"/>)svg");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 2u);
  ASSERT_EQ(canvas.draws[1].color, NSVG_RGB(255, 0, 0));
  auto* defs = dom->GetElementById("d");
  ASSERT_TRUE(dom->SetAttribute(defs, "color", "blue"));
  ASSERT_TRUE(dom->SetAttribute(defs, "fill-opacity", ".4"));
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 4u);
  EXPECT_EQ(canvas.draws[3].color, NSVG_RGB(0, 0, 255));
  EXPECT_FLOAT_EQ(canvas.draws[3].opacity, .4f);
  ASSERT_TRUE(dom->RemoveAttribute(defs, "color"));
  ASSERT_TRUE(dom->RemoveAttribute(defs, "fill-opacity"));
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 6u);
  EXPECT_EQ(canvas.draws[5].color, NSVG_RGB(0, 0, 0));
  EXPECT_FLOAT_EQ(canvas.draws[5].opacity, 1);
}

TEST(SVGDOMUpdates, RemoveResourceLengths) {
  auto dom = Parse(R"(<defs><mask id="m"/><filter id="f"/>
    <pattern id="p" href="#base"/>
    <pattern id="base" width="60%" height="30%"><circle r="2"/></pattern>
    </defs>)");
  ASSERT_TRUE(dom);
  auto* mask = static_cast<element::SrSVGMask*>(dom->GetElementById("m"));
  auto* filter = static_cast<element::SrSVGFilter*>(dom->GetElementById("f"));
  auto* pattern = static_cast<element::SrSVGPattern*>(dom->GetElementById("p"));
  for (auto* resource : {dom->GetElementById("m"), dom->GetElementById("f"),
                         dom->GetElementById("p")}) {
    for (const auto* attr : {"x", "y", "width", "height"}) {
      ASSERT_TRUE(dom->SetAttribute(resource, attr, "40%"));
      ASSERT_TRUE(dom->RemoveAttribute(resource, attr));
    }
  }
  SrSVGRenderContext context{};
  const SrSVGBox bounds{0, 0, 100, 100};
  for (auto box : {mask->ResolveMaskRegion(bounds, context),
                   filter->ResolveFilterRegion(bounds, context)}) {
    EXPECT_FLOAT_EQ(box.left, -10);
    EXPECT_FLOAT_EQ(box.top, -10);
    EXPECT_FLOAT_EQ(box.width, 120);
    EXPECT_FLOAT_EQ(box.height, 120);
  }
  element::IDMapper ids{{"p", pattern}, {"base", dom->GetElementById("base")}};
  context.id_mapper = &ids;
  element::ResolvedPattern tile;
  ASSERT_TRUE(element::ResolvePatternFromIri("#p", context, bounds, {}, &tile));
  EXPECT_FLOAT_EQ(tile.x, 0);
  EXPECT_FLOAT_EQ(tile.y, 0);
  EXPECT_FLOAT_EQ(tile.width, 60);
  EXPECT_FLOAT_EQ(tile.height, 30);
}

TEST(SVGDOMUpdates, GradientBaseAfterSampling) {
  class GradientCanvas : public RecordingCanvas {
   public:
    float x2 = -1;
    float radius = -1;
    void UpdateLinearGradient(const char*, const float (&)[6], GradientSpread,
                              float, float x, float, float,
                              const std::vector<SrStop>&,
                              SrSVGObjectBoundingBoxUnitType) override {
      x2 = x;
    }
    void UpdateRadialGradient(const char*, const float (&)[6], GradientSpread,
                              float, float, float r, float, float,
                              const std::vector<SrStop>&,
                              SrSVGObjectBoundingBoxUnitType) override {
      radius = r;
    }
  } canvas;
  auto dom = Parse(R"svg(<linearGradient id="g" x2=".2">
      <set attributeName="x2" to=".8" dur="2s"/>
    </linearGradient>
    <radialGradient id="radial" r=".2">
      <animate attributeName="r" to=".9" dur="2s"/>
    </radialGradient>
    <circle r="5" fill="url(#g)" stroke="url(#radial)"/>)svg");
  ASSERT_TRUE(dom);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("g"), "x2"));
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("radial"), "r"));
  dom->Render(&canvas);
  ASSERT_FLOAT_EQ(canvas.x2, 1);
  ASSERT_FLOAT_EQ(canvas.radius, .5f);
  dom->RenderAtTime(&canvas, 1);
  ASSERT_FLOAT_EQ(canvas.x2, .8f);
  ASSERT_FLOAT_EQ(canvas.radius, .7f);
  dom->Render(&canvas);
  EXPECT_FLOAT_EQ(canvas.x2, 1);
  EXPECT_FLOAT_EQ(canvas.radius, .5f);
}

TEST(SVGDOMUpdates, RepeatDurUpdated) {
  auto dom = Parse(R"(<circle r="5">
    <animate id="a" attributeName="cx" values="0;10" dur="1s"
             repeatCount="indefinite" repeatDur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 2);
  auto* track = dom->GetElementById("a");
  ASSERT_TRUE(dom->SetAttribute(track, "repeatDur", "indefinite"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 2.5);
  EXPECT_FLOAT_EQ(canvas.cx, 5);
  ASSERT_TRUE(dom->SetAttribute(track, "repeatDur", "3s"));
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 3);
  EXPECT_FALSE(dom->SetAttribute(track, "repeatDur", "invalid"));
  EXPECT_DOUBLE_EQ(dom->AnimationTimelineEndSeconds(), 3);
}

TEST(SVGDOMUpdates, RemovingUseStrokeOverride) {
  auto dom = Parse(R"(<defs>
    <path id="p" stroke="red" stroke-linecap="round" stroke-linejoin="bevel"
          stroke-miterlimit="7" stroke-dasharray="4 2" d="M10 10L20 10"/>
    </defs><use id="u" href="#p" stroke-linecap="square" stroke-linejoin="round"
                stroke-miterlimit="5" stroke-dasharray="1 1"/>)");
  ASSERT_TRUE(dom);
  for (auto* name : {"stroke-linecap", "stroke-linejoin", "stroke-miterlimit",
                     "stroke-dasharray"})
    ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("u"), name));
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws[0].stroke_cap, SR_SVG_STROKE_CAP_ROUND);
  EXPECT_EQ(canvas.draws[0].stroke_join, SR_SVG_STROKE_JOIN_BEVEL);
  EXPECT_FLOAT_EQ(canvas.draws[0].stroke_miter_limit, 7);
  EXPECT_EQ(canvas.draws[0].stroke_dash_array, (std::vector<float>{4, 2}));
}

TEST(SVGDOMUpdates, ClipRuleSuccess) {
  auto dom = Parse(R"(<clipPath id="clip"/>)");
  ASSERT_TRUE(dom);
  auto* clip =
      static_cast<element::SrSVGClipPath*>(dom->GetElementById("clip"));
  EXPECT_TRUE(dom->SetAttribute(clip, "clip-rule", "evenodd"));
  EXPECT_EQ(clip->clip_rule(), SR_SVG_EO_FILL);
  ASSERT_TRUE(dom->RemoveAttribute(clip, "clip-rule"));
  EXPECT_EQ(clip->clip_rule(), SR_SVG_FILL);
}

TEST(MarkerGeometry, PolylineBisectorAndZeroSegments) {
  auto p = Positions("M10 20L30 20L30 20L30 40");
  ASSERT_EQ(p.size(), 4u);
  ExpectAngle(p[0].angle, 0);
  ExpectAngle(p[1].angle, 45);
  ExpectAngle(p[2].angle, 45);
  ExpectAngle(p[3].angle, 90);
  p = Positions("M1 2L1 2L1 2");
  ASSERT_EQ(p.size(), 3u);
  for (auto vertex : p) {
    ExpectAngle(vertex.angle, 0);
  }
}
TEST(MarkerGeometry, CubicAndQuadraticTangents) {
  auto p = Positions("M0 0 C0 0 0 10 10 10 Q20 10 20 20");
  ASSERT_EQ(p.size(), 3u);
  ExpectAngle(p[0].angle, 90);
  ExpectAngle(p[1].angle, 0);
  ExpectAngle(p[2].angle, 90);
  p = Positions("M0 0 C0 0 10 10 10 10");
  ExpectAngle(p[0].angle, 45);
  ExpectAngle(p[1].angle, 45);
}
TEST(MarkerGeometry, LongZeroLengthSubpathBorrowsDirectionsInLinearTime) {
  std::string data = "M0 0L10 0";
  for (size_t i = 0; i < 10000; ++i) {
    data += "L10 0";
  }
  data += "L10 10";
  auto p = Positions(data.c_str());
  ASSERT_EQ(p.size(), 10003u);
  ExpectAngle(p[5000].angle, 45);
}
TEST(MarkerGeometry, EllipticalArcTangentsAndDegeneracy) {
  auto p = Positions("M10 0 A10 10 0 0 1 0 10");
  ASSERT_EQ(p.size(), 2u);
  ExpectAngle(p[0].angle, 90);
  ExpectAngle(p[1].angle, 180);
  p = Positions("M10 0 A0 10 0 0 1 0 10");
  ExpectAngle(p[0].angle, 135);
  p = Positions("M10 0 A10 10 0 0 1 10 0 L20 0");
  ASSERT_EQ(p.size(), 2u);
}
TEST(MarkerGeometry, ClosedSubpathsRetainSeparateStartAndEndVertices) {
  auto p = Positions("M10 10h10v10z m20 0h10v10z m20 0h10v10z");
  ASSERT_EQ(p.size(), 12u);
  EXPECT_EQ(p[0].x, p[3].x);
  EXPECT_EQ(p[4].x, p[7].x);
  EXPECT_EQ(p[8].x, p[11].x);
  ExpectAngle(p[0].angle, -67.5);
  ExpectAngle(p[3].angle, -67.5);
}
TEST(MarkerGeometry, OpenSubpathsDoNotBorrowAcrossMoveto) {
  auto p = Positions("M0 0L10 0 M20 20L20 30 M50 50");
  ASSERT_EQ(p.size(), 5u);
  ExpectAngle(p[1].angle, 0);
  ExpectAngle(p[2].angle, 90);
  ExpectAngle(p.back().angle, 0);
}
TEST(MarkerGeometry, RejectsNonFiniteAndTruncatedData) {
  float args[]{0, 0, std::numeric_limits<float>::infinity(), 1};
  uint8_t ops[]{SPO_MOVE_TO, SPO_LINE_TO};
  SrPathData path{};
  path.ops = ops;
  path.n_ops = 2;
  path.args = args;
  path.n_args = 4;
  EXPECT_TRUE(SrMarkerPositions(path).empty());
  path.n_args = 1;
  EXPECT_TRUE(SrMarkerPositions(path).empty());
}
TEST(MarkerGeometry, BasicShapesUseEquivalentPaths) {
  SrSVGRenderContext context{};
  context.view_box = {0, 0, 200, 100};
  auto rect = std::unique_ptr<element::SrSVGRect>(element::SrSVGRect::Make());
  rect->ParseAndSetAttribute("width", "40");
  rect->ParseAndSetAttribute("height", "20");
  auto p = SrMarkerPositions(*rect, context);
  ASSERT_EQ(p.size(), 5u);
  EXPECT_EQ(p.front().x, p.back().x);
  rect->ParseAndSetAttribute("rx", "5");
  p = SrMarkerPositions(*rect, context);
  ASSERT_GE(p.size(), 9u);
  EXPECT_EQ(p.front().x, 5);
}
TEST(MarkerGeometry, PathUsesCurrentDataWithoutApplyingShapeTransform) {
  auto shape = std::unique_ptr<element::SrSVGPath>(element::SrSVGPath::Make());
  SrSVGRenderContext context{};
  context.view_box = {0, 0, 200, 100};
  EXPECT_TRUE(SrMarkerPositions(*shape, context).empty());
  shape->ParseAndSetAttribute("d", "M10 20L30 20");
  shape->ParseAndSetAttribute("transform", "translate(40,50) scale(3)");
  auto positions = SrMarkerPositions(*shape, context);
  ASSERT_EQ(positions.size(), 2u);
  EXPECT_FLOAT_EQ(positions.front().x, 10);
  EXPECT_FLOAT_EQ(positions.back().x, 30);
  auto* animated = make_serval_path("M1 2L3 4", nullptr);
  ASSERT_TRUE(animated);
  ASSERT_TRUE(shape->SetAnimatedPathData(animated));
  release_serval_path(animated);
  positions = SrMarkerPositions(*shape, context);
  ASSERT_EQ(positions.size(), 2u);
  EXPECT_FLOAT_EQ(positions.front().x, 1);
  EXPECT_FLOAT_EQ(positions.back().y, 4);
  ExpectAngle(positions.back().angle, 45);
  shape->ParseAndSetAttribute("d", "");
  EXPECT_TRUE(SrMarkerPositions(*shape, context).empty());
}
TEST(MarkerRendering, DefinitionNeverRendersDirectly) {
  auto dom = Parse(kMarker);
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  EXPECT_TRUE(canvas.draws.empty());
}
TEST(MarkerRendering, MarkerDefinitionDoesNotPaintPatternTiles) {
  class PatternCanvas final : public RecordingCanvas {
   public:
    void SetRenderContext(const SrSVGRenderContext* context) override {
      ids = context ? static_cast<element::IDMapper*>(context->id_mapper)
                    : nullptr;
    }
    element::IDMapper* ids{nullptr};
  } canvas;
  auto dom =
      Parse(std::string("<pattern id=\"tile\" width=\"20\" height=\"20\">") +
            kMarker +
            "<rect id=\"tile-content\" width=\"10\" height=\"10\"/>"
            "</pattern><path d=\"M10 10L20 10\" marker-end=\"url(#m)\"/>");
  ASSERT_TRUE(dom);
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 2u);
  EXPECT_EQ(canvas.draws.back().id, "tip");

  ASSERT_NE(canvas.ids, nullptr);
  auto tile = canvas.ids->find("tile");
  ASSERT_NE(tile, canvas.ids->end());
  ASSERT_EQ(tile->second->Tag(), element::SrSVGTag::kPattern);
  auto* pattern = static_cast<element::SrSVGPattern*>(tile->second);
  canvas.draws.clear();
  SrSVGRenderContext context{};
  context.id_mapper = canvas.ids;
  pattern->RenderContent(&canvas, context);
  ASSERT_EQ(canvas.draws.size(), 1u);
  EXPECT_EQ(canvas.draws[0].id, "tile-content");
}

TEST(MarkerRendering, UseDoesNotDrawMarkerDefinition) {
  auto dom = Parse(std::string("<defs>") + kMarker + "</defs>" +
                   "<use href=\"#m\" x=\"30\"/>"
                   "<path id=\"source\" d=\"M60 10L70 10\" "
                   "marker-end=\"url(#m)\"/>");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 2u);
  EXPECT_EQ(canvas.draws[0].id, "source");
  EXPECT_EQ(canvas.draws[1].id, "tip");
  EXPECT_FLOAT_EQ(canvas.draws[1].matrix[4], 70.f);
}

TEST(MarkerRendering, UseDoesNotExtractMarkerDefinitionGeometry) {
  auto rect = std::unique_ptr<element::SrSVGRect>(element::SrSVGRect::Make());
  ASSERT_TRUE(rect->ParseAndSetAttribute("width", "10"));
  ASSERT_TRUE(rect->ParseAndSetAttribute("height", "10"));
  auto marker =
      std::unique_ptr<element::SrSVGMarker>(element::SrSVGMarker::Make());
  marker->AppendChild(rect.get());
  auto use = std::unique_ptr<element::SrSVGUse>(element::SrSVGUse::Make());
  element::IDMapper ids{{"m", marker.get()}, {"rect", rect.get()}};
  parser::SrSVGTraversalState traversal;
  SrSVGRenderContext context{};
  context.id_mapper = &ids;
  context.traversal_state = &traversal;
  TestPathFactory factory;
  ASSERT_TRUE(use->ParseAndSetAttribute("href", "#m"));
  EXPECT_EQ(use->AsPath(&factory, &context), nullptr);
  ASSERT_TRUE(use->ParseAndSetAttribute("href", "#rect"));
  EXPECT_NE(use->AsPath(&factory, &context), nullptr);
}

TEST(MarkerRendering, InheritanceShorthandNoneAndInlineStyle) {
  auto dom =
      Parse(std::string(kMarker) +
            "<g marker=\"url('#m')\"><polyline id=\"a\" points=\"10,10 20,10 "
            "20,20\"/>"
            "<path id=\"b\" d=\"M40 10L50 10\" marker=\"none\"/>"
            "<path id=\"c\" d=\"M60 10L70 10\" style=\"marker-end: url(#m);"
            "marker-start:none;marker-mid:none\"/></g>");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 7u);
  EXPECT_EQ(canvas.draws[0].id, "a");
  EXPECT_EQ(canvas.draws[4].id, "b");
  EXPECT_EQ(canvas.draws[5].id, "c");
  EXPECT_FLOAT_EQ(canvas.draws[6].matrix[4], 70);
  EXPECT_TRUE(canvas.stack.empty());
}
TEST(MarkerRendering, StartAndEndBelongToWholePath) {
  auto dom =
      Parse(std::string(kMarker) +
            "<path d=\"M10 10L20 10 M30 10L40 10\" marker=\"url(#m)\"/>");
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 5u);
  for (size_t i = 1; i < canvas.draws.size(); ++i) {
    EXPECT_FLOAT_EQ(canvas.draws[i].matrix[4], i * 10);
  }
}
TEST(MarkerRendering, UseInheritsAllMarkerKindsThroughReferencedGroup) {
  auto dom =
      Parse(std::string(kMarker) +
            "<defs><g id=\"shape\"><path d=\"M10 10L20 10L20 20\"/></g></defs>"
            "<use href=\"#shape\" marker=\"url(#m)\"/>"
            "<g marker=\"url(#m)\"><use href=\"#shape\" x=\"40\"/></g>");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 8u);
  EXPECT_EQ(canvas.draws[1].id, "tip");
  EXPECT_EQ(canvas.draws[2].id, "tip");
  EXPECT_EQ(canvas.draws[3].id, "tip");
  EXPECT_FLOAT_EQ(canvas.draws[5].matrix[4], 50);
  EXPECT_FLOAT_EQ(canvas.draws[6].matrix[4], 60);
  EXPECT_FLOAT_EQ(canvas.draws[7].matrix[5], 20);
  EXPECT_TRUE(canvas.stack.empty());
}
TEST(MarkerRendering, UseNoneAndReferencedDeclarationsTakePrecedence) {
  auto dom =
      Parse(std::string(kMarker) +
            "<defs><path id=\"plain\" d=\"M10 10L20 10\"/>"
            "<path id=\"disabled\" d=\"M10 10L20 10\" marker=\"none\"/>"
            "<path id=\"enabled\" d=\"M10 10L20 10\" marker-end=\"url(#m)\"/>"
            "</defs><g marker=\"url(#m)\">"
            "<use href=\"#plain\" marker=\"none\"/>"
            "<use href=\"#disabled\"/>"
            "<use href=\"#enabled\" marker=\"none\" x=\"40\"/></g>");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 4u);
  EXPECT_EQ(canvas.draws[0].id, "plain");
  EXPECT_EQ(canvas.draws[1].id, "disabled");
  EXPECT_EQ(canvas.draws[2].id, "enabled");
  EXPECT_EQ(canvas.draws[3].id, "tip");
  EXPECT_FLOAT_EQ(canvas.draws[3].matrix[4], 60);
}
TEST(MarkerRendering, UseMarkerInstancesDoNotLeakAcrossSiblingsOrRenders) {
  auto dom = Parse(std::string(kMarker) +
                   "<defs><path id=\"shape\" d=\"M10 10L20 10\"/></defs>"
                   "<use href=\"#shape\" marker-end=\"url(#m)\"/>"
                   "<use href=\"#shape\"/>"
                   "<use href=\"#shape\" marker-end=\"url(#m)\" opacity=\"0\"/>"
                   "<use href=\"#shape\" x=\"40\"/>");
  ASSERT_TRUE(dom);
  for (int i = 0; i < 2; ++i) {
    RecordingCanvas canvas;
    dom->Render(&canvas);
    ASSERT_EQ(canvas.draws.size(), 4u);
    EXPECT_EQ(canvas.draws[1].id, "tip");
    EXPECT_EQ(canvas.draws[2].id, "shape");
    EXPECT_EQ(canvas.draws[3].id, "shape");
    EXPECT_TRUE(canvas.stack.empty());
  }
}
TEST(MarkerRendering, UseRestoresDefinitionMarkerInheritanceOnAllExits) {
  auto original = std::unique_ptr<element::SrSVGG>(element::SrSVGG::Make());
  original->ParseAndSetAttribute("fill", "blue");
  original->ParseAndSetAttribute("stroke", "red");
  original->ParseAndSetAttribute("clip-path", "url(#clip)");
  original->ParseAndSetAttribute("mask", "url(#mask)");
  original->ParseAndSetAttribute("color", "green");
  auto shape = std::unique_ptr<element::SrSVGPath>(element::SrSVGPath::Make());
  auto use = std::unique_ptr<element::SrSVGUse>(element::SrSVGUse::Make());
  ASSERT_TRUE(shape->ParseAndSetAttribute("d", "M10 10L20 10"));
  shape->inherit_fill_paint_ = original->fill_;
  shape->inherit_stroke_paint_ = original->stroke_;
  shape->inherit_clip_path_ = original->clip_path_;
  shape->inherit_mask_ = original->mask_;
  shape->inherit_color_ = original->color_;
  shape->inherit_stroke_width_ = SrSVGLength{9.f, SR_SVG_UNITS_PX};
  shape->inherit_fill_opacity_ = 0.25f;
  shape->inherit_stroke_opacity_ = 0.75f;
  shape->inherit_markers_ = {std::string("start"), std::string("mid"),
                             std::string("end")};
  const auto original_markers = shape->inherit_markers_;
  ASSERT_TRUE(use->ParseAndSetAttribute("href", "#shape"));
  use->ParseAndSetAttribute("fill", "green");
  use->ParseAndSetAttribute("stroke", "blue");
  use->ParseAndSetAttribute("clip-path", "url(#other-clip)");
  use->ParseAndSetAttribute("mask", "url(#other-mask)");
  use->ParseAndSetAttribute("color", "red");
  use->ParseAndSetAttribute("stroke-width", "3");
  use->ParseAndSetAttribute("fill-opacity", "0.5");
  use->ParseAndSetAttribute("stroke-opacity", "0.5");
  element::IDMapper ids{{"shape", shape.get()}};
  parser::SrSVGTraversalState traversal;
  SrSVGRenderContext context{};
  context.view_box = {0, 0, 200, 100};
  context.id_mapper = &ids;
  context.traversal_state = &traversal;
  for (const char* opacity : {"1", "0"}) {
    SCOPED_TRACE(opacity);
    use->ParseAndSetAttribute("opacity", opacity);
    use->ParseAndSetAttribute("marker", "none");
    ASSERT_EQ(use->markers_[0], std::optional<std::string>(""));
    RecordingCanvas canvas;
    use->Render(&canvas, context);
    EXPECT_EQ(shape->inherit_markers_, original_markers);
    EXPECT_EQ(shape->inherit_fill_paint_, original->fill_);
    EXPECT_EQ(shape->inherit_stroke_paint_, original->stroke_);
    EXPECT_EQ(shape->inherit_clip_path_, original->clip_path_);
    EXPECT_EQ(shape->inherit_mask_, original->mask_);
    ASSERT_TRUE(shape->inherit_color_);
    EXPECT_EQ(shape->inherit_color_->color, original->color_->color);
    ASSERT_TRUE(shape->inherit_stroke_width_);
    EXPECT_FLOAT_EQ(shape->inherit_stroke_width_->value, 9);
    EXPECT_EQ(shape->inherit_stroke_width_->unit, SR_SVG_UNITS_PX);
    EXPECT_EQ(shape->inherit_fill_opacity_, std::optional<float>(0.25f));
    EXPECT_EQ(shape->inherit_stroke_opacity_, std::optional<float>(0.75f));
    EXPECT_TRUE(canvas.stack.empty());
    EXPECT_EQ(traversal.use_depth, 0u);
  }
}
TEST(MarkerRendering, NestedUsePreservesPaintAndOpacityPrecedence) {
  auto dom = Parse(
      "<defs><path id=\"plain\" d=\"M10 10L20 10\"/>"
      "<path id=\"local\" d=\"M10 10L20 10\" fill=\"white\" stroke=\"blue\" "
      "stroke-width=\"2\" fill-opacity=\"0.75\" stroke-opacity=\"0.4\"/>"
      "<use id=\"alias\" href=\"#plain\"/></defs>"
      "<g fill=\"red\" stroke=\"green\" stroke-width=\"7\" color=\"blue\" "
      "fill-opacity=\"0.25\" stroke-opacity=\"0.5\">"
      "<use href=\"#alias\"/>"
      "<use href=\"#alias\" fill=\"currentColor\" stroke=\"none\" "
      "stroke-width=\"3\"/>"
      "<use href=\"#local\" fill=\"red\" stroke=\"green\" "
      "stroke-width=\"9\"/></g><use href=\"#alias\"/>");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 4u);
  EXPECT_EQ(canvas.draws[0].color, NSVG_RGBA(255, 0, 0, 255));
  EXPECT_EQ(canvas.draws[0].stroke_color, NSVG_RGBA(0, 128, 0, 255));
  EXPECT_FLOAT_EQ(canvas.draws[0].stroke_width, 7);
  EXPECT_FLOAT_EQ(canvas.draws[0].opacity, 0.25f);
  EXPECT_FLOAT_EQ(canvas.draws[0].stroke_opacity, 0.5f);
  EXPECT_EQ(canvas.draws[1].color, NSVG_RGBA(0, 0, 255, 255));
  EXPECT_EQ(canvas.draws[1].stroke_type, SERVAL_PAINT_NONE);
  EXPECT_FLOAT_EQ(canvas.draws[1].stroke_width, 3);
  EXPECT_EQ(canvas.draws[2].color, NSVG_RGBA(255, 255, 255, 255));
  EXPECT_EQ(canvas.draws[2].stroke_color, NSVG_RGBA(0, 0, 255, 255));
  EXPECT_FLOAT_EQ(canvas.draws[2].stroke_width, 2);
  EXPECT_FLOAT_EQ(canvas.draws[2].opacity, 0.75f);
  EXPECT_FLOAT_EQ(canvas.draws[2].stroke_opacity, 0.4f);
  EXPECT_EQ(canvas.draws[3].color, NSVG_RGBA(0, 0, 0, 255));
  EXPECT_EQ(canvas.draws[3].stroke_type, SERVAL_PAINT_NONE);
  EXPECT_FLOAT_EQ(canvas.draws[3].stroke_width, 1);
  EXPECT_FLOAT_EQ(canvas.draws[3].opacity, 1);
  EXPECT_TRUE(canvas.stack.empty());
}
TEST(MarkerRendering, UseStrokeOverridesRestoreBetweenInstances) {
  auto dom = Parse(
      "<defs><path id=\"p\" d=\"M10 10L20 10\"/></defs>"
      "<use href=\"#p\" stroke-linecap=\"round\" stroke-linejoin=\"bevel\" "
      "stroke-miterlimit=\"8\" stroke-dashoffset=\"3\" stroke-dasharray=\"4 "
      "2\"/>"
      "<use href=\"#p\"/>");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 2u);
  EXPECT_EQ(canvas.draws[0].stroke_cap, SR_SVG_STROKE_CAP_ROUND);
  EXPECT_EQ(canvas.draws[0].stroke_join, SR_SVG_STROKE_JOIN_BEVEL);
  EXPECT_FLOAT_EQ(canvas.draws[0].stroke_miter_limit, 8);
  EXPECT_FLOAT_EQ(canvas.draws[0].stroke_dash_offset, 3);
  EXPECT_EQ(canvas.draws[0].stroke_dash_array, (std::vector<float>{4, 2}));
  EXPECT_EQ(canvas.draws[1].stroke_cap, SR_SVG_STROKE_CAP_BUTT);
  EXPECT_EQ(canvas.draws[1].stroke_join, SR_SVG_STROKE_JOIN_MITER);
  EXPECT_FLOAT_EQ(canvas.draws[1].stroke_miter_limit, 4);
  EXPECT_FLOAT_EQ(canvas.draws[1].stroke_dash_offset, 0);
  EXPECT_TRUE(canvas.draws[1].stroke_dash_array.empty());
}
TEST(MarkerRendering,
     ContainerChildPathRestoresInheritanceOnSuccessAndFailure) {
  auto root = std::unique_ptr<element::SrSVGG>(element::SrSVGG::Make());
  auto child = std::unique_ptr<element::SrSVGG>(element::SrSVGG::Make());
  auto fallback = std::unique_ptr<element::SrSVGG>(element::SrSVGG::Make());
  auto path = std::unique_ptr<element::SrSVGPath>(element::SrSVGPath::Make());
  root->ParseAndSetAttribute("fill", "red");
  fallback->ParseAndSetAttribute("fill", "blue");
  child->inherit_fill_paint_ = fallback->fill_;
  path->ParseAndSetAttribute("d", "M10 10L20 10");
  root->AppendChild(child.get());
  child->AppendChild(path.get());
  SrSVGRenderContext context{};
  context.view_box = {0, 0, 200, 100};
  RecordingCanvas canvas;
  EXPECT_FALSE(root->RenderChildPathAt(&canvas, context, {0, 0, 0}));
  EXPECT_EQ(child->inherit_fill_paint_, fallback->fill_);
  EXPECT_EQ(path->inherit_fill_paint_, nullptr);
  EXPECT_TRUE(canvas.draws.empty());
  EXPECT_TRUE(root->RenderChildPathAt(&canvas, context, {0, 0}));
  EXPECT_EQ(child->inherit_fill_paint_, fallback->fill_);
  EXPECT_EQ(path->inherit_fill_paint_, nullptr);
  child->Render(&canvas, context);
  ASSERT_EQ(canvas.draws.size(), 2u);
  EXPECT_EQ(canvas.draws[0].color, NSVG_RGBA(255, 0, 0, 255));
  EXPECT_EQ(canvas.draws[1].color, NSVG_RGBA(0, 0, 255, 255));
}
TEST(MarkerRendering, MarkerKindsResolveIndependentlyForEachShape) {
  auto dom = Parse(
      "<marker id=\"red\" markerUnits=\"userSpaceOnUse\">"
      "<path id=\"red-tip\" fill=\"red\" d=\"M0 0L3 0\"/></marker>"
      "<marker id=\"blue\" markerUnits=\"userSpaceOnUse\">"
      "<path id=\"blue-tip\" fill=\"blue\" d=\"M0 0L3 0\"/></marker>"
      "<g marker=\"url(#red)\">"
      "<path id=\"a\" d=\"M10 10L20 10L30 10\" marker-mid=\"url(#blue)\"/>"
      "<path id=\"b\" d=\"M40 10L50 10L60 10\" marker-start=\"none\" "
      "marker-mid=\"url(#missing)\" marker-end=\"url(#blue)\"/></g>");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 6u);
  EXPECT_EQ(canvas.draws[1].id, "red-tip");
  EXPECT_EQ(canvas.draws[2].id, "blue-tip");
  EXPECT_EQ(canvas.draws[3].id, "red-tip");
  EXPECT_EQ(canvas.draws[4].id, "b");
  EXPECT_EQ(canvas.draws[5].id, "blue-tip");
  EXPECT_FLOAT_EQ(canvas.draws[5].matrix[4], 60);
  EXPECT_TRUE(canvas.stack.empty());
}
TEST(MarkerRendering, UnresolvedMarkersPreserveWholeShapeOpacity) {
  auto dom = Parse(
      "<path id=\"wrong\" d=\"M0 0L1 0\"/>"
      "<path d=\"M10 10L20 10\" opacity=\"0.5\" marker-end=\"url(#missing)\"/>"
      "<path d=\"M30 10L40 10\" opacity=\"0.5\" marker-end=\"url(#wrong)\"/>");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 3u);
  EXPECT_EQ(canvas.opacity_layers, (std::vector<float>{0.5f, 0.5f}));
  EXPECT_FLOAT_EQ(canvas.draws[1].opacity, 1);
  EXPECT_FLOAT_EQ(canvas.draws[2].opacity, 1);
  EXPECT_TRUE(canvas.stack.empty());
}
TEST(MarkerRendering, ContextStrokeDoesNotInheritOrdinaryFillOrStroke) {
  auto dom = Parse(
      "<marker id=\"m\" markerUnits=\"userSpaceOnUse\" overflow=\"visible\">"
      "<path id=\"context\" d=\"M0 0L3 0\" fill=\"context-stroke\"/>"
      "<path id=\"ordinary\" d=\"M0 0L3 0\"/></marker>"
      "<g fill=\"none\" stroke=\"red\" stroke-width=\"10\">"
      "<path d=\"M10 10L20 10\" marker-end=\"url(#m)\"/>"
      "<path d=\"M30 10L40 10\" stroke=\"blue\" marker-end=\"url(#m)\"/></g>");
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 6u);
  EXPECT_EQ(canvas.draws[1].color, NSVG_RGBA(255, 0, 0, 255));
  EXPECT_EQ(canvas.draws[2].color, NSVG_RGBA(0, 0, 0, 255));
  EXPECT_EQ(canvas.draws[4].color, NSVG_RGBA(0, 0, 255, 255));
  EXPECT_EQ(canvas.draws[5].color, NSVG_RGBA(0, 0, 0, 255));
}
TEST(MarkerRendering, ViewBoxReferencePointStrokeUnitsAndClipping) {
  auto dom = Parse(
      "<marker id=\"m\" viewBox=\"0 0 10 10\" markerWidth=\"4\" "
      "markerHeight=\"3\" refX=\"1\" refY=\"5\">"
      "<path d=\"M0 0L10 5L0 10Z\"/></marker>"
      "<path d=\"M10 20L30 20\" stroke-width=\"10\" marker-end=\"url(#m)\"/>");
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 2u);
  const auto& matrix = canvas.draws[1].matrix;
  EXPECT_NEAR(matrix[0], 3, 0.001f);
  EXPECT_NEAR(matrix[4] + matrix[0], 30, 0.001f);
  EXPECT_NEAR(matrix[5] + matrix[3] * 5, 20, 0.001f);
  ASSERT_EQ(canvas.clips.size(), 1u);
  EXPECT_FLOAT_EQ(canvas.clips[0].width, 4);
  EXPECT_FLOAT_EQ(canvas.clips[0].height, 3);
}
TEST(MarkerRendering, ReferenceKeywordsIncludeNonzeroViewBoxOrigin) {
  auto dom = Parse(
      "<marker id=\"m\" markerUnits=\"userSpaceOnUse\" markerWidth=\"20\" "
      "markerHeight=\"10\" viewBox=\"10 20 20 10\" refX=\"right\" "
      "refY=\"center\"><path d=\"M10 20L30 25\"/></marker>"
      "<path d=\"M10 20L80 40\" marker-end=\"url(#m)\"/>");
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 2u);
  EXPECT_NEAR(canvas.draws[1].matrix[4] + 30, 80, 0.001);
  EXPECT_NEAR(canvas.draws[1].matrix[5] + 25, 40, 0.001);
}
TEST(MarkerRendering, PercentageAndKeywordReferencePointsAgree) {
  for (const char* ref : {"50%", "center"}) {
    SCOPED_TRACE(ref);
    auto dom = Parse(
        std::string(
            "<marker id=\"m\" markerUnits=\"userSpaceOnUse\" "
            "markerWidth=\"40\" markerHeight=\"40\" viewBox=\"10 20 20 10\" "
            "refX=\"") +
        ref + "\" refY=\"" + ref +
        "\"><path d=\"M10 20L30 25\"/></marker>"
        "<path d=\"M10 20L80 40\" marker-end=\"url(#m)\"/>");
    ASSERT_TRUE(dom);
    RecordingCanvas canvas;
    dom->Render(&canvas);
    ASSERT_EQ(canvas.draws.size(), 2u);
    const auto& matrix = canvas.draws[1].matrix;
    EXPECT_NEAR(matrix[0] * 20 + matrix[4], 80, 0.001);
    EXPECT_NEAR(matrix[3] * 25 + matrix[5], 40, 0.001);
  }
}

TEST(MarkerRendering, ContextCurrentColorUsesReferencingElementColor) {
  auto dom = Parse(
      "<marker id=\"m\" color=\"blue\" markerUnits=\"userSpaceOnUse\">"
      "<path d=\"M0 0L3 0\" fill=\"context-stroke\"/></marker>"
      "<path d=\"M10 10L20 10\" color=\"red\" stroke=\"currentColor\" "
      "marker-end=\"url(#m)\"/>");
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 2u);
  EXPECT_EQ(canvas.draws[1].color, NSVG_RGBA(255, 0, 0, 255));
}
TEST(MarkerRendering, UnsupportedContextPaintServerDoesNotUseMarkerBounds) {
  auto dom = Parse(
      "<linearGradient id=\"g\"><stop stop-color=\"red\"/>"
      "<stop offset=\"1\" stop-color=\"blue\"/></linearGradient>"
      "<marker id=\"m\"><path d=\"M0 0L3 0\" fill=\"context-stroke\"/></marker>"
      "<path d=\"M10 10L20 10\" stroke=\"url(#g)\" marker-end=\"url(#m)\"/>");
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 2u);
  EXPECT_EQ(canvas.draws[1].fill_type, SERVAL_PAINT_NONE);
}
TEST(MarkerRendering, AutoStartReverseAndAngleUnits) {
  auto dom = Parse(
      "<marker id=\"m\" markerUnits=\"userSpaceOnUse\" overflow=\"visible\" "
      "orient=\"auto-start-reverse\"><path d=\"M0 0L3 0\"/></marker>"
      "<path d=\"M10 20L30 20\" marker=\"url(#m)\"/>");
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 3u);
  EXPECT_NEAR(canvas.draws[1].matrix[0], -1, 0.001);
  EXPECT_NEAR(canvas.draws[2].matrix[0], 1, 0.001);
  auto marker =
      std::unique_ptr<element::SrSVGMarker>(element::SrSVGMarker::Make());
  EXPECT_TRUE(marker->ParseAndSetAttribute("orient", "0.25turn"));
  EXPECT_TRUE(marker->ParseAndSetAttribute("orient", "1.5rad"));
  EXPECT_TRUE(marker->ParseAndSetAttribute("orient", "100grad"));
  EXPECT_FALSE(marker->ParseAndSetAttribute("orient", "NaN"));
  EXPECT_FALSE(marker->ParseAndSetAttribute("orient", "45oops"));
}
TEST(MarkerRendering, InvalidReferencesAndEmptyViewportDrawNothing) {
  auto dom = Parse(
      "<marker id=\"zero\" markerWidth=\"0\"><path d=\"M0 0L3 0\"/></marker>"
      "<marker id=\"negative\" markerHeight=\"-3\"><path d=\"M0 0L3 "
      "0\"/></marker>"
      "<path id=\"wrong\" d=\"M0 0L3 0\"/>"
      "<path d=\"M10 20L30 20\" marker-start=\"url(#missing)\" "
      "marker-mid=\"url(#wrong)\" marker-end=\"url(#zero)\"/>"
      "<path d=\"M10 20L30 20\" marker-end=\"url(#negative)\"/>");
  RecordingCanvas canvas;
  dom->Render(&canvas);
  EXPECT_EQ(canvas.draws.size(), 3u);
}
TEST(MarkerRendering, AngleUnitsRenderFiniteExpectedRotations) {
  struct Case {
    const char* orient;
    double degrees;
  };
  constexpr double pi = 3.14159265358979323846;
  const Case cases[] = {
      {"1e308turn", 0},
      {"-1e308turn", 0},
      {"1e308rad", std::fmod(1e308, 2 * pi) * (180 / pi)},
      {"-1e308rad", std::fmod(-1e308, 2 * pi) * (180 / pi)},
      {"1e308grad", std::fmod(1e308, 400) * 0.9},
      {"1e308deg", std::fmod(1e308, 360)},
      {"1e308", std::fmod(1e308, 360)},
      {"-0.25turn", -90},
      {"-1.5707963267948966rad", -90},
      {"-100grad", -90},
      {"-450deg", -90},
  };
  for (const auto& test : cases) {
    SCOPED_TRACE(test.orient);
    auto dom = Parse(
        "<marker id=\"m\" markerUnits=\"userSpaceOnUse\" overflow=\"visible\" "
        "orient=\"" +
        std::string(test.orient) +
        "\"><path id=\"tip\" d=\"M0 0L3 0\"/></marker>"
        "<path d=\"M10 10L20 10\" marker-end=\"url(#m)\"/>");
    ASSERT_TRUE(dom);
    RecordingCanvas canvas;
    dom->Render(&canvas);
    ASSERT_EQ(canvas.draws.size(), 2u);
    const auto& matrix = canvas.draws[1].matrix;
    for (float value : matrix) {
      EXPECT_TRUE(std::isfinite(value));
    }
    EXPECT_NEAR(matrix[0], std::cos(test.degrees * pi / 180), 0.001);
    EXPECT_NEAR(matrix[1], std::sin(test.degrees * pi / 180), 0.001);
    EXPECT_FLOAT_EQ(matrix[4], 20);
    EXPECT_FLOAT_EQ(matrix[5], 10);
  }
}
TEST(MarkerRendering, InvalidOrientationPreservesPreviousRenderedValue) {
  auto marker =
      std::unique_ptr<element::SrSVGMarker>(element::SrSVGMarker::Make());
  auto tip = std::unique_ptr<element::SrSVGPath>(element::SrSVGPath::Make());
  auto shape = std::unique_ptr<element::SrSVGPath>(element::SrSVGPath::Make());
  ASSERT_TRUE(tip->ParseAndSetAttribute("d", "M0 0L3 0"));
  marker->AppendChild(tip.get());
  ASSERT_TRUE(marker->ParseAndSetAttribute("markerUnits", "userSpaceOnUse"));
  ASSERT_TRUE(shape->ParseAndSetAttribute("d", "M10 10L20 10"));
  shape->ParseAndSetAttribute("marker-start", "url(#m)");
  ASSERT_EQ(shape->markers_[0], std::optional<std::string>("m"));
  element::IDMapper ids{{"m", marker.get()}};
  SrSVGRenderContext context{};
  context.view_box = {0, 0, 200, 100};
  context.id_mapper = &ids;
  SrSVGRenderState state{};
  for (const char* valid : {"-100grad", "auto-start-reverse"}) {
    ASSERT_TRUE(marker->ParseAndSetAttribute("orient", valid));
    RecordingCanvas baseline;
    element::SrSVGMarker::RenderMarkers(
        &baseline, context, *shape, state,
        element::SrSVGMarker::ResolveMarkers(*shape, context));
    ASSERT_EQ(baseline.draws.size(), 1u);
    for (const char* invalid : {"NaN", "Infinity", "1e309turn", "45oops"}) {
      SCOPED_TRACE(invalid);
      EXPECT_FALSE(marker->ParseAndSetAttribute("orient", invalid));
      RecordingCanvas canvas;
      element::SrSVGMarker::RenderMarkers(
          &canvas, context, *shape, state,
          element::SrSVGMarker::ResolveMarkers(*shape, context));
      ASSERT_EQ(canvas.draws.size(), 1u);
      EXPECT_EQ(canvas.draws[0].matrix, baseline.draws[0].matrix);
    }
  }
}
TEST(MarkerRendering, RecursiveMarkerReferencesTerminate) {
  auto dom = Parse(
      "<marker id=\"a\"><path d=\"M0 0L1 0\" marker-end=\"url(#b)\"/></marker>"
      "<marker id=\"b\"><path d=\"M0 0L1 0\" marker-end=\"url(#a)\"/></marker>"
      "<path d=\"M10 20L30 20\" marker-end=\"url(#a)\"/>");
  RecordingCanvas canvas;
  dom->Render(&canvas);
  EXPECT_EQ(canvas.draws.size(), 3u);
  EXPECT_TRUE(canvas.stack.empty());
}

TEST(MarkerRendering, UseReentryKeepsContextPaintsAliveForAllMarkers) {
  for (const char* paint :
       {"fill=\"context-fill\"", "stroke=\"context-stroke\""}) {
    SCOPED_TRACE(paint);
    auto dom = Parse(
        std::string("<marker id=\"m\" overflow=\"visible\" "
                    "markerUnits=\"userSpaceOnUse\"><use href=\"#host\"/>"
                    "</marker><path id=\"host\" d=\"M10 10L20 10L30 10\" ") +
        paint +
        " marker-start=\"url(#m)\" marker-mid=\"url(#m)\" "
        "marker-end=\"url(#m)\"/>");
    ASSERT_TRUE(dom);
    for (int render = 0; render < 2; ++render) {
      RecordingCanvas canvas;
      dom->Render(&canvas);
      ASSERT_EQ(canvas.draws.size(), 4u);
      EXPECT_TRUE(canvas.stack.empty());
      for (size_t i = 1; i < canvas.draws.size(); ++i) {
        EXPECT_FLOAT_EQ(canvas.draws[i].matrix[4], 10.f * i);
        EXPECT_FLOAT_EQ(canvas.draws[i].matrix[5], 10.f);
        if (paint[0] == 'f') {
          EXPECT_EQ(canvas.draws[i].fill_type, SERVAL_PAINT_NONE);
        } else {
          EXPECT_EQ(canvas.draws[i].stroke_type, SERVAL_PAINT_NONE);
        }
      }
    }
  }
}

TEST(MarkerRendering,
     UseReentryDoesNotChangeContextCurrentColorBetweenMarkers) {
  auto dom = Parse(
      "<marker id=\"m\" markerUnits=\"userSpaceOnUse\" overflow=\"visible\" "
      "color=\"blue\"><use href=\"#host\"/>"
      "<path id=\"tip\" d=\"M0 0L3 1\" fill=\"context-fill\" "
      "stroke=\"context-stroke\"/></marker>"
      "<g color=\"red\"><path id=\"host\" d=\"M10 10L20 10\" "
      "fill=\"currentColor\" stroke=\"currentColor\" "
      "marker-start=\"url(#m)\" marker-end=\"url(#m)\"/></g>");
  ASSERT_TRUE(dom);
  for (int render = 0; render < 2; ++render) {
    RecordingCanvas canvas;
    dom->Render(&canvas);
    ASSERT_EQ(canvas.draws.size(), 5u);
    EXPECT_TRUE(canvas.stack.empty());
    EXPECT_EQ(canvas.draws[0].color, NSVG_RGBA(255, 0, 0, 255));
    for (size_t i : {1u, 3u}) {
      EXPECT_EQ(canvas.draws[i].color, NSVG_RGBA(0, 0, 255, 255));
    }
    for (size_t i : {2u, 4u}) {
      EXPECT_EQ(canvas.draws[i].id, "tip");
      EXPECT_EQ(canvas.draws[i].color, NSVG_RGBA(255, 0, 0, 255));
      EXPECT_EQ(canvas.draws[i].stroke_color, NSVG_RGBA(255, 0, 0, 255));
    }
  }
}

class ReentrantShape final : public element::SrSVGShape {
 public:
  ReentrantShape() : SrSVGShape(element::SrSVGTag::kRect) {}
  const SrSVGRenderState& state() const { return render_state_; }
  mutable size_t draws{0};

 protected:
  void onDraw(canvas::SrCanvas* canvas,
              SrSVGRenderContext& context) const override {
    if (++draws != 1) {
      return;
    }
    const SrSVGRenderState outer = render_state_;
    SrSVGPaint nested_fill{};
    nested_fill.type = SERVAL_PAINT_COLOR;
    nested_fill.content.color = {SERVAL_COLOR, NSVG_RGBA(0, 0, 255, 255)};
    SrSVGRenderContext nested_context = context;
    nested_context.context_fill = &nested_fill;
    const_cast<ReentrantShape*>(this)->Render(canvas, nested_context);
    EXPECT_EQ(render_state_.fill, outer.fill);
    EXPECT_EQ(render_state_.stroke_state, outer.stroke_state);
    ASSERT_NE(render_state_.fill, nullptr);
    EXPECT_EQ(render_state_.fill->content.color.color,
              NSVG_RGBA(255, 0, 0, 255));
  }
};

TEST(MarkerRendering, ShapeRestoresEnclosingAndInitialRenderState) {
  ReentrantShape shape;
  shape.ParseAndSetAttribute("fill", "context-fill");
  SrSVGPaint fill{};
  fill.type = SERVAL_PAINT_COLOR;
  fill.content.color = {SERVAL_COLOR, NSVG_RGBA(255, 0, 0, 255)};
  SrSVGRenderContext context{};
  context.view_box = {0, 0, 200, 100};
  context.context_fill = &fill;
  RecordingCanvas canvas;
  shape.Render(&canvas, context);
  EXPECT_EQ(shape.draws, 2u);
  EXPECT_EQ(shape.state().fill, nullptr);
  EXPECT_EQ(shape.state().stroke, nullptr);
  EXPECT_EQ(shape.state().stroke_state, nullptr);
  EXPECT_TRUE(canvas.stack.empty());
}

TEST(MarkerRendering, NonScalingStrokeKeepsMarkerSizeAndPosition) {
  auto dom = Parse(
      "<marker id=\"m\" overflow=\"visible\"><path d=\"M0 0L1 0\"/></marker>"
      "<path transform=\"scale(3,2)\" d=\"M10 10L20 10\" stroke-width=\"4\" "
      "vector-effect=\"non-scaling-stroke\" marker-end=\"url(#m)\"/>");
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 2u);
  EXPECT_NEAR(canvas.draws[1].matrix[0], 4, 0.001);
  EXPECT_NEAR(canvas.draws[1].matrix[3], 4, 0.001);
  EXPECT_NEAR(canvas.draws[1].matrix[4], 60, 0.001);
  EXPECT_NEAR(canvas.draws[1].matrix[5], 20, 0.001);
}
TEST(MarkerRendering, ShapeOpacityCompositesStrokeAndMarkersTogether) {
  auto dom = Parse(
      std::string(kMarker) +
      "<path d=\"M10 10L20 10\" opacity=\"0.5\" marker-end=\"url(#m)\"/>");
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(canvas.opacity_layers.size(), 1u);
  EXPECT_FLOAT_EQ(canvas.opacity_layers[0], 0.5f);
  EXPECT_FLOAT_EQ(canvas.draws[0].opacity, 1.f);
  EXPECT_FLOAT_EQ(canvas.draws[1].opacity, 1.f);
}
TEST(MarkerRendering, LayerFailurePreservesOpacityForNestedMarkerContent) {
  class NoLayerCanvas final : public RecordingCanvas {
   public:
    bool TryBeginOpacityLayer(const SrSVGBox*, float) override { return false; }
  } canvas;
  auto dom = Parse(
      "<marker id=\"inner\">"
      "<path id=\"inner-tip\" d=\"M0 0L2 0L0 2Z\"/></marker>"
      "<marker id=\"outer\">"
      "<path id=\"outer-tip\" d=\"M0 0L2 0L0 2Z\" opacity=\"0.5\" "
      "fill-opacity=\"0.5\" marker-end=\"url(#inner)\"/>"
      "<image href=\"marker.png\" width=\"2\" height=\"2\"/></marker>"
      "<path id=\"source\" d=\"M10 10L20 10\" opacity=\"0.5\" "
      "marker-end=\"url(#outer)\"/>"
      "<path id=\"sibling\" d=\"M20 20L30 20\"/>");
  ASSERT_TRUE(dom);
  dom->Render(&canvas);
  ASSERT_EQ(canvas.draws.size(), 4u);
  EXPECT_EQ(canvas.draws[0].id, "source");
  EXPECT_FLOAT_EQ(canvas.draws[0].opacity, 0.5f);
  EXPECT_EQ(canvas.draws[1].id, "outer-tip");
  EXPECT_FLOAT_EQ(canvas.draws[1].opacity, 0.125f);
  EXPECT_EQ(canvas.draws[2].id, "inner-tip");
  EXPECT_FLOAT_EQ(canvas.draws[2].opacity, 0.25f);
  EXPECT_EQ(canvas.image_opacities, (std::vector<float>{0.5f}));
  EXPECT_EQ(canvas.draws[3].id, "sibling");
  EXPECT_FLOAT_EQ(canvas.draws[3].opacity, 1.f);
}

TEST(MarkerRendering, AnimatedMarkerAttributesRestoreBetweenRenders) {
  auto dom = Parse(
      "<marker id=\"m\" markerUnits=\"userSpaceOnUse\" overflow=\"visible\">"
      "<animate attributeName=\"markerWidth\" values=\"3;6\" dur=\"1s\" "
      "fill=\"freeze\"/><path d=\"M0 0L3 0\"/></marker>"
      "<path d=\"M10 10L20 10\"><set attributeName=\"marker-end\" "
      "to=\"url(#m)\" begin=\"1s\" dur=\"1s\"/></path>");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1.5);
  ASSERT_EQ(canvas.draws.size(), 2u);
  canvas.draws.clear();
  dom->RenderAtTime(&canvas, 0);
  EXPECT_EQ(canvas.draws.size(), 1u);
}
TEST(MarkerRendering, AnimatedLonghandRestoresInlineShorthand) {
  auto dom = Parse(
      std::string(kMarker) +
      "<path d=\"M10 10L20 10\" style=\"marker: url(#m)\">"
      "<set attributeName=\"marker-end\" to=\"none\" begin=\"1s\" dur=\"1s\"/>"
      "</path>");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 0);
  ASSERT_EQ(canvas.draws.size(), 3u);
  canvas.draws.clear();
  dom->RenderAtTime(&canvas, 1.5);
  ASSERT_EQ(canvas.draws.size(), 2u);
  EXPECT_FLOAT_EQ(canvas.draws[1].matrix[4], 10.f);
  canvas.draws.clear();
  dom->RenderAtTime(&canvas, 2.5);
  ASSERT_EQ(canvas.draws.size(), 3u);
  EXPECT_FLOAT_EQ(canvas.draws[2].matrix[4], 20.f);
}

TEST(MarkerRendering, MultipleMarkerEffectsRestoreOriginalLonghands) {
  auto dom = Parse(
      std::string(kMarker) +
      "<path d=\"M10 10L20 10\" marker=\"url(#m)\" marker-end=\"none\">"
      "<set attributeName=\"marker\" to=\"url(#m)\" begin=\"1s\" dur=\"1s\"/>"
      "<set attributeName=\"marker-start\" to=\"none\" begin=\"1s\" "
      "dur=\"1s\"/>"
      "</path>");
  ASSERT_TRUE(dom);
  const double times[]{0, 1.5, 2.5};
  const float marker_x[]{10.f, 20.f, 10.f};
  for (size_t i = 0; i < 3; ++i) {
    SCOPED_TRACE(times[i]);
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, times[i]);
    ASSERT_EQ(canvas.draws.size(), 2u);
    EXPECT_FLOAT_EQ(canvas.draws[1].matrix[4], marker_x[i]);
  }
}

TEST(MarkerRendering, DiscreteToAnimationUsesParsedAndInheritedMarkerBase) {
  const std::string animate =
      "<animate attributeName=\"marker-end\" to=\"none\" "
      "calcMode=\"discrete\" begin=\"1s\" dur=\"2s\"/>";
  auto dom = Parse(
      std::string(kMarker) +
      "<path d=\"M10 10L20 10\" marker-end=\"url(#m)\">" + animate + "</path>" +
      "<path d=\"M30 10L40 10\" "
      "style=\"marker:url(#m);marker-start:none;marker-mid:none\">" +
      animate + "</path><g marker-end=\"url(#m)\"><path d=\"M50 10L60 10\">" +
      animate + "</path></g><defs><path id=\"instance\" d=\"M70 10L80 10\">" +
      animate +
      "</path></defs><use href=\"#instance\" marker-end=\"url(#m)\"/>");
  ASSERT_TRUE(dom);
  for (double seconds : {0.5, 1.25, 2.25, 3.5}) {
    SCOPED_TRACE(seconds);
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, seconds);
    std::vector<float> tips;
    for (const auto& draw : canvas.draws) {
      if (draw.id == "tip") {
        tips.push_back(draw.matrix[4]);
      }
    }
    const std::vector<float> active_tips{20.f, 40.f, 60.f, 80.f};
    EXPECT_EQ(tips, seconds == 2.25 ? std::vector<float>{} : active_tips);
  }
}

TEST(MarkerRendering, DiscreteShorthandAnimationUsesEachLonghandBase) {
  auto dom = Parse(
      std::string(kMarker) +
      "<path d=\"M10 10L20 10\" marker-start=\"url(#m)\" marker-end=\"none\">"
      "<animate attributeName=\"marker\" to=\"url(#m)\" calcMode=\"discrete\" "
      "begin=\"1s\" dur=\"2s\"/></path>");
  ASSERT_TRUE(dom);
  for (double seconds : {0.5, 1.25, 2.25, 3.5}) {
    SCOPED_TRACE(seconds);
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, seconds);
    ASSERT_EQ(canvas.draws.size(), seconds == 2.25 ? 3u : 2u);
    EXPECT_FLOAT_EQ(canvas.draws[1].matrix[4], 10.f);
    if (seconds == 2.25) {
      EXPECT_FLOAT_EQ(canvas.draws[2].matrix[4], 20.f);
    }
  }
}

TEST(MarkerRendering, AnimatedPathMarkersFollowCurrentGeometry) {
  auto dom =
      Parse(std::string(kMarker) +
            "<path d=\"M10 10L20 10\" marker-end=\"url(#m)\">"
            "<animate attributeName=\"d\" values=\"M10 10L20 10;M10 10L80 10\" "
            "dur=\"1s\" fill=\"freeze\"/></path>");
  ASSERT_TRUE(dom);
  const double times[]{0.5, 1, 0};
  const float ends[]{50, 80, 20};
  for (size_t i = 0; i < 3; ++i) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, times[i]);
    ASSERT_EQ(canvas.draws.size(), 2u);
    EXPECT_EQ(canvas.draws[1].id, "tip");
    EXPECT_FLOAT_EQ(canvas.draws[1].matrix[4], ends[i]);
    EXPECT_TRUE(canvas.stack.empty());
  }
}
}  // namespace
}  // namespace serval::svg

namespace serval::svg::canvas {
std::unique_ptr<ParagraphFactory> CreateParagraphFactoryFactory(
    const SrCanvas*) {
  return std::make_unique<RecordingParagraphFactory>();
}
}  // namespace serval::svg::canvas
