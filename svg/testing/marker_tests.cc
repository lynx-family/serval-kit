// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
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
    return std::make_unique<TestPath>(*this);
  }
  void AddPath(canvas::Path*) override {}
  void SetFillType(SrSVGFillRule rule) override { fill_rule = rule; }
  SrSVGFillRule fill_rule = SR_SVG_FILL;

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
  SrSVGFillRule fill_rule;
};
class RecordingCanvas : public canvas::SrCanvas {
 public:
  std::vector<Draw> draws;
  std::vector<SrSVGBox> clips;
  std::vector<float> opacity_layers;
  std::vector<float> image_opacities;
  std::vector<float> text_x, text_y;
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
         stroke ? stroke->stroke_dash_offset : 0.f, std::move(dash_array),
         state.fill_rule});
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
  std::vector<canvas::TextRunStyle> styles;
  void Layout(float) override {}
  void Draw(canvas::SrCanvas* canvas, float x, float y) override {
    auto* recording = static_cast<RecordingCanvas*>(canvas);
    recording->text_x.push_back(x);
    recording->text_y.push_back(y);
    for (const auto& style : styles) {
      recording->font_sizes.push_back(style.font_size);
      recording->text_colors.push_back(style.color);
    }
  }
};

class RecordingParagraphFactory : public canvas::ParagraphFactory {
 public:
  void AddRun(const std::string&, const canvas::TextRunStyle& style) override {
    paragraph_->styles.push_back(style);
  }
  void SetParagraphStyle(SrParagraphStyle&&) override {}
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
  void DrawCircle(const char*, float x, float y, float r,
                  const SrSVGRenderState&) override {
    cx = x;
    cy = y;
    radius = r;
  }
  float cx = -1;
  float cy = -1;
  float radius = -1;
};

TEST(SVGDOMUpdates, FlushMergesAnimationSetsAndResetsInEitherOrder) {
  for (bool reset_first : {true, false}) {
    auto dom = Parse(R"(<circle cx="5" r="2">
        <animate id="a" attributeName="cx" values="10;30" dur="2s"/>
        </circle>)");
    ASSERT_TRUE(dom);
    auto* a = dom->GetElementById("a");
    auto sample = [&] {
      SampledCircleCanvas canvas;
      dom->RenderAtTime(&canvas, 1);
      return canvas.cx;
    };
    EXPECT_FLOAT_EQ(20, sample());
    auto update = dom->BeginUpdate();
    if (reset_first)
      ASSERT_TRUE(dom->RemoveAttribute(a, "values"));
    ASSERT_TRUE(
        dom->SetAnimationAttributes(a, {{"from", "80"}, {"to", "100"}}));
    if (!reset_first)
      ASSERT_TRUE(dom->RemoveAttribute(a, "values"));
    ASSERT_TRUE(update.Commit());
    EXPECT_EQ(a, dom->GetElementById("a"));
    EXPECT_FLOAT_EQ(90, sample());
    EXPECT_FALSE(dom->SetAttribute(a, "values", ""));
    EXPECT_FLOAT_EQ(90, sample());
    {
      auto resets = dom->BeginUpdate();
      ASSERT_TRUE(dom->RemoveAttribute(a, "dur"));
    }
    EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
    // Removing dur holds the first value until a finite duration is set.
    EXPECT_FLOAT_EQ(80, sample());
    ASSERT_TRUE(dom->SetAttribute(a, "dur", "2s"));
    EXPECT_FLOAT_EQ(90, sample());
    ASSERT_TRUE(dom->RemoveAttribute(a, "attributeName"));
    EXPECT_FLOAT_EQ(5, sample());
    ASSERT_TRUE(dom->SetAttribute(a, "attributeName", "cx"));
    EXPECT_FLOAT_EQ(90, sample());
  }
}

TEST(SVGDOMUpdates, ConsecutiveFlushesCanCompleteADormantTrack) {
  auto dom = Parse(R"(<circle id="c" cx="5" r="4">
    <animate id="a" attributeName="cx" values="0;100" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto reset = dom->BeginUpdate();
  ASSERT_TRUE(dom->RemoveAttribute(a, "values"));
  ASSERT_TRUE(dom->RemoveAttribute(a, "dur"));
  ASSERT_TRUE(reset.Commit());
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());

  auto timing = dom->BeginUpdate();
  ASSERT_TRUE(dom->SetAttribute(a, "dur", "4s"));
  ASSERT_TRUE(timing.Commit());
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  auto values = dom->BeginUpdate();
  ASSERT_TRUE(dom->SetAttribute(a, "values", "10;30"));
  ASSERT_TRUE(values.Commit());
  EXPECT_DOUBLE_EQ(4, dom->AnimationTimelineEndSeconds());

  // A reset cannot hide an incompatible target or malformed endpoint.
  for (const auto& [name, value] : parser::SrSVGDOM::AnimationAttributes{
           {"attributeName", "width"}, {"values", "1;bad"}}) {
    auto bad = dom->BeginUpdate();
    ASSERT_TRUE(dom->RemoveAttribute(a, "dur"));
    ASSERT_TRUE(dom->SetAttribute(a, name.c_str(), value.c_str()));
    EXPECT_FALSE(bad.Commit());
    EXPECT_DOUBLE_EQ(4, dom->AnimationTimelineEndSeconds());
  }
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 2);
  EXPECT_FLOAT_EQ(20, canvas.cx);
}

TEST(SVGDOMUpdates, MissingKeysSuspendAnEffectUntilTheNextFlush) {
  auto dom = Parse(R"(<circle cx="5" r="4">
      <animate id="a" attributeName="cx" values="10;30" dur="2s"
        calcMode="spline" keySplines="0 0 1 1"/>
      </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto suspend = dom->BeginUpdate();
  ASSERT_TRUE(dom->RemoveAttribute(a, "keySplines"));
  ASSERT_TRUE(dom->SetAttribute(a, "dur", "4s"));
  ASSERT_TRUE(suspend.Commit());
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 2);
  EXPECT_FLOAT_EQ(5, canvas.cx);

  auto restore = dom->BeginUpdate();
  ASSERT_TRUE(dom->SetAttribute(a, "keySplines", "0 0 1 1"));
  ASSERT_TRUE(restore.Commit());
  EXPECT_DOUBLE_EQ(4, dom->AnimationTimelineEndSeconds());
  dom->RenderAtTime(&canvas, 2);
  EXPECT_NEAR(20, canvas.cx, .01f);
}

TEST(SVGDOMUpdates, ResetOnlyClearsTimingListsAndTheirValidity) {
  auto dom = Parse(R"(<circle cx="5" r="2"><animate id="a" attributeName="cx"
      values="1;3" dur="2s" keyTimes="bad" begin="1s" repeatCount="5"
      repeatDur="4s" min="3s" max="4s" end="4s" fill="freeze"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  auto reset = dom->BeginUpdate();
  for (const auto* name : {"keyTimes", "repeatCount", "repeatDur", "min", "max",
                           "begin", "end", "fill"})
    ASSERT_TRUE(dom->RemoveAttribute(a, name));
  ASSERT_TRUE(reset.Commit());
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(2, canvas.cx);
  dom->RenderAtTime(&canvas, 3);
  EXPECT_FLOAT_EQ(5, canvas.cx);
  ASSERT_TRUE(dom->RemoveAttribute(a, "values"));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  EXPECT_FALSE(dom->RemoveAttribute(a, "unknown"));
  ASSERT_TRUE(dom->SetAttribute(a, "values", "20;40"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(30, canvas.cx);
}

TEST(SVGDOMUpdates, FlushValidatesEachTrackOnceAgainstItsFinalDeclarations) {
  auto dom = Parse(R"(<circle id="c" r="2" cx="5"><animate id="a"
      attributeName="fill" values="red;blue" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto good = dom->BeginUpdate();
  ASSERT_TRUE(dom->SetAttribute(a, "values", "red;bad"));
  ASSERT_TRUE(dom->SetAttribute(a, "values", "10;30"));
  ASSERT_TRUE(dom->SetAttribute(a, "attributeName", "cx"));
  ASSERT_TRUE(good.Commit());
  for (const auto* bad : {"bad", "red"}) {
    auto update = dom->BeginUpdate();
    ASSERT_TRUE(dom->RemoveAttribute(a, "values"));
    ASSERT_TRUE(dom->SetAttribute(a, "dur", "4s"));
    ASSERT_TRUE(dom->SetAttribute(a, "to", bad));
    ASSERT_TRUE(dom->SetAttribute(a, "href", "#absent"));
    EXPECT_FALSE(update.Commit());
    EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
    SampledCircleCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    EXPECT_FLOAT_EQ(20, canvas.cx);
  }
  auto remove = dom->BeginUpdate();
  ASSERT_TRUE(dom->SetAttribute(a, "dur", "4s"));
  ASSERT_TRUE(dom->RemoveChild(dom->GetElementById("c")));
  ASSERT_TRUE(dom->RemoveChild(a));
  ASSERT_TRUE(remove.Commit());
  EXPECT_FALSE(dom->HasAnimations());
}

TEST(SVGDOMUpdates, OnlyCommittedBindingGapsSuspendPlayback) {
  for (bool split : {false, true}) {
    for (bool href_first : {false, true}) {
      auto dom = Parse(R"(<circle id="c" cx="5" r="4"/>
          <animate id="a" href="#c" attributeName="cx" values="0;100" dur="10s"/>)");
      ASSERT_TRUE(dom);
      auto* c = dom->GetElementById("c");
      auto* a = dom->GetElementById("a");
      auto* live = dom.get();
      renderer::SrSVGAnimatedRenderer renderer;
      renderer.SetDOM(std::move(dom));
      renderer.StartAnimationAtTimeSeconds(0);
      ASSERT_TRUE(renderer.OnFrameTimeSeconds(1));
      auto edit = [&](bool href) {
        return href ? live->SetAttribute(a, "href", "#renamed")
                    : live->SetAttribute(c, "id", "renamed");
      };
      auto flush = live->BeginUpdate();
      ASSERT_TRUE(edit(href_first));
      if (split)
        ASSERT_TRUE(flush.Commit());
      auto inner = live->BeginUpdate();
      ASSERT_TRUE(edit(!href_first));
      ASSERT_TRUE(inner.Commit());
      if (!split)
        ASSERT_TRUE(flush.Commit());
      ASSERT_TRUE(renderer.OnFrameTimeSeconds(1.25));
      EXPECT_DOUBLE_EQ(split ? 1 : 1.25, renderer.CurrentAnimationSeconds());
      SampledCircleCanvas canvas;
      renderer.Render(&canvas);
      EXPECT_FLOAT_EQ(split ? 10 : 12.5, canvas.cx);
      ASSERT_TRUE(renderer.OnFrameTimeSeconds(1.5));
      EXPECT_DOUBLE_EQ(split ? 1.25 : 1.5, renderer.CurrentAnimationSeconds());
    }
  }
}

TEST(SVGDOMUpdates, SharedClockKeepsStartAndStopAcrossUnboundFlushes) {
  renderer::SrSVGPlaybackState state;
  auto dom = Parse(R"(<circle id="c" r="4"/>
      <animate id="a" href="#later" attributeName="cx" values="0;100" dur="10s"/>)");
  ASSERT_TRUE(dom);
  dom->AttachPlaybackState(state);
  state.StartAtTimeSeconds(0);
  EXPECT_FALSE(state.NeedsAnimationFrame());
  auto* c = dom->GetElementById("c");
  ASSERT_TRUE(dom->SetAttribute(c, "id", "later"));
  ASSERT_TRUE(state.NeedsAnimationFrame());
  ASSERT_TRUE(state.OnFrameTimeSeconds(3));
  EXPECT_DOUBLE_EQ(0, state.CurrentSeconds());
  ASSERT_TRUE(state.OnFrameTimeSeconds(4));
  EXPECT_DOUBLE_EQ(1, state.CurrentSeconds());
  ASSERT_TRUE(dom->RemoveAttribute(c, "id"));
  state.Stop();
  ASSERT_TRUE(dom->SetAttribute(c, "id", "later"));
  EXPECT_FALSE(state.NeedsAnimationFrame());
  EXPECT_FALSE(state.OnFrameTimeSeconds(8));
  EXPECT_DOUBLE_EQ(1, state.CurrentSeconds());
}

TEST(SVGDOMUpdates, ResetEveryDeclarationAndRebuildTheSameTrack) {
  auto dom = Parse(R"(<circle id="c" cx="5" r="2"><animate id="a"
      href="#c" xlink:href="#missing" attributeName="cx" from="2" to="6"
      by="12" values="10;30" dur="1s" repeatCount="indefinite"
      keyTimes="0;1" calcMode="spline" keySplines=".2 .5 .6 .9"
      fill="freeze" additive="sum" accumulate="sum" restart="never"/>
      </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  ASSERT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  auto reset = dom->BeginUpdate();
  for (const char* key :
       {"attributeName", "from",       "to",          "by",        "values",
        "keyTimes",      "keyPoints",  "keySplines",  "calcMode",  "additive",
        "accumulate",    "fill",       "type",        "path",      "rotate",
        "href",          "xlink:href", "begin",       "end",       "min",
        "max",           "dur",        "repeatCount", "repeatDur", "restart"})
    ASSERT_TRUE(dom->RemoveAttribute(a, key));
  ASSERT_TRUE(reset.Commit());
  EXPECT_EQ(a, dom->GetElementById("a"));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas sample;
  dom->RenderAtTime(&sample, 1);
  EXPECT_FLOAT_EQ(5, sample.cx);
  auto rebuild = dom->BeginUpdate();
  ASSERT_TRUE(dom->SetAttribute(a, "values", "20;60"));
  ASSERT_TRUE(dom->SetAttribute(a, "dur", "2s"));
  ASSERT_TRUE(dom->SetAttribute(a, "begin", "0;1"));
  ASSERT_TRUE(dom->SetAttribute(a, "attributeName", "cx"));
  ASSERT_TRUE(rebuild.Commit());
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
  dom->RenderAtTime(&sample, 1.5);
  EXPECT_FLOAT_EQ(30, sample.cx);
  dom->RenderAtTime(&sample, 4);
  EXPECT_FLOAT_EQ(5, sample.cx);
}

TEST(SVGDOMUpdates, FlushCanReplaceATargetAndDiscardOnlyTheInvalidTrack) {
  auto dom = Parse(R"(<circle id="c" r="3">
    <animate id="old" attributeName="cy" values="10;30" dur="1s"/></circle>
    <animate id="x" href="#c" attributeName="cx" values="0;100" dur="10s"/>
    <animate id="y" href="#c" attributeName="cy" values="20;60" dur="10s"/>)");
  ASSERT_TRUE(dom);
  auto* live = dom.get();
  renderer::SrSVGAnimatedRenderer renderer;
  renderer.SetDOM(std::move(dom));
  renderer.StartAnimationAtTimeSeconds(0);
  ASSERT_TRUE(renderer.OnFrameTimeSeconds(1));
  auto* old = live->GetElementById("old");
  auto* x = live->GetElementById("x");
  auto* y = live->GetElementById("y");
  auto update = live->BeginUpdate();
  ASSERT_TRUE(live->SetAttribute(old, "dur", "20s"));
  ASSERT_TRUE(live->RemoveChild(live->GetElementById("c")));
  ASSERT_TRUE(live->RemoveChild(old));
  auto replacement = live->CreateElement("circle", "c");
  auto* c = replacement.get();
  ASSERT_TRUE(live->InsertBefore(live->Root(), replacement));
  ASSERT_TRUE(live->SetAttribute(c, "r", "5"));
  ASSERT_TRUE(live->SetAttribute(x, "values", "0;200"));
  ASSERT_TRUE(live->SetAttribute(y, "values", "bad;bad"));
  ASSERT_TRUE(live->SetAttribute(y, "dur", "40s"));
  EXPECT_FALSE(update.Commit());
  EXPECT_DOUBLE_EQ(10, renderer.AnimationTimelineEndSeconds());
  ASSERT_TRUE(renderer.OnFrameTimeSeconds(1.25));
  SampledCircleCanvas sample;
  renderer.Render(&sample);
  EXPECT_FLOAT_EQ(25, sample.cx);
  EXPECT_FLOAT_EQ(25, sample.cy);
}

TEST(SVGDOMUpdates, ResetMotionPathAndTransformTypeRetiresOldSamples) {
  auto dom = Parse(R"(<circle r="4"><animateMotion id="m" dur="2s"
      path="M0 0 L80 0" rotate="90"/>
      <animateTransform id="t" type="scale" from="1" to="3"
      dur="2s" additive="sum"/></circle>)");
  ASSERT_TRUE(dom);
  auto* m = dom->GetElementById("m");
  auto* t = dom->GetElementById("t");
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_NEAR(40, canvas.draws[0].matrix[4], .001f);
  EXPECT_NEAR(2, canvas.draws[0].matrix[1], .001f);
  auto update = dom->BeginUpdate();
  ASSERT_TRUE(dom->RemoveAttribute(m, "path"));
  ASSERT_TRUE(dom->RemoveAttribute(m, "rotate"));
  ASSERT_TRUE(dom->RemoveAttribute(t, "type"));
  ASSERT_TRUE(update.Commit());
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_FLOAT_EQ(1, canvas.draws[1].matrix[0]);
  EXPECT_FLOAT_EQ(2, canvas.draws[1].matrix[4]);
  ASSERT_TRUE(dom->SetAttribute(m, "path", "M0 0 L0 60"));
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_FLOAT_EQ(2, canvas.draws[2].matrix[4]);
  EXPECT_FLOAT_EQ(30, canvas.draws[2].matrix[5]);
}

TEST(SVGDOMUpdates, TransformShorthandUsesTheSameComponentsAsExplicitValues) {
  const struct {
    const char* attributes;
    std::array<float, 6> midpoint;
  } cases[] = {
      {R"(type="translate" from="10 5" by="40")", {1, 0, 0, 1, 30, 5}},
      {R"(type="translate" from="10" by="40 6")", {1, 0, 0, 1, 30, 3}},
      {R"(type="scale" from="1 2" by="2")", {2, 0, 0, 3, 0, 0}},
      {R"(type="rotate" from="0 10 5" by="180")", {0, 1, -1, 0, 15, -5}},
      {R"(type="translate" from="10 6" to="50")", {1, 0, 0, 1, 30, 3}},
      {R"(type="scale" values="1;3 5")", {2, 0, 0, 3, 0, 0}},
      {R"(type="translate" values="0;10 0;40" calcMode="paced")",
       {1, 0, 0, 1, 20, 0}},
      {R"(type="translate" to="50")", {1, 0, 0, 1, 30, 3}},
  };
  for (const auto& entry : cases) {
    SCOPED_TRACE(entry.attributes);
    auto dom =
        Parse(std::string(R"svg(<circle r="4" transform="translate(10 6)">
      <animateTransform attributeName="transform" dur="2s" )svg") +
              entry.attributes + "/></circle>");
    ASSERT_TRUE(dom);
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    dom->RenderAtTime(&canvas, 2);
    dom->Render(&canvas);
    ASSERT_EQ(3u, canvas.draws.size());
    for (size_t i = 0; i < entry.midpoint.size(); ++i)
      EXPECT_NEAR(entry.midpoint[i], canvas.draws[0].matrix[i], .001f);
    EXPECT_FLOAT_EQ(10, canvas.draws[1].matrix[4]);
    EXPECT_FLOAT_EQ(6, canvas.draws[1].matrix[5]);
    EXPECT_EQ(canvas.draws[1].matrix, canvas.draws[2].matrix);
  }
}

TEST(SVGDOMUpdates, TransformEditsResolveShorthandAgainstTheFinalType) {
  auto dom = Parse(R"(<circle r="4"><animateTransform id="t" type="translate"
    from="10 5" by="40 0" dur="2s" fill="freeze"/></circle>)");
  ASSERT_TRUE(dom);
  auto* t = dom->GetElementById("t");
  auto check = [&](double time, float x, float y) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, time);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_FLOAT_EQ(x, canvas.draws[0].matrix[4]);
    EXPECT_FLOAT_EQ(y, canvas.draws[0].matrix[5]);
  };
  check(1, 30, 5);
  ASSERT_TRUE(dom->SetAttribute(t, "by", "40"));
  check(1, 30, 5);
  check(3, 50, 5);
  auto update = dom->BeginUpdate();
  ASSERT_TRUE(dom->SetAttribute(t, "from", "1 2"));
  ASSERT_TRUE(dom->SetAttribute(t, "type", "scale"));
  ASSERT_TRUE(dom->SetAttribute(t, "by", "2"));
  ASSERT_TRUE(update.Commit());
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(2, canvas.draws[0].matrix[0]);
  EXPECT_FLOAT_EQ(3, canvas.draws[0].matrix[3]);
  ASSERT_TRUE(dom->RemoveAttribute(t, "type"));
  check(1, 2, 2);
  ASSERT_TRUE(dom->SetAnimationAttributes(
      t, {{"type", "translate"}, {"from", "10"}, {"by", "40 6"}}));
  EXPECT_FALSE(dom->SetAttribute(t, "by", "40 6 3"));
  check(1, 30, 3);
  ASSERT_TRUE(dom->SetAnimationAttributes(
      t, {{"repeatCount", "2"}, {"accumulate", "sum"}}));
  check(3, 80, 9);
  ASSERT_TRUE(dom->RemoveAttribute(t, "by"));
  check(1, 10, 0);
}

TEST(SVGDOMUpdates, InlineFillWinsInEitherOrderAndStrokeFieldsAreInherited) {
  auto dom = Parse(R"(<g stroke-linecap="round" stroke-dasharray="2 4">
      <circle id="a" r="3" stroke="black" style="fill:blue" fill="red"/>
      <circle id="b" r="3" stroke="black" fill="red" style="fill:blue"/>
      </g>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[0].color);
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[1].color);
  EXPECT_EQ(SR_SVG_STROKE_CAP_ROUND, canvas.draws[0].stroke_cap);
  EXPECT_EQ((std::vector<float>{2, 4}), canvas.draws[0].stroke_dash_array);
  auto* a = dom->GetElementById("a");
  ASSERT_TRUE(dom->SetAttribute(a, "stroke-linecap", "square"));
  dom->Render(&canvas);
  ASSERT_TRUE(dom->RemoveAttribute(a, "stroke-linecap"));
  dom->Render(&canvas);
  ASSERT_EQ(6u, canvas.draws.size());
  EXPECT_EQ(SR_SVG_STROKE_CAP_SQUARE, canvas.draws[2].stroke_cap);
  EXPECT_EQ(SR_SVG_STROKE_CAP_ROUND, canvas.draws[4].stroke_cap);
}

TEST(SVGDOMUpdates,
     FloodCurrentColorFollowsDefinitionAndRestoresAfterSampling) {
  auto dom = Parse(R"svg(<defs><filter id="f" color="red">
      <set attributeName="color" to="blue" dur="1s"/>
      <feFlood id="flood" flood-color="currentColor"/>
    </filter></defs>
    <rect width="40" height="20" color="purple" filter="url(#f)"/>)svg");
  ASSERT_TRUE(dom);
  struct Models : RecordingCanvas {
    std::vector<uint32_t> colors;
    bool SupportsFilters() const override { return true; }
    bool SupportsFilterModel(const canvas::SrFilterModel&) const override {
      return true;
    }
    bool TryBeginFilterLayer(const SrSVGBox*,
                             const canvas::SrFilterModel& model) override {
      if (!model.primitives.empty())
        colors.push_back(model.primitives.front().flood_color);
      return false;
    }
  } canvas;
  const auto red = NSVG_RGB(255, 0, 0);
  const auto blue = NSVG_RGB(0, 0, 255);
  const auto green = NSVG_RGB(0, 128, 0);
  auto* flood = dom->GetElementById("flood");
  auto* filter = dom->GetElementById("f");
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, .5);
  dom->Render(&canvas);
  ASSERT_TRUE(dom->SetAttribute(filter, "color", "green"));
  dom->Render(&canvas);
  ASSERT_TRUE(dom->SetAttribute(flood, "color", "red"));
  dom->RenderAtTime(&canvas, .5);
  ASSERT_TRUE(dom->RemoveAttribute(flood, "color"));
  ASSERT_TRUE(dom->RemoveAttribute(filter, "color"));
  dom->SetDefaultColor(blue);
  dom->Render(&canvas);
  ASSERT_TRUE(dom->SetAttribute(flood, "flood-color", "green"));
  dom->Render(&canvas);
  ASSERT_TRUE(dom->SetAttribute(flood, "flood-color", "currentColor"));
  dom->Render(&canvas);
  ASSERT_TRUE(dom->RemoveAttribute(flood, "flood-color"));
  dom->Render(&canvas);
  EXPECT_EQ((std::vector<uint32_t>{red, blue, red, green, red, blue, green,
                                   blue, NSVG_RGB(0, 0, 0)}),
            canvas.colors);

  // The base and an explicit endpoint both use the live color during
  // interpolation. Neither sample may replace the authored paint.
  auto track = dom->CreateElement("animate", "tint");
  auto* tint = track.get();
  ASSERT_TRUE(dom->InsertBefore(flood, track));
  ASSERT_TRUE(dom->SetAttribute(flood, "flood-color", "currentColor"));
  ASSERT_TRUE(dom->SetAnimationAttributes(
      tint, {{"attributeName", "flood-color"}, {"to", "red"}, {"dur", "2s"}}));
  canvas.colors.clear();
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_TRUE(dom->SetAnimationAttributes(
      tint, {{"from", "red"}, {"to", "currentColor"}}));
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  const auto purple = NSVG_RGB(128, 0, 128);
  EXPECT_EQ((std::vector<uint32_t>{purple, blue, purple, blue}), canvas.colors);
}

TEST(SVGDOMUpdates, FillOnlyShapesKeepLiveStrokeStateAcrossReparenting) {
  auto dom = Parse(R"(<g id="g" stroke-linecap="round" stroke-dasharray="4 2">
    <g><circle id="shape" r="3"/></g></g>
    <g id="other" stroke-linecap="square" stroke-dashoffset="2">
      <set attributeName="stroke-dashoffset" to="8" dur="1s"/>
    </g>)");
  ASSERT_TRUE(dom);
  struct Strokes : RecordingCanvas {
    void DrawCircle(const char* id, float, float, float,
                    const SrSVGRenderState& state) override {
      ASSERT_NE(nullptr, state.stroke_state);
      Record(id, state);
    }
  } canvas;
  auto* shape = dom->GetElementById("shape");
  auto* other = dom->GetElementById("other");
  dom->Render(&canvas);
  ASSERT_TRUE(dom->MoveBefore(other, shape));
  dom->RenderAtTime(&canvas, .5);
  ASSERT_TRUE(dom->SetAttribute(other, "stroke", "red"));
  dom->Render(&canvas);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_EQ(SERVAL_PAINT_NONE, canvas.draws[0].stroke_type);
  EXPECT_EQ(SR_SVG_STROKE_CAP_ROUND, canvas.draws[0].stroke_cap);
  EXPECT_EQ((std::vector<float>{4, 2}), canvas.draws[0].stroke_dash_array);
  EXPECT_EQ(SERVAL_PAINT_NONE, canvas.draws[1].stroke_type);
  EXPECT_EQ(SR_SVG_STROKE_CAP_SQUARE, canvas.draws[1].stroke_cap);
  EXPECT_TRUE(canvas.draws[1].stroke_dash_array.empty());
  EXPECT_FLOAT_EQ(8, canvas.draws[1].stroke_dash_offset);
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[2].stroke_color);
  EXPECT_FLOAT_EQ(2, canvas.draws[2].stroke_dash_offset);
}

TEST(SVGDOMUpdates, UseEffectInheritanceDoesNotLeakBetweenInstances) {
  auto dom = Parse(R"svg(<defs>
    <clipPath id="clip"><rect width="20" height="20"/></clipPath>
    <mask id="mask" maskUnits="userSpaceOnUse" width="20" height="20">
      <rect width="10" height="20" fill="white"/>
    </mask><rect id="shape" width="20" height="20"/>
    </defs><g id="g" clip-path="url(#clip)" mask="url(#mask)">
      <g><use href="#shape"/></g>
    </g><use href="#shape"/>)svg");
  ASSERT_TRUE(dom);
  struct Effects : RecordingCanvas {
    std::vector<size_t> clip_counts, mask_counts;
    size_t masks = 0;
    bool TryBeginMaskLayer(const SrSVGBox*, bool) override {
      ++masks;
      return false;
    }
    void DrawRect(const char*, float, float, float, float, float, float,
                  const SrSVGRenderState&) override {
      clip_counts.push_back(clips.size());
      mask_counts.push_back(masks);
    }
  };
  auto check = [&](bool clip, bool mask) {
    Effects canvas;
    dom->Render(&canvas);
    ASSERT_EQ(2u, canvas.clip_counts.size());
    EXPECT_EQ(clip ? 1u : 0u, canvas.clip_counts[0]);
    EXPECT_EQ(mask ? 1u : 0u, canvas.mask_counts[0]);
    EXPECT_EQ(canvas.clip_counts[0], canvas.clip_counts[1]);
    EXPECT_EQ(canvas.mask_counts[0], canvas.mask_counts[1]);
  };
  auto* g = dom->GetElementById("g");
  check(true, true);
  ASSERT_TRUE(dom->RemoveAttribute(g, "clip-path"));
  check(false, true);
  ASSERT_TRUE(dom->RemoveAttribute(g, "mask"));
  check(false, false);
}

TEST(SVGDOMUpdates, StrokeAnimationAndRenderingUseTheSameParent) {
  auto dom = Parse(R"(<g id="g" stroke-miterlimit="10"><g>
    <circle id="c" r="3" stroke="red" stroke-dasharray="4 6">
      <animate attributeName="stroke-dashoffset" begin=".5s" to="24" dur="1s"/>
      <animate attributeName="stroke-miterlimit" begin=".5s" to="24" dur="1s"/>
    </circle></g></g>)");
  ASSERT_TRUE(dom);
  auto check = [&](float offset, float limit) {
    RecordingCanvas canvas;
    for (double t : {0., .5, 1., 1.5})
      dom->RenderAtTime(&canvas, t);
    dom->Render(&canvas);
    ASSERT_EQ(5u, canvas.draws.size());
    for (size_t i = 0; i < canvas.draws.size(); ++i) {
      const auto& draw = canvas.draws[i];
      EXPECT_FLOAT_EQ(i == 2 ? (offset + 24) / 2 : offset,
                      draw.stroke_dash_offset);
      EXPECT_FLOAT_EQ(i == 2 ? (limit + 24) / 2 : limit,
                      draw.stroke_miter_limit);
    }
  };
  auto* g = dom->GetElementById("g");
  auto* c = dom->GetElementById("c");
  ASSERT_TRUE(dom->SetAttribute(g, "stroke-dashoffset", "12"));
  check(12, 10);
  ASSERT_TRUE(dom->SetAttribute(c, "stroke-dashoffset", "0"));
  check(0, 10);
  ASSERT_TRUE(dom->RemoveAttribute(c, "stroke-dashoffset"));
  ASSERT_TRUE(dom->RemoveAttribute(g, "stroke-miterlimit"));
  check(12, 4);
  ASSERT_TRUE(dom->MoveBefore(dom->Root(), c));
  check(0, 4);
}

TEST(SVGDOMUpdates, UseSuppliesOnlyUnspecifiedStrokeProperties) {
  auto dom = Parse(R"(<defs><g stroke-linejoin="round">
    <path id="p" stroke="red" d="M0 0L10 10" stroke-dasharray="none"
          stroke-linecap="round"/></g></defs>
    <g stroke-dasharray="4 2" stroke-linejoin="bevel">
      <use id="u" href="#p" stroke-linecap="square"/>
    </g><use href="#p"/>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->Render(&canvas);
  auto* p = dom->GetElementById("p");
  ASSERT_TRUE(dom->RemoveAttribute(p, "stroke-dasharray"));
  ASSERT_TRUE(dom->RemoveAttribute(p, "stroke-linecap"));
  dom->Render(&canvas);
  ASSERT_EQ(4u, canvas.draws.size());
  EXPECT_EQ(SR_SVG_STROKE_CAP_ROUND, canvas.draws[0].stroke_cap);
  EXPECT_EQ(SR_SVG_STROKE_JOIN_BEVEL, canvas.draws[0].stroke_join);
  EXPECT_TRUE(canvas.draws[0].stroke_dash_array.empty());
  EXPECT_EQ(SR_SVG_STROKE_CAP_SQUARE, canvas.draws[2].stroke_cap);
  EXPECT_EQ((std::vector<float>{4, 2}), canvas.draws[2].stroke_dash_array);
  EXPECT_EQ(SR_SVG_STROKE_CAP_BUTT, canvas.draws[3].stroke_cap);
  EXPECT_EQ(SR_SVG_STROKE_JOIN_MITER, canvas.draws[3].stroke_join);
  EXPECT_TRUE(canvas.draws[3].stroke_dash_array.empty());
}

TEST(SVGDOMUpdates, ContentKeepsMinDurationAndMotionComposition) {
  auto dom = Parse(R"svg(<circle r="3" transform="rotate(90)">
    <animateMotion path="M0 0L20 0" dur="2s"/>
    <animate attributeName="opacity" values="0;1" dur="2s" min="4s"/>
    </circle>)svg");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->RenderAtTime(&canvas, 3);
  dom->Render(&canvas);
  ASSERT_EQ(3u, canvas.draws.size());
  // Motion translates the already rotated element in its parent space.
  EXPECT_NEAR(10, canvas.draws[0].matrix[4], .001f);
  EXPECT_NEAR(0, canvas.draws[0].matrix[5], .001f);
  EXPECT_FLOAT_EQ(.5f, canvas.draws[0].opacity);
  EXPECT_FLOAT_EQ(1, canvas.draws[1].opacity);
  EXPECT_FLOAT_EQ(1, canvas.draws[2].opacity);
}

TEST(SVGDOMUpdates, MotionComposesAfterTransformRegardlessOfTrackPriority) {
  auto dom = Parse(R"svg(<circle id="c" cx="20" r="4" transform="translate(8)">
    <animateTransform id="t" attributeName="transform" type="translate"
        from="0 0" to="80 0" dur="4s" begin="1s"/>
    <animateMotion id="m" from="0 0" to="80 0" dur="4s"/>
    </circle>)svg");
  ASSERT_TRUE(dom);
  auto* c = dom->GetElementById("c");
  auto* t = dom->GetElementById("t");
  auto* m = dom->GetElementById("m");
  auto check = [&](double seconds, float dx) {
    RecordingCanvas canvas;
    if (seconds < 0)
      dom->Render(&canvas);
    else
      dom->RenderAtTime(&canvas, seconds);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_FLOAT_EQ(dx, canvas.draws[0].matrix[4]);
  };
  check(2, 60);
  ASSERT_TRUE(dom->MoveBefore(c, m, t));
  check(2, 60);
  ASSERT_TRUE(dom->SetAttribute(t, "begin", "0s"));
  check(2, 80);
  ASSERT_TRUE(dom->SetAttribute(t, "begin", "1s"));
  check(2, 60);
  check(.5, 18);
  check(4, 60);
  check(-1, 8);
  ASSERT_TRUE(dom->SetAttribute(c, "transform", "translate(12)"));
  ASSERT_TRUE(dom->SetAttribute(t, "additive", "sum"));
  check(2, 72);
  ASSERT_TRUE(dom->RemoveChild(m));
  check(2, 32);
  check(-1, 12);
}

TEST(SVGDOMUpdates, MotionReplaceAndSumOnlyAffectOtherMotionTracks) {
  auto dom = Parse(R"svg(<circle id="c" r="4" transform="translate(7)">
    <animateMotion id="a" from="0 0" to="80 0" dur="4s"/>
    <animateMotion id="b" from="0 0" to="80 0" begin="1s" dur="4s"/>
    </circle>)svg");
  ASSERT_TRUE(dom);
  auto* b = dom->GetElementById("b");
  auto check = [&](double time, float x) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, time);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_FLOAT_EQ(x, canvas.draws[0].matrix[4]);
  };
  check(2, 27);
  ASSERT_TRUE(dom->SetAttribute(b, "additive", "sum"));
  check(2, 67);
  ASSERT_TRUE(dom->SetAttribute(b, "additive", "replace"));
  check(2, 27);
  ASSERT_TRUE(
      dom->MoveBefore(dom->GetElementById("c"), b, dom->GetElementById("a")));
  check(2, 27);
  ASSERT_TRUE(dom->RemoveAttribute(b, "additive"));
  ASSERT_TRUE(
      dom->SetAnimationAttributes(b, {{"dur", "1s"}, {"fill", "freeze"}}));
  check(3, 87);
  ASSERT_TRUE(dom->RemoveAttribute(b, "fill"));
  check(3, 67);
  check(.5, 17);
}

TEST(SVGDOMUpdates, MotionByAndMPathRespectTheOrdinaryTransformOrigin) {
  auto dom = Parse(R"svg(<defs><path id="path" d="M0 0H80"/></defs>
    <circle r="4" transform="scale(2)" transform-origin="20 10">
      <animateMotion dur="4s"><mpath href="#path"/></animateMotion>
      <animateMotion id="a" by="60 0" dur="3s" begin="1s"/>
    </circle>)svg");
  ASSERT_TRUE(dom);
  auto check = [&](float dx) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 2);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_FLOAT_EQ(2, canvas.draws[0].matrix[0]);
    EXPECT_FLOAT_EQ(dx, canvas.draws[0].matrix[4]);
    EXPECT_FLOAT_EQ(-10, canvas.draws[0].matrix[5]);
  };
  check(40);
  auto* a = dom->GetElementById("a");
  ASSERT_TRUE(dom->SetAttribute(a, "to", "60 0"));
  check(0);
  ASSERT_TRUE(dom->RemoveAttribute(a, "to"));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("path"), "d", "M0 0H40"));
  check(20);
}

TEST(SVGDOMUpdates, AdditiveMotionUsesThePreviousMotionAxes) {
  auto dom = Parse(R"(<circle r="4">
    <animateMotion path="M0 0V40" rotate="auto" dur="4s"/>
    <animateMotion id="b" from="0 0" to="80 0" begin="1s" dur="4s"
                   additive="sum"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto check = [&](float scale, float x, float y) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 2);
    ASSERT_EQ(1u, canvas.draws.size());
    const auto& m = canvas.draws[0].matrix;
    EXPECT_NEAR(scale, m[0], .001f);
    EXPECT_NEAR(x, m[4], .001f);
    EXPECT_NEAR(y, m[5], .001f);
  };
  check(0, 0, 40);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("b"), "additive"));
  check(1, 20, 0);
}

TEST(SVGDOMUpdates, OverflowingMotionRetainsTheFiniteTransform) {
  auto dom = Parse(R"svg(<circle r="4" transform="translate(2e38 0)">
    <animateMotion from="2e38 0" to="2e38 0" dur="2s"/>
    </circle>)svg");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(2e38f, canvas.draws[0].matrix[4]);
}

TEST(SVGDOMUpdates, AnimationBatchesMatchXmlInEveryOrder) {
  using DOM = parser::SrSVGDOM;
  struct Capture : RecordingCanvas {
    void DrawCircle(const char* id, float x, float, float,
                    const SrSVGRenderState& state) override {
      cx = x;
      Record(id, state);
    }
    float cx = 0;
  };
  auto observe = [](DOM& dom) {
    std::vector<double> result{dom.AnimationTimelineEndSeconds()};
    // Seek past the interval and back, then render without a timeline.
    for (double time : {.5, 1., 1.5, 2.5, .5, -1.}) {
      Capture canvas;
      if (time < 0)
        dom.Render(&canvas);
      else
        dom.RenderAtTime(&canvas, time);
      EXPECT_EQ(1u, canvas.draws.size());
      if (canvas.draws.empty())
        break;
      const auto& draw = canvas.draws.front();
      result.push_back(canvas.cx);
      result.push_back(draw.color);
      result.push_back(draw.stroke_width);
      result.insert(result.end(), draw.matrix.begin(), draw.matrix.end());
    }
    return result;
  };
  int orders = 0;
  auto run = [&](const char* label, std::string tag,
                 DOM::AnimationAttributes edits, std::string previous = "") {
    SCOPED_TRACE(label);
    auto xml = [&](const std::string& attrs) {
      return Parse(R"(<g stroke-width="10"><circle id="c" cx="5" r="5"
                   stroke-width="2" fill="red" stroke="green"><)" +
                   tag + " id=\"a\" " + attrs + "/></circle></g>");
    };
    std::sort(edits.begin(), edits.end());
    std::vector<double> expected;
    do {
      ++orders;
      std::string attrs;
      for (const auto& [key, value] : edits)
        attrs += key + "=\"" + value + "\" ";
      SCOPED_TRACE(attrs);
      auto reference = xml(attrs);
      ASSERT_TRUE(reference);
      if (expected.empty())
        expected = observe(*reference);
      EXPECT_EQ(expected, observe(*reference));
      auto dom = previous.empty() ? DOM::MakeEmpty() : xml(previous);
      ASSERT_TRUE(dom);
      if (previous.empty()) {
        ASSERT_TRUE(dom->SetAttribute(dom->Root(), "viewBox", "0 0 200 100"));
        auto group = dom->CreateElement("g", "g");
        auto circle = dom->CreateElement("circle", "c");
        auto track = dom->CreateElement(tag.c_str(), "a");
        ASSERT_TRUE(dom->InsertBefore(dom->Root(), group));
        auto* g = dom->GetElementById("g");
        ASSERT_TRUE(dom->SetAttribute(g, "stroke-width", "10"));
        ASSERT_TRUE(dom->InsertBefore(g, circle));
        auto* c = dom->GetElementById("c");
        ASSERT_TRUE(dom->SetAttribute(c, "cx", "5"));
        ASSERT_TRUE(dom->SetAttribute(c, "r", "5"));
        ASSERT_TRUE(dom->SetAttribute(c, "stroke-width", "2"));
        ASSERT_TRUE(dom->SetAttribute(c, "fill", "red"));
        ASSERT_TRUE(dom->SetAttribute(c, "stroke", "green"));
        ASSERT_TRUE(dom->InsertBefore(c, track));
      } else {
        observe(*dom);  // Populate timing and interpolation caches first.
      }
      ASSERT_TRUE(dom->SetAnimationAttributes(dom->GetElementById("a"), edits));
      EXPECT_EQ(expected, observe(*dom));
    } while (std::next_permutation(edits.begin(), edits.end()));
  };
  run("translate", "animateTransform",
      {{"type", "translate"}, {"values", "0 10;90 10"}, {"dur", "2s"}});
  run("rotate", "animateTransform",
      {{"type", "rotate"}, {"values", "0;90"}, {"dur", "2s"}});
  run("rotate pivot", "animateTransform",
      {{"type", "rotate"}, {"values", "0 10 10;90 10 10"}, {"dur", "2s"}});
  run("rotate pivot endpoints", "animateTransform",
      {{"type", "rotate"},
       {"from", "0 10 10"},
       {"to", "90 10 10"},
       {"dur", "2s"}});
  run("length", "animate",
      {{"attributeName", "cx"}, {"values", "0;100"}, {"dur", "2s"}});
  run("color", "animate",
      {{"attributeName", "fill"}, {"values", "red;blue"}, {"dur", "2s"}});
  run("set width", "set",
      {{"attributeName", "stroke-width"}, {"to", "10"}, {"dur", "2s"}});
  run("set inherit", "set",
      {{"attributeName", "stroke-width"}, {"to", "inherit"}, {"dur", "2s"}});
  run("cx -> fill", "animate",
      {{"attributeName", "fill"}, {"values", "red;blue"}, {"dur", "2s"}},
      "attributeName=\"cx\" values=\"0;100\" dur=\"3s\"");
  run("fill -> cx", "animate",
      {{"attributeName", "cx"}, {"values", "0;100"}, {"dur", "2s"}},
      "attributeName=\"fill\" values=\"red;blue\" dur=\"3s\"");
  run("rotate -> translate", "animateTransform",
      {{"type", "translate"}, {"values", "0 10;90 10"}, {"dur", "2s"}},
      "type=\"rotate\" values=\"0 10 10;90 10 10\" dur=\"3s\"");
  run("translate -> rotate", "animateTransform",
      {{"type", "rotate"}, {"values", "0 10 10;90 10 10"}, {"dur", "2s"}},
      "type=\"translate\" values=\"0 10;90 10\" dur=\"3s\"");

  EXPECT_EQ(90, orders);
}

TEST(SVGDOMUpdates, ColorEndpointsMatchLegacyXmlInterpolation) {
  for (const char* endpoints :
       {R"(values="Red;Blue")",
        R"svg(from="rgb(255,0,0)" to="rgb(0,0,255)")svg"}) {
    auto dom = Parse(std::string(R"(<circle r="5" fill="green">
      <animate id="a" attributeName="fill" dur="2s" )") +
                     endpoints + "/></circle>");
    ASSERT_TRUE(dom);
    auto check = [&] {
      EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
      RecordingCanvas canvas;
      dom->RenderAtTime(&canvas, 1);
      dom->RenderAtTime(&canvas, 2);
      dom->Render(&canvas);
      ASSERT_EQ(3u, canvas.draws.size());
      EXPECT_EQ(NSVG_RGB(128, 0, 128), canvas.draws[0].color);
      EXPECT_EQ(NSVG_RGB(0, 128, 0), canvas.draws[1].color);
      EXPECT_EQ(NSVG_RGB(0, 128, 0), canvas.draws[2].color);
    };
    check();
    auto* a = dom->GetElementById("a");
    ASSERT_TRUE(dom->SetAttribute(a, "values", "RED;BLUE"));
    ASSERT_TRUE(dom->SetAnimationAttributes(a, {{"values", "red;blue"}}));
    EXPECT_FALSE(dom->SetAttribute(a, "values", "red;NotAColor"));
    check();
    ASSERT_TRUE(dom->SetAttribute(a, "fill", "freeze"));
    RecordingCanvas frozen;
    dom->RenderAtTime(&frozen, 2);
    ASSERT_EQ(1u, frozen.draws.size());
    EXPECT_EQ(NSVG_RGB(0, 0, 255), frozen.draws[0].color);
  }
}

TEST(SVGDOMUpdates, QueuedFrameCannotRewindStoppedPlayback) {
  for (bool queued : {false, true}) {
    auto dom = Parse(R"(<circle r="5"><animate id="a" attributeName="cx"
      to="100" dur="10s"/></circle>)");
    ASSERT_TRUE(dom);
    auto* live = dom.get();
    auto* a = dom->GetElementById("a");
    renderer::SrSVGAnimatedRenderer renderer;
    renderer.SetDOM(std::move(dom));
    renderer.StartAnimationAtTimeSeconds(0);
    ASSERT_TRUE(renderer.OnFrameTimeSeconds(1.5));
    renderer.StopAnimation();
    ASSERT_TRUE(live->SetAttribute(a, "dur", "1s"));
    if (queued) {
      EXPECT_FALSE(renderer.OnFrameTimeNanos(2000000000LL));
      EXPECT_FALSE(renderer.OnFrameTimeSeconds(2.25));
    }
    SampledCircleCanvas canvas;
    renderer.Render(&canvas);
    EXPECT_FALSE(renderer.NeedsAnimationFrame());
    EXPECT_DOUBLE_EQ(1.5, renderer.CurrentAnimationSeconds());
    ASSERT_TRUE(live->SetAttribute(a, "dur", "10s"));
    renderer.Render(&canvas);
    EXPECT_FLOAT_EQ(15, canvas.cx);
    renderer.StartAnimationAtTimeSeconds(2.5);
    ASSERT_TRUE(renderer.OnFrameTimeSeconds(2.75));
    EXPECT_DOUBLE_EQ(1.75, renderer.CurrentAnimationSeconds());
  }
}

TEST(SVGDOMUpdates, SmilRestartAndFreezeKeepPriorityAcrossMoves) {
  auto dom = Parse(R"(<circle id="c" cx="10" r="4">
    <set id="a" attributeName="cx" to="70" begin="0s;2s" dur="1s" fill="freeze"/>
    <set id="b" attributeName="cx" to="30" begin="1s" dur="4s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto check = [&](double time, float x) {
    SampledCircleCanvas canvas;
    dom->RenderAtTime(&canvas, time);
    EXPECT_FLOAT_EQ(x, canvas.cx);
  };
  check(1.5, 30);
  check(2, 70);
  check(3, 70);
  auto* c = dom->GetElementById("c");
  auto* a = dom->GetElementById("a");
  auto* b = dom->GetElementById("b");
  ASSERT_TRUE(dom->MoveBefore(c, b, a));
  check(1.5, 30);
  check(2, 70);
  check(3, 70);
  // Equal starts with no timing dependency use document order.
  ASSERT_TRUE(dom->SetAttribute(b, "begin", "2s"));
  check(2, 70);
  ASSERT_TRUE(dom->MoveBefore(c, a, b));
  check(2, 30);
}

TEST(SVGDOMUpdates, ContentRestoresTheBaseOnTheFinalFractionalFrame) {
  auto dom = Parse(R"(<circle r="5" cx="10">
      <set id="a" attributeName="cx" begin=".8s" dur=".2s" to="70"/>
      </circle>)");
  ASSERT_TRUE(dom);
  auto* live = dom.get();
  auto* a = live->GetElementById("a");
  renderer::SrSVGAnimatedRenderer player;
  player.SetDOM(std::move(dom));
  auto check = [&](int64_t end) {
    player.ResetAnimationClock();
    player.StartAnimationAtTimeNanos(0);
    SampledCircleCanvas canvas;
    EXPECT_TRUE(player.OnFrameTimeNanos(end - 1));
    player.Render(&canvas);
    EXPECT_FLOAT_EQ(70, canvas.cx);
    EXPECT_FALSE(player.OnFrameTimeNanos(end));
    player.Render(&canvas);
    EXPECT_FLOAT_EQ(10, canvas.cx);
    EXPECT_FALSE(player.OnFrameTimeNanos(end + 1));
    player.Render(&canvas);
    EXPECT_FLOAT_EQ(10, canvas.cx);
  };
  check(1000000000);
  ASSERT_TRUE(live->SetAttribute(a, "begin", ".1s"));
  check(300000000);
}

TEST(SVGDOMUpdates, ExtendingAFinishedTimelineResumesOnlyRequestedPlayback) {
  for (bool seek : {false, true}) {
    for (bool stop : {false, true}) {
      auto dom = Parse(R"(<circle r="4"><animate id="a" attributeName="cx"
        values="0;100" dur="1s"/></circle>)");
      ASSERT_TRUE(dom);
      auto* live = dom.get();
      auto* a = dom->GetElementById("a");
      renderer::SrSVGAnimatedRenderer player;
      player.SetDOM(std::move(dom));
      player.StartAnimationAtTimeSeconds(0);
      ASSERT_TRUE(player.OnFrameTimeSeconds(.5));
      if (seek)
        player.SetAnimationSeconds(1);
      else
        EXPECT_FALSE(player.OnFrameTimeSeconds(1));
      EXPECT_FALSE(player.NeedsAnimationFrame());
      EXPECT_FALSE(player.OnFrameTimeSeconds(2));
      if (stop)
        player.StopAnimation();
      auto update = live->BeginUpdate();
      ASSERT_TRUE(live->SetAttribute(a, "dur", "4s"));
      EXPECT_FALSE(player.NeedsAnimationFrame());
      ASSERT_TRUE(update.Commit());
      EXPECT_DOUBLE_EQ(4, player.AnimationTimelineEndSeconds());
      EXPECT_EQ(!stop, player.NeedsAnimationFrame());
      EXPECT_EQ(!stop, player.OnFrameTimeSeconds(10));
      EXPECT_DOUBLE_EQ(1, player.CurrentAnimationSeconds());
      EXPECT_EQ(!stop, player.OnFrameTimeSeconds(11));
      SampledCircleCanvas canvas;
      player.Render(&canvas);
      EXPECT_FLOAT_EQ(stop ? 25 : 50, canvas.cx);
    }
  }
}

TEST(SVGDOMUpdates, NewIntervalsAfterCompletionDoNotStartAnIdleDocument) {
  for (bool start : {false, true}) {
    renderer::SrSVGPlaybackState state;
    auto dom = Parse(R"(<circle r="4"><animate id="a" attributeName="cx"
      values="0;100" dur="1s"/></circle>)");
    ASSERT_TRUE(dom);
    dom->AttachPlaybackState(state);
    if (start) {
      state.StartAtTimeSeconds(0);
      EXPECT_FALSE(state.OnFrameTimeSeconds(1));
    }
    auto* a = dom->GetElementById("a");
    ASSERT_TRUE(dom->SetAttribute(a, "begin", "2s"));
    EXPECT_EQ(start, state.NeedsAnimationFrame());
    ASSERT_TRUE(dom->RemoveAttribute(a, "dur"));
    // An indefinite interval still has a future start, but an idle document
    // must not start playing merely because its timeline changed.
    EXPECT_DOUBLE_EQ(2, state.AnimationTimelineEndSeconds());
    EXPECT_EQ(start, state.NeedsAnimationFrame());
    ASSERT_TRUE(dom->SetAttribute(a, "dur", "2s"));
    EXPECT_EQ(start, state.NeedsAnimationFrame());
    if (start) {
      EXPECT_TRUE(state.OnFrameTimeSeconds(30));
      EXPECT_DOUBLE_EQ(1, state.CurrentSeconds());
      EXPECT_FALSE(state.OnFrameTimeSeconds(33));
      EXPECT_FALSE(state.NeedsAnimationFrame());
    }
  }
}

TEST(SVGDOMUpdates, IndefiniteStartRetainsPlaybackIntentUntilAnEdit) {
  for (bool stopped : {false, true}) {
    auto dom = Parse(R"(<circle r="4"><animate id="a" attributeName="cx"
      values="20;40" dur="indefinite"/></circle>)");
    ASSERT_TRUE(dom);
    auto* live = dom.get();
    auto* a = dom->GetElementById("a");
    renderer::SrSVGAnimatedRenderer renderer;
    renderer.SetDOM(std::move(dom));
    renderer.StartAnimationAtTimeSeconds(1);
    EXPECT_FALSE(renderer.NeedsAnimationFrame());
    EXPECT_FALSE(renderer.OnFrameTimeSeconds(3));
    if (stopped)
      renderer.StopAnimation();
    ASSERT_TRUE(live->SetAttribute(a, "dur", "2s"));
    EXPECT_EQ(!stopped, renderer.NeedsAnimationFrame());
    EXPECT_EQ(!stopped, renderer.OnFrameTimeSeconds(10));
    EXPECT_DOUBLE_EQ(0, renderer.CurrentAnimationSeconds());
    EXPECT_EQ(!stopped, renderer.OnFrameTimeSeconds(11));
    SampledCircleCanvas canvas;
    renderer.Render(&canvas);
    EXPECT_FLOAT_EQ(stopped ? 20 : 30, canvas.cx);
  }
}

TEST(SVGDOMUpdates, FinishedSiblingDoesNotAdvanceASuspendedClock) {
  for (bool queued : {false, true}) {
    for (bool future : {false, true}) {
      auto dom = Parse(R"(<circle id="c" r="4"/><animate href="#c"
        attributeName="cx" to="100" dur="4s" repeatCount="indefinite"/>
        <circle r="1"><animate id="b" attributeName="cy"
        to="10" dur="0.5s"/></circle>)");
      ASSERT_TRUE(dom);
      auto* live = dom.get();
      auto* c = live->GetElementById("c");
      if (future)
        ASSERT_TRUE(
            live->SetAttribute(live->GetElementById("b"), "begin", "20s"));
      renderer::SrSVGAnimatedRenderer player;
      player.SetDOM(std::move(dom));
      player.StartAnimationAtTimeSeconds(0);
      ASSERT_TRUE(player.OnFrameTimeSeconds(1.5));
      ASSERT_TRUE(live->RemoveAttribute(c, "id"));
      EXPECT_EQ(future, player.NeedsAnimationFrame());
      EXPECT_DOUBLE_EQ(1.5, player.CurrentAnimationSeconds());
      if (queued)
        EXPECT_EQ(future, player.OnFrameTimeSeconds(9));
      ASSERT_TRUE(live->SetAttribute(c, "id", "c"));
      EXPECT_TRUE(player.NeedsAnimationFrame());
      EXPECT_TRUE(player.OnFrameTimeSeconds(11));
      EXPECT_DOUBLE_EQ(future ? 11 : 1.5, player.CurrentAnimationSeconds());
      EXPECT_TRUE(player.OnFrameTimeNanos(11500000000LL));
      EXPECT_DOUBLE_EQ(future ? 11.5 : 2, player.CurrentAnimationSeconds());
    }
  }
}

TEST(SVGDOMUpdates, InstanceCanSampleWhenDefinitionHasNoPaint) {
  auto dom = Parse(R"(<defs><g id="definition" fill="none">
    <circle id="dot" r="3" stroke="white" fill="white">
      <animate attributeName="stroke" from="inherit" to="blue" dur="2s"/>
      <animate attributeName="fill" from="inherit" to="blue" dur="2s"/>
    </circle></g></defs>
    <use id="red" href="#dot" stroke="red" fill="red"/>
    <use href="#dot" stroke="lime" fill="lime"/>)");
  ASSERT_TRUE(dom);
  auto check = [&](uint32_t first) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    dom->Render(&canvas);
    ASSERT_EQ(4u, canvas.draws.size());
    const uint32_t expected[] = {first, NSVG_RGB(0, 128, 128),
                                 NSVG_RGB(255, 255, 255),
                                 NSVG_RGB(255, 255, 255)};
    for (size_t i = 0; i < canvas.draws.size(); ++i) {
      if (i == 0 && first == 0) {
        EXPECT_EQ(SERVAL_PAINT_NONE, canvas.draws[i].fill_type);
        EXPECT_EQ(SERVAL_PAINT_NONE, canvas.draws[i].stroke_type);
        continue;
      }
      EXPECT_EQ(expected[i], canvas.draws[i].color);
      EXPECT_EQ(expected[i], canvas.draws[i].stroke_color);
    }
  };
  check(NSVG_RGB(128, 0, 128));
  for (auto* property : {"stroke", "fill"})
    ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("definition"), property,
                                  "yellow"));
  check(NSVG_RGB(128, 0, 128));
  for (auto* property : {"stroke", "fill"})
    ASSERT_TRUE(
        dom->SetAttribute(dom->GetElementById("red"), property, "none"));
  check(0);
}

TEST(SVGDOMUpdates, InvalidDiscreteValuesCannotReplaceAWorkingTrack) {
  auto dom = Parse(R"(<circle id="c" cx="3" r="4">
    <animate id="a" attributeName="cx" values="0;90" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto* c = dom->GetElementById("c");
  for (auto* name : {"xml:space", "transform-box", "vector-effect", "mask",
                     "clip-path", "filter", "transform-origin"}) {
    SCOPED_TRACE(name);
    EXPECT_FALSE(dom->SetAttribute(c, name, "bogus"));
    EXPECT_FALSE(
        dom->SetAnimationAttributes(a, {{"attributeName", name},
                                        {"values", "bad;bad"},
                                        {"repeatCount", "indefinite"}}));
    EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
    SampledCircleCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    EXPECT_FLOAT_EQ(45, canvas.cx);
  }
  for (auto* name : {"mask", "clip-path", "filter"}) {
    EXPECT_FALSE(dom->SetAttribute(c, name, "url( )"));
    EXPECT_FALSE(dom->SetAttribute(c, name, "url(#id) red"));
    EXPECT_TRUE(dom->SetAttribute(c, name, "url(#id)"));
    EXPECT_TRUE(dom->RemoveAttribute(c, name));
  }
}

TEST(SVGDOMUpdates, ResourceKeywordsAreValidatedBeforeReplacingABinding) {
  auto dom = Parse(R"(<defs>
    <linearGradient id="g"/><mask id="m"/><marker id="marker"/>
    <filter><feColorMatrix id="matrix"/><feBlend id="blend"/>
      <feComposite id="op"/></filter></defs>
    <circle r="2"><animate id="a" attributeName="cx" to="50" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto check = [&](const char* id, const char* name, const char* value) {
    SCOPED_TRACE(name);
    auto* node = dom->GetElementById(id);
    ASSERT_TRUE(dom->SetAttribute(node, name, value));
    EXPECT_FALSE(dom->SetAttribute(node, name, "bogus"));
    EXPECT_FALSE(
        dom->SetAnimationAttributes(a, {{"href", std::string("#") + id},
                                        {"attributeName", name},
                                        {"to", "bogus"},
                                        {"repeatCount", "indefinite"}}));
    EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
    SampledCircleCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    EXPECT_FLOAT_EQ(25, canvas.cx);
  };
  check("g", "spreadMethod", "reflect");
  check("m", "mask-type", "alpha");
  check("marker", "overflow", "visible");
  check("matrix", "type", "saturate");
  check("blend", "mode", "multiply");
  check("op", "operator", "arithmetic");
}

TEST(SVGDOMUpdates, TransformBoxComesFromCssOrHostProperties) {
  auto dom = Parse(R"svg(
    <rect id="r" x="10" width="30" height="20" transform="scale(2)"
      transform-origin="center" transform-box="fill-box"/>
    <rect x="10" width="30" height="20" transform="scale(2)"
      transform-origin="center" style="transform-box:fill-box"
      transform-box="view-box"/>)svg");
  ASSERT_TRUE(dom);
  auto check = [&](float x) {
    RecordingCanvas canvas;
    dom->Render(&canvas);
    ASSERT_EQ(2u, canvas.draws.size());
    EXPECT_FLOAT_EQ(x, canvas.draws[0].matrix[4]);
    EXPECT_FLOAT_EQ(-25, canvas.draws[1].matrix[4]);
  };
  check(-100);
  auto* rect = dom->GetElementById("r");
  ASSERT_TRUE(dom->SetAttribute(rect, "transform-box", "fill-box"));
  check(-25);
  ASSERT_TRUE(dom->RemoveAttribute(rect, "transform-box"));
  check(-100);
}

TEST(SVGDOMUpdates, InvalidTransformBoxNeverBecomesARestorationValue) {
  auto dom = Parse(R"svg(<rect id="r" x="10" width="30" height="20"
    transform="scale(2)" transform-origin="50% 50%" transform-box="bad">
    <set attributeName="transform-box" to="fill-box" dur="2s"/></rect>)svg");
  ASSERT_TRUE(dom);
  auto* r = dom->GetElementById("r");
  for (int i = 0; i < 2; ++i) {
    RecordingCanvas canvas;
    dom->Render(&canvas);
    dom->RenderAtTime(&canvas, 1);
    dom->RenderAtTime(&canvas, 3);
    dom->Render(&canvas);
    ASSERT_EQ(4u, canvas.draws.size());
    EXPECT_FLOAT_EQ(-100, canvas.draws[0].matrix[4]);
    EXPECT_FLOAT_EQ(-25, canvas.draws[1].matrix[4]);
    EXPECT_FLOAT_EQ(-100, canvas.draws[2].matrix[4]);
    EXPECT_FLOAT_EQ(-100, canvas.draws[3].matrix[4]);
    ASSERT_TRUE(dom->SetAttribute(r, "transform-box", "view-box"));
    EXPECT_FALSE(dom->SetAttribute(r, "transform-box", "bad"));
  }
}

TEST(SVGDOMUpdates, AnimatedHrefAliasesShareTimingAndDocumentOrder) {
  auto dom = Parse(R"(<defs><circle id="a" cx="10" r="3"/>
    <circle id="b" cx="50" r="3"/></defs>
    <use id="u" href="#a" xlink:href="#b">
      <animate id="legacy" attributeName="xlink:href" values="#b;#a"
        calcMode="discrete" dur="2s" repeatCount="indefinite"/>
      <set id="modern" attributeName="href" to="#a" begin=".5s" dur="2s"/>
      <set attributeName="x" to="25" begin="legacy.begin+1s" dur="2s"/>
    </use>)");
  ASSERT_TRUE(dom);
  auto* u = dom->GetElementById("u");
  auto* legacy = dom->GetElementById("legacy");
  auto check = [&](double t, float x) {
    EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
    SampledCircleCanvas canvas;
    dom->RenderAtTime(&canvas, t);
    EXPECT_FLOAT_EQ(x, canvas.cx);
  };
  check(.25, 50);
  check(.75, 10);
  auto* modern = dom->GetElementById("modern");
  ASSERT_TRUE(dom->MoveBefore(u, modern, legacy));
  check(.75, 10);  // The later begin still wins after moving the track.
  ASSERT_TRUE(dom->SetAttribute(modern, "begin", "0"));
  check(.75, 50);
  ASSERT_TRUE(dom->RemoveAttribute(u, "href"));
  check(.25, 50);
  ASSERT_TRUE(dom->SetAttribute(u, "href", "#a"));
  check(.25, 50);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 2);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(25, canvas.draws[0].matrix[4]);
  ASSERT_TRUE(dom->SetAttribute(legacy, "repeatCount", "1"));
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, HrefAnimationsSelectReferencesEvenWhenIdsLookLikeColors) {
  for (const char* name : {"href", "xlink:href"}) {
    SCOPED_TRACE(name);
    auto dom = Parse(std::string(R"(<defs><circle id="base" cx="5" r="3"/>
      <circle id="abc" cx="10" r="3"/><circle id="def" cx="50" r="3"/>
      <circle id="last" cx="80" r="3"/></defs><use href="#base">
      <animate id="a" values="#abc;#def" dur="2s" attributeName=")") +
                     name + R"("/></use>)");
    ASSERT_TRUE(dom);
    auto* a = dom->GetElementById("a");
    auto check = [&](double time, float expected) {
      SCOPED_TRACE(time);
      SampledCircleCanvas canvas;
      dom->RenderAtTime(&canvas, time);
      EXPECT_FLOAT_EQ(expected, canvas.cx);
      dom->Render(&canvas);
      EXPECT_FLOAT_EQ(5, canvas.cx);
    };
    check(.25, 10);
    check(1, 50);
    check(2, 5);
    ASSERT_TRUE(dom->SetAttribute(a, "calcMode", "discrete"));
    check(1.25, 50);
    ASSERT_TRUE(dom->RemoveAttribute(a, "calcMode"));
    check(1.25, 50);
    ASSERT_TRUE(dom->SetAnimationAttributes(a, {{"calcMode", "linear"},
                                                {"values", "#base;#last"},
                                                {"keyTimes", "0;.25"}}));
    check(.25, 5);
    check(.5, 80);
    ASSERT_TRUE(dom->SetAnimationAttributes(
        a, {{"attributeName", "x"}, {"values", "0;60"}, {"keyTimes", "0;1"}}));
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_FLOAT_EQ(30, canvas.draws[0].matrix[4]);
  }
}

TEST(SVGDOMUpdates, PaintServerFallbackKeepsCaseSensitiveIdAcrossEdits) {
  auto dom = Parse(R"svg(<defs><linearGradient id="GrAd"/></defs>
    <rect id="r" width="10" height="10" fill="green" style="stroke:url(#GrAd) rgb(0,0,255)">
      <set id="a" attributeName="fill" to="url(#GrAd) red" dur="2s"/>
    </rect><circle r="5"><animate attributeName="fill"
      values="url(#GrAd) red;blue" dur="2s"/></circle>)svg");
  ASSERT_TRUE(dom);
  auto* gradient = dom->GetElementById("GrAd");
  auto* a = dom->GetElementById("a");
  auto check = [&](bool bound) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    dom->Render(&canvas);
    ASSERT_EQ(4u, canvas.draws.size());
    for (size_t i : {0u, 1u}) {
      EXPECT_EQ(bound ? SERVAL_PAINT_IRI : SERVAL_PAINT_COLOR,
                canvas.draws[i].fill_type);
      if (!bound)
        EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[i].color);
    }
    EXPECT_EQ(NSVG_RGB(0, 128, 0), canvas.draws[2].color);
    EXPECT_EQ(bound ? SERVAL_PAINT_IRI : SERVAL_PAINT_COLOR,
              canvas.draws[2].stroke_type);
    if (!bound)
      EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[2].stroke_color);
  };
  check(true);
  ASSERT_TRUE(dom->SetAttribute(gradient, "id", "grad"));
  check(false);
  ASSERT_TRUE(dom->SetAttribute(a, "to", "url(#GrAd) red"));
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("r"), "stroke", "url(#GrAd) blue"));
  ASSERT_TRUE(
      dom->SetAnimationAttributes(a, {{"to", "url(#GrAd) rgb(255,0,0)"}}));
  EXPECT_FALSE(dom->SetAnimationAttributes(a, {{"to", "url(#GrAd) Invalid"}}));
  check(false);
  ASSERT_TRUE(dom->SetAttribute(gradient, "id", "GrAd"));
  check(true);
}

TEST(SVGDOMUpdates, ContentKeepsInlineBaseAndFrameDrivenPlayback) {
  const std::string xml = R"svg(<svg viewBox="0 0 200 100">
    <circle r="4" fill="green" style="fill:#ff000080">
      <animate attributeName="fill" to="#0000ff80" dur="2s"/>
    </circle>
    <rect width="10" height="10" fill="green" style="fill:url(#missing) blue">
      <set attributeName="fill" to="url(#missing) red" dur="2s"/>
    </rect></svg>)svg";
  renderer::SrSVGAnimatedRenderer renderer;
  auto load = [&] {
    return renderer.SetContent(xml.data(), xml.size(), nullptr);
  };
  ASSERT_TRUE(load());
  ASSERT_TRUE(renderer.OnFrameTimeSeconds(10));
  ASSERT_TRUE(renderer.OnFrameTimeSeconds(11));
  RecordingCanvas canvas;
  renderer.Render(&canvas);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGBA(128, 0, 128, 128), canvas.draws[0].color);
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[1].color);
  EXPECT_FALSE(renderer.OnFrameTimeSeconds(12));
  renderer.Render(&canvas);
  ASSERT_EQ(4u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGBA(255, 0, 0, 128), canvas.draws[2].color);
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[3].color);
  renderer.StopAnimation();
  ASSERT_TRUE(load());
  EXPECT_DOUBLE_EQ(0, renderer.CurrentAnimationSeconds());
  EXPECT_TRUE(renderer.OnFrameTimeSeconds(13));
  EXPECT_DOUBLE_EQ(0, renderer.CurrentAnimationSeconds());
}

TEST(SVGDOMUpdates, ColorByAddsToTheLivePaintAndRestoresIt) {
  for (const char* tag : {"animate", "animateColor"}) {
    SCOPED_TRACE(tag);
    auto dom = Parse(std::string(R"(<circle id="c" r="4" fill="black"><)") +
                     tag + R"( id="a" attributeName="fill" by="red" dur="2s"/>
                     </circle>)");
    ASSERT_TRUE(dom);
    auto* c = dom->GetElementById("c");
    auto* a = dom->GetElementById("a");
    auto check = [&](double t, uint32_t rgb) {
      EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
      RecordingCanvas canvas;
      dom->RenderAtTime(&canvas, t);
      ASSERT_EQ(1u, canvas.draws.size());
      EXPECT_EQ(rgb, canvas.draws[0].color);
    };
    check(0, NSVG_RGB(0, 0, 0));
    check(1, NSVG_RGB(128, 0, 0));
    check(2, NSVG_RGB(0, 0, 0));
    ASSERT_TRUE(dom->SetAttribute(c, "fill", "blue"));
    ASSERT_TRUE(dom->SetAttribute(a, "by", "#ff0000"));
    EXPECT_FALSE(dom->SetAttribute(a, "by", "none"));
    EXPECT_FALSE(dom->SetAttribute(a, "by", "url(#paint) red"));
    check(1, NSVG_RGB(128, 0, 255));
    ASSERT_TRUE(dom->SetAttribute(a, "from", "#800000"));
    check(.5, NSVG_RGB(192, 0, 0));
    check(1, NSVG_RGB(255, 0, 0));
    check(3, NSVG_RGB(0, 0, 255));
    ASSERT_TRUE(dom->SetAttribute(a, "values", "green;lime"));
    check(1, NSVG_RGB(0, 192, 0));
  }
}

TEST(SVGDOMUpdates, SingleAndGroupedWritesProtectTheSameActiveTrack) {
  for (int entry = 0; entry < 3; ++entry) {
    SCOPED_TRACE(entry);
    auto dom = Parse(R"(<circle cx="6" r="5"><animate id="a" attributeName="cx"
      values="0;100" to="80" dur="2s"/></circle>)");
    ASSERT_TRUE(dom);
    auto* a = dom->GetElementById("a");
    auto write = [&](const char* key, const char* value) {
      if (entry == 0)
        return dom->SetAttribute(a, key, value);
      if (entry == 1) {
        auto batch = dom->BeginUpdate();
        EXPECT_TRUE(dom->SetAttribute(a, key, value));
        return batch.Commit();
      }
      return dom->SetAnimationAttributes(a, {{key, value}});
    };
    for (const char* endpoint : {"from", "to", "by"})
      EXPECT_FALSE(write(endpoint, "bad"));
    EXPECT_FALSE(write("keyTimes", "0;.5;1"));
    EXPECT_FALSE(write("attributeName", "fill"));
    EXPECT_FALSE(write("href", "#a"));
    SampledCircleCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    EXPECT_FLOAT_EQ(50, canvas.cx);
    EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
    ASSERT_TRUE(dom->RemoveAttribute(a, "values"));
    dom->RenderAtTime(&canvas, 1);
    EXPECT_FLOAT_EQ(43, canvas.cx);
    EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  }
}

TEST(SVGDOMUpdates, KeyCountWaitsForTheFirstSourceDuringIncrementalCreation) {
  auto dom = Parse(R"(<circle cx="6" r="5"><animate id="a"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  ASSERT_TRUE(dom->SetAttribute(a, "attributeName", "cx"));
  ASSERT_TRUE(dom->SetAttribute(a, "keyTimes", "0;.5;1"));
  ASSERT_TRUE(dom->SetAttribute(a, "dur", "2s"));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  EXPECT_FALSE(dom->SetAttribute(a, "values", "0;100"));
  ASSERT_TRUE(dom->SetAttribute(a, "values", "0;40;100"));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(40, canvas.cx);
}

TEST(SVGDOMUpdates, MaskedEndpointsUseTheFinalTypeAndXmlKeepsValuesPriority) {
  auto dom = Parse(R"(<circle cx="6" r="5" fill="black">
      <animate id="a" attributeName="cx" values="0;100" to="bad" dur="2s"/>
      <animate attributeName="cy" values="0;10" keyTimes="0;.5;1" dur="9s"/>
      </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  SampledCircleCanvas circle;
  dom->RenderAtTime(&circle, 1);
  EXPECT_FLOAT_EQ(50, circle.cx);
  EXPECT_FALSE(dom->SetAnimationAttributes(
      a, {{"to", "90"}, {"values", "red;lime"}, {"attributeName", "fill"}}));
  auto update = dom->BeginUpdate();
  ASSERT_TRUE(dom->SetAttribute(a, "to", "bad"));
  ASSERT_TRUE(dom->SetAttribute(a, "to", "blue"));
  ASSERT_TRUE(dom->SetAttribute(a, "values", "red;lime"));
  ASSERT_TRUE(dom->SetAttribute(a, "attributeName", "fill"));
  ASSERT_TRUE(update.Commit());
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(dom->RemoveAttribute(a, "values"));
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(128, 128, 0), canvas.draws[0].color);
  EXPECT_EQ(NSVG_RGB(0, 0, 128), canvas.draws[1].color);
}

class StopColorCanvas : public RecordingCanvas {
 public:
  std::vector<SrStop> stops;
  void UpdateLinearGradient(const char*, const float (&)[6], GradientSpread,
                            float, float, float, float,
                            const std::vector<SrStop>& values,
                            SrSVGObjectBoundingBoxUnitType) override {
    stops = values;
  }
  void UpdateRadialGradient(const char*, const float (&)[6], GradientSpread,
                            float, float, float, float, float,
                            const std::vector<SrStop>& values,
                            SrSVGObjectBoundingBoxUnitType) override {
    stops = values;
  }
};

TEST(SVGDOMUpdates, StopColorKeywordsAreResolvedWhenBuildingBothGradients) {
  for (std::string tag : {"linearGradient", "radialGradient"}) {
    SCOPED_TRACE(tag);
    auto dom = Parse("<defs><" + tag + R"( id="g" color="blue">
        <stop id="s" style="stop-color:currentColor"/>
        <stop offset=".5" stop-color="inherit"/>
        <stop offset="1"/></)" +
                     tag + R"svg(></defs>
        <circle r="4" fill="url(#g)" color="red"/>)svg");
    ASSERT_TRUE(dom);
    auto* g = dom->GetElementById("g");
    auto* s = dom->GetElementById("s");
    const auto black = NSVG_RGB(0, 0, 0);
    const auto blue = NSVG_RGB(0, 0, 255);
    const auto green = NSVG_RGB(0, 255, 0);
    const auto red = NSVG_RGB(255, 0, 0);
    auto check = [&](uint32_t first, uint32_t second) {
      StopColorCanvas canvas;
      dom->Render(&canvas);
      ASSERT_EQ(3u, canvas.stops.size());
      for (const auto& stop : canvas.stops)
        EXPECT_EQ(SERVAL_COLOR, stop.stopColor.type);
      EXPECT_EQ(first, canvas.stops[0].stopColor.color);
      EXPECT_EQ(second, canvas.stops[1].stopColor.color);
      EXPECT_EQ(black, canvas.stops[2].stopColor.color);
    };
    check(blue, black);
    ASSERT_TRUE(dom->SetAttribute(g, "color", "lime"));
    check(green, black);
    ASSERT_TRUE(dom->SetAttribute(g, "stop-color", "red"));
    check(green, red);
    ASSERT_TRUE(dom->SetAttribute(s, "stop-color", "inherit"));
    check(red, red);
    dom->SetComputedColor(s, blue);
    ASSERT_TRUE(dom->SetAttribute(g, "stop-color", "currentColor"));
    check(blue, green);
    ASSERT_TRUE(dom->RemoveAttribute(g, "stop-color"));
    check(black, black);
    ASSERT_TRUE(dom->SetAttribute(s, "stop-color", "currentColor"));
    EXPECT_FALSE(dom->SetAttribute(s, "stop-color", "bogus"));
    check(blue, black);
    dom->SetComputedColor(s, std::nullopt);
    check(green, black);
    ASSERT_TRUE(dom->RemoveAttribute(g, "color"));
    dom->SetDefaultColor(red);
    check(red, black);
    ASSERT_TRUE(dom->RemoveAttribute(s, "stop-color"));
    check(black, black);
  }
}

TEST(SVGDOMUpdates, AnimatedStopColorsReadTheCurrentFrameAndRestoreKeywords) {
  auto dom =
      Parse(R"svg(<defs><linearGradient id="g" color="blue" stop-color="red">
    <stop stop-color="currentColor"><animate attributeName="stop-color"
      to="inherit" dur="2s"/></stop>
    <stop offset=".5" stop-color="inherit"><animate attributeName="stop-color"
      from="currentColor" to="blue" dur="2s"/>
      <set attributeName="color" to="red" dur="2s"/></stop>
    <stop offset="1" stop-color="currentColor"><animate attributeName="stop-color"
      by="#400000" dur="2s"/></stop>
    <set attributeName="color" to="lime" dur="2s"/>
    </linearGradient></defs><circle r="3" fill="url(#g)"/>)svg");
  ASSERT_TRUE(dom);
  StopColorCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(3u, canvas.stops.size());
  EXPECT_EQ(NSVG_RGB(128, 128, 0), canvas.stops[0].stopColor.color);
  EXPECT_EQ(NSVG_RGB(128, 0, 128), canvas.stops[1].stopColor.color);
  EXPECT_EQ(NSVG_RGB(32, 255, 0), canvas.stops[2].stopColor.color);
  dom->Render(&canvas);
  ASSERT_EQ(3u, canvas.stops.size());
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.stops[0].stopColor.color);
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.stops[1].stopColor.color);
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.stops[2].stopColor.color);
}

TEST(SVGDOMUpdates, InvalidDeltasCannotReplaceOrScheduleATrack) {
  auto dom = Parse(R"(<circle r="3" cx="12">
    <animate id="a" attributeName="cx" by="100" dur="2s"/>
    <animate attributeName="visibility" by="hidden" dur="2s" repeatCount="indefinite"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  for (const auto& [name, by] :
       parser::SrSVGDOM::AnimationAttributes{{"visibility", "hidden"},
                                             {"stroke-linejoin", "round"},
                                             {"fill-rule", "evenodd"},
                                             {"display", "none"},
                                             {"stroke-dasharray", "none"},
                                             {"fill", "url(#g) red"},
                                             {"transform", "translate(20)"}}) {
    SCOPED_TRACE(name);
    EXPECT_FALSE(dom->SetAnimationAttributes(
        a,
        {{"attributeName", name}, {"by", by}, {"repeatCount", "indefinite"}}));
  }
  EXPECT_FALSE(dom->SetAnimationAttributes(
      a, {{"attributeName", "fill"}, {"from", "none"}, {"by", "blue"}}));
  EXPECT_FALSE(
      dom->SetAnimationAttributes(a, {{"attributeName", "stroke-dasharray"},
                                      {"from", "2 4"},
                                      {"by", "1 2 3"}}));
  renderer::SrSVGAnimatedRenderer renderer;
  renderer.SetDOM(std::move(dom));
  EXPECT_DOUBLE_EQ(2, renderer.AnimationTimelineEndSeconds());
  renderer.StartAnimationAtTimeSeconds(0);
  ASSERT_TRUE(renderer.OnFrameTimeSeconds(1));
  SampledCircleCanvas canvas;
  renderer.Render(&canvas);
  EXPECT_FLOAT_EQ(62, canvas.cx);
  EXPECT_FALSE(renderer.OnFrameTimeSeconds(300));
  EXPECT_FALSE(renderer.NeedsAnimationFrame());
}

TEST(SVGDOMUpdates,
     InheritedEndpointsUseTheRenderingParentBeforeInterpolation) {
  auto dom = Parse(R"(<defs><g fill="yellow" color="yellow">
      <circle id="c" r="4" fill="white" color="white" stroke="currentColor">
        <animate attributeName="fill" from="inherit" to="blue" dur="2s"/>
        <animate id="color" attributeName="color" values="currentColor;blue" dur="2s"/>
        <animate attributeName="stroke-width" from="inherit" to="8" dur="2s"/>
      </circle></g></defs>
      <use id="u" href="#c" fill="red" color="red" stroke-width="4"/>
      <use href="#c" fill="lime" color="lime" stroke-width="2"/>)");
  ASSERT_TRUE(dom);
  auto check = [&](uint32_t fill, uint32_t stroke) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    dom->Render(&canvas);
    ASSERT_EQ(4u, canvas.draws.size());
    EXPECT_EQ(fill, canvas.draws[0].color);
    EXPECT_EQ(stroke, canvas.draws[0].stroke_color);
    EXPECT_FLOAT_EQ(6, canvas.draws[0].stroke_width);
    EXPECT_EQ(NSVG_RGB(0, 128, 128), canvas.draws[1].color);
    EXPECT_EQ(canvas.draws[1].color, canvas.draws[1].stroke_color);
    EXPECT_FLOAT_EQ(5, canvas.draws[1].stroke_width);
    EXPECT_EQ(NSVG_RGB(255, 255, 255), canvas.draws[2].color);
    EXPECT_EQ(canvas.draws[2].color, canvas.draws[2].stroke_color);
  };
  check(NSVG_RGB(128, 0, 128), NSVG_RGB(128, 0, 128));
  auto* use = dom->GetElementById("u");
  dom->SetComputedColor(use, NSVG_RGB(200, 0, 0));
  ASSERT_TRUE(dom->SetAttribute(use, "fill", "black"));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("color"), "values",
                                "inherit;blue"));
  check(NSVG_RGB(0, 0, 128), NSVG_RGB(100, 0, 128));
}

TEST(SVGDOMUpdates, ContentRetainsLegacyResourceUnitFallbacks) {
  auto dom = Parse(R"(<defs>
    <mask id="m" maskUnits="unknown">
      <set attributeName="maskUnits" to="objectBoundingBox" dur="2s"/>
    </mask>
    <pattern id="base" patternUnits="userSpaceOnUse"/>
    <pattern id="p" href="#base" style="patternUnits:unknown"/>
    </defs>)");
  ASSERT_TRUE(dom);
  auto* mask = static_cast<element::SrSVGMask*>(dom->GetElementById("m"));
  auto* pattern = static_cast<element::SrSVGPattern*>(dom->GetElementById("p"));
  ASSERT_TRUE(mask);
  ASSERT_TRUE(pattern);
  EXPECT_EQ(SR_SVG_OBB_UNIT_TYPE_USER_SPACE_ON_USE, mask->mask_units());
  EXPECT_TRUE(pattern->has_pattern_units());
  EXPECT_EQ(SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX, pattern->pattern_units());
  mask->ApplyAnimations(1, nullptr);
  EXPECT_EQ(SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX, mask->mask_units());
  mask->RestoreAnimatedAttributes();
  EXPECT_EQ(SR_SVG_OBB_UNIT_TYPE_USER_SPACE_ON_USE, mask->mask_units());
  ASSERT_TRUE(dom->SetAttribute(mask, "maskUnits", "objectBoundingBox"));
  EXPECT_FALSE(dom->SetAttribute(mask, "maskUnits", "unknown"));
  EXPECT_EQ(SR_SVG_OBB_UNIT_TYPE_OBJECT_BOUNDING_BOX, mask->mask_units());
}

TEST(SVGDOMUpdates, ContentRetainsFilterParameterInterpolation) {
  auto dom = Parse(R"(<filter>
    <feGaussianBlur id="pair" stdDeviation="1 2">
      <animate attributeName="stdDeviation" from="4 6" to="10 12" dur="2s"/>
    </feGaussianBlur>
    <feGaussianBlur id="scalar">
      <animate attributeName="stdDeviation" from="4" to="10" dur="2s"/>
    </feGaussianBlur>
    <feColorMatrix id="matrix">
      <animate attributeName="values" dur="2s"
        from="1 0 0 0 0 0 1 0 0 0 0 0 1 0 0 0 0 0 1 0"
        to="0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0"/>
    </feColorMatrix>
  </filter>)");
  ASSERT_TRUE(dom);
  auto blur = [&](const char* id) {
    return static_cast<element::SrSVGFeGaussianBlur*>(dom->GetElementById(id));
  };
  auto* pair = blur("pair");
  auto* scalar = blur("scalar");
  auto* matrix =
      static_cast<element::SrSVGFeColorMatrix*>(dom->GetElementById("matrix"));
  ASSERT_TRUE(pair);
  ASSERT_TRUE(scalar);
  ASSERT_TRUE(matrix);
  pair->ApplyAnimations(1, nullptr);
  scalar->ApplyAnimations(1, nullptr);
  matrix->ApplyAnimations(1, nullptr);
  EXPECT_FLOAT_EQ(4, pair->std_deviation_x());
  EXPECT_FLOAT_EQ(6, pair->std_deviation_y());
  EXPECT_FLOAT_EQ(7, scalar->std_deviation_x());
  ASSERT_EQ(20u, matrix->values().size());
  EXPECT_FLOAT_EQ(1, matrix->values()[0]);
  pair->RestoreAnimatedAttributes();
  scalar->RestoreAnimatedAttributes();
  matrix->RestoreAnimatedAttributes();
  EXPECT_FLOAT_EQ(1, pair->std_deviation_x());
  EXPECT_FLOAT_EQ(2, pair->std_deviation_y());
}

TEST(SVGDOMUpdates, InvalidFilterUnitsNeverBecomeRestorationValues) {
  auto dom =
      Parse(R"svg(<defs><filter id="f" filterUnits="bad" primitiveUnits="bad">
    <feOffset dx=".5"/>
    <set id="a" attributeName="filterUnits" to="userSpaceOnUse" dur="2s"/>
    <set id="b" attributeName="primitiveUnits" to="objectBoundingBox" dur="2s"/>
    </filter></defs><rect width="50" height="50" filter="url(#f)"/>)svg");
  ASSERT_TRUE(dom);
  struct Models : RecordingCanvas {
    std::vector<float> widths, offsets;
    bool SupportsFilters() const override { return true; }
    bool SupportsFilterModel(const canvas::SrFilterModel&) const override {
      return true;
    }
    bool TryBeginFilterLayer(const SrSVGBox*,
                             const canvas::SrFilterModel& model) override {
      widths.push_back(model.region.width);
      if (!model.primitives.empty())
        offsets.push_back(model.primitives.front().dx);
      return false;
    }
  };
  auto check = [&] {
    Models canvas;
    dom->Render(&canvas);
    dom->RenderAtTime(&canvas, 1);
    dom->RenderAtTime(&canvas, 3);
    dom->Render(&canvas);
    ASSERT_EQ(4u, canvas.widths.size());
    for (size_t i = 0; i < canvas.widths.size(); ++i)
      EXPECT_FLOAT_EQ(i == 1 ? 240.f : 60.f, canvas.widths[i]);
    EXPECT_EQ((std::vector<float>{.5f, 25, .5f, .5f}), canvas.offsets);
    EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  };
  check();
  auto* f = dom->GetElementById("f");
  ASSERT_TRUE(dom->SetAttribute(f, "filterUnits", "objectBoundingBox"));
  ASSERT_TRUE(dom->SetAttribute(f, "primitiveUnits", "userSpaceOnUse"));
  for (auto* key : {"filterUnits", "primitiveUnits"})
    EXPECT_FALSE(dom->SetAttribute(f, key, "unknown"));
  for (auto* key : {"a", "b"}) {
    auto* track = dom->GetElementById(key);
    EXPECT_FALSE(dom->SetAttribute(track, "to", "bad"));
    EXPECT_FALSE(
        dom->SetAnimationAttributes(track, {{"to", "bad"}, {"dur", "10s"}}));
  }
  check();
}

TEST(SVGDOMUpdates, AnimatedRectRadiiDoNotReadEachOthersSamples) {
  struct Radii : RecordingCanvas {
    std::vector<float> radii;
    void DrawRect(const char*, float, float, float rx, float ry, float, float,
                  const SrSVGRenderState&) override {
      radii.push_back(rx);
      radii.push_back(ry);
    }
  };
  auto dom = Parse(R"(<rect width="100" height="100" id="r" rx="20">
    <animate id="y" attributeName="ry" to="40" dur="2s"/>
    <animate id="x" attributeName="rx" from="20" to="40" dur="4s"/></rect>)");
  ASSERT_TRUE(dom);
  auto* r = dom->GetElementById("r");
  auto check = [&](float base) {
    Radii canvas;
    dom->RenderAtTime(&canvas, 1);
    dom->RenderAtTime(&canvas, 3);
    dom->Render(&canvas);
    // Only geometry falls back to rx once the ry animation is gone.
    EXPECT_EQ((std::vector<float>{25, 20, 35, 35, base, base}), canvas.radii);
  };
  check(20);
  ASSERT_TRUE(dom->RemoveAttribute(r, "rx"));
  check(0);
  ASSERT_TRUE(dom->SetAttribute(r, "rx", "10"));
  ASSERT_TRUE(
      dom->MoveBefore(r, dom->GetElementById("x"), dom->GetElementById("y")));
  check(10);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("x"), "begin", "2s"));
  Radii canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_EQ((std::vector<float>{10, 20}), canvas.radii);
}

TEST(SVGDOMUpdates, OnlyEffectiveEndpointsConstrainTheAnimation) {
  auto dom = Parse(R"(<circle r="4" cx="7">
    <animate id="a" attributeName="cx" from="20" to="160" by="bad" dur="2s"/>
    <animateTransform id="t" type="rotate" from="0 10 10" to="90 10 10" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  SampledCircleCanvas sample;
  dom->RenderAtTime(&sample, 1);
  EXPECT_FLOAT_EQ(90, sample.cx);
  auto* a = dom->GetElementById("a");
  ASSERT_TRUE(dom->SetAnimationAttributes(
      a, {{"attributeName", "fill"}, {"values", "red;blue"}}));
  ASSERT_TRUE(dom->SetAnimationAttributes(a, {{"dur", "4s"}}));
  ASSERT_TRUE(dom->SetAnimationAttributes(
      dom->GetElementById("t"),
      {{"values", "0 0;100 0"}, {"type", "translate"}}));
  EXPECT_FALSE(dom->SetAnimationAttributes(a, {{"values", "bad;blue"}}));
  EXPECT_DOUBLE_EQ(4, dom->AnimationTimelineEndSeconds());
  dom->RenderAtTime(&sample, 1);
  EXPECT_FLOAT_EQ(7, sample.cx);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->RenderAtTime(&canvas, 2);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_FLOAT_EQ(50, canvas.draws[0].matrix[4]);
  EXPECT_EQ(NSVG_RGB(128, 0, 128), canvas.draws[1].color);
}

TEST(SVGDOMUpdates, RejectsInvalidBoundEffectsBeforeChangingTheTrack) {
  auto dom = Parse(R"(<defs><filter><feOffset id="off" dx="2"/>
      <feGaussianBlur id="blur"/><feColorMatrix id="matrix"/>
    </filter><marker id="mark"/></defs>
    <circle id="c" r="4" cx="7"/>
    <animate id="a" href="#c" attributeName="cx" values="0;100" dur="2s"/>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  for (const auto& edits : std::vector<parser::SrSVGDOM::AnimationAttributes>{
           {{"attributeName", "width"}, {"repeatCount", "indefinite"}},
           {{"attributeName", "fill-rule"}, {"values", "bad;bogus"}},
           {{"href", "#off"}, {"attributeName", "dx"}, {"values", "1px;3px"}},
           {{"href", "#off"}, {"attributeName", "dx"}, {"values", "bad;3"}},
           {{"href", "#blur"},
            {"attributeName", "stdDeviation"},
            {"values", "1;-2"}},
           {{"href", "#matrix"},
            {"attributeName", "values"},
            {"values", "1;2 3"}},
           {{"href", "#mark"},
            {"attributeName", "orient"},
            {"values", "auto;45px"}},
           {{"href", "#mark"},
            {"attributeName", "markerWidth"},
            {"values", "1;bad"}},
           {{"href", "#off"}, {"attributeName", "cx"}}}) {
    EXPECT_FALSE(dom->SetAnimationAttributes(a, edits));
    EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
    SampledCircleCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    EXPECT_FLOAT_EQ(50, canvas.cx);
  }
  ASSERT_TRUE(dom->SetAnimationAttributes(
      a, {{"href", "#off"}, {"attributeName", "dx"}, {"values", "1;3"}}));
  EXPECT_FALSE(dom->SetAttribute(a, "values", "1;3px"));
  ASSERT_TRUE(dom->SetAnimationAttributes(a, {{"href", "#c"},
                                              {"attributeName", "fill-rule"},
                                              {"values", "nonzero;evenodd"}}));
  EXPECT_FALSE(dom->SetAttribute(a, "to", "bad"));
}

TEST(SVGDOMUpdates, RebindingResolvesThePropertyOnTheNewTarget) {
  auto dom = Parse(R"(<rect id="wrong" width="20" height="10"/>
    <circle id="right" r="3" cx="7"/>
    <animate id="a" href="#wrong" attributeName="cx" values="0;100"
      dur="2s" repeatCount="indefinite"/>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAnimationAttributes(a, {{"href", "#later"}}));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  auto* wrong = dom->GetElementById("wrong");
  ASSERT_TRUE(dom->SetAttribute(wrong, "id", "later"));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->RemoveAttribute(wrong, "id"));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("right"), "id", "later"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(50, canvas.cx);
}

TEST(SVGDOMUpdates, MissingBindingsSuspendRegardlessOfQueuedFrames) {
  enum class Gap { kNoQuery, kQuery, kQueuedFrame };
  enum class Missing { kGeometry, kPathId, kTargetId };
  for (auto missing :
       {Missing::kGeometry, Missing::kPathId, Missing::kTargetId}) {
    const bool motion = missing != Missing::kTargetId;
    for (auto gap : {Gap::kNoQuery, Gap::kQuery, Gap::kQueuedFrame}) {
      auto dom = Parse(
          motion
              ? R"(<defs><path id="p" d="M0 0L100 0"/></defs>
        <circle r="3"><animateMotion dur="2s" repeatCount="indefinite">
          <mpath href="#p"/></animateMotion></circle>)"
              :
              R"(<circle id="c" cx="10" r="3"/><animate href="#c" attributeName="cx"
          from="0" to="100" dur="2s" repeatCount="indefinite"/>)");
      ASSERT_TRUE(dom);
      auto* live = dom.get();
      const char* id = motion ? "p" : "c";
      auto* node = live->GetElementById(id);
      const char* key = missing == Missing::kGeometry ? "d" : "id";
      const char* value = missing == Missing::kGeometry ? "M0 0L100 0" : id;
      renderer::SrSVGAnimatedRenderer renderer;
      renderer.SetDOM(std::move(dom));
      renderer.StartAnimationAtTimeSeconds(0);
      ASSERT_TRUE(renderer.OnFrameTimeSeconds(1));
      ASSERT_TRUE(live->RemoveAttribute(node, key));
      if (gap == Gap::kQueuedFrame)
        EXPECT_FALSE(renderer.OnFrameTimeSeconds(10));
      if (gap != Gap::kNoQuery) {
        EXPECT_DOUBLE_EQ(0, renderer.AnimationTimelineEndSeconds());
        EXPECT_DOUBLE_EQ(1, renderer.CurrentAnimationSeconds());
        EXPECT_FALSE(renderer.NeedsAnimationFrame());
        RecordingCanvas canvas;
        renderer.Render(&canvas);
        ASSERT_EQ(1u, canvas.draws.size());
        EXPECT_FLOAT_EQ(0, canvas.draws.front().matrix[4]);
      }
      ASSERT_TRUE(live->SetAttribute(node, key, value));
      EXPECT_TRUE(renderer.NeedsAnimationFrame());
      auto check = [&](double time, float position) {
        EXPECT_DOUBLE_EQ(time, renderer.CurrentAnimationSeconds());
        SampledCircleCanvas canvas;
        if (motion) {
          RecordingCanvas sample;
          renderer.Render(&sample);
          ASSERT_EQ(1u, sample.draws.size());
          EXPECT_FLOAT_EQ(position, sample.draws[0].matrix[4]);
        } else {
          renderer.Render(&canvas);
          EXPECT_FLOAT_EQ(position, canvas.cx);
        }
      };
      check(1, 50);
      ASSERT_TRUE(renderer.OnFrameTimeSeconds(11));
      check(1, 50);
      ASSERT_TRUE(renderer.OnFrameTimeNanos(11500000000LL));
      check(1.5, 75);
      ASSERT_TRUE(live->RemoveAttribute(node, key));
      renderer.StopAnimation();
      ASSERT_TRUE(live->SetAttribute(node, key, value));
      EXPECT_FALSE(renderer.OnFrameTimeSeconds(12));
      EXPECT_FALSE(renderer.NeedsAnimationFrame());
      EXPECT_FALSE(renderer.IsRunning());
      renderer.StartAnimationAtTimeSeconds(13);
      ASSERT_TRUE(renderer.OnFrameTimeSeconds(13.25));
      check(1.75, 87.5f);
    }
  }
}

TEST(SVGDOMUpdates, RetargetingAndIndependentTracksKeepTheClockContinuous) {
  auto dom = Parse(R"(<circle id="c" r="5"/><circle id="d" r="5"/>
    <animate id="a" href="#c" attributeName="cx" values="0;100" dur="8s"/>
    <animate id="b" href="#d" attributeName="cy" values="0;100" dur="8s"/>)");
  ASSERT_TRUE(dom);
  auto* live = dom.get();
  auto* c = live->GetElementById("c");
  renderer::SrSVGAnimatedRenderer renderer;
  renderer.SetDOM(std::move(dom));
  renderer.StartAnimationAtTimeSeconds(0);
  ASSERT_TRUE(renderer.OnFrameTimeSeconds(1));
  ASSERT_TRUE(live->RemoveAttribute(c, "id"));
  ASSERT_TRUE(live->SetAttribute(c, "id", "c"));
  ASSERT_TRUE(renderer.OnFrameTimeSeconds(2));
  EXPECT_DOUBLE_EQ(2, renderer.CurrentAnimationSeconds());
  ASSERT_TRUE(live->RemoveChild(live->GetElementById("b")));
  ASSERT_TRUE(live->SetAnimationAttributes(live->GetElementById("a"),
                                           {{"href", "#d"}, {"dur", "10s"}}));
  ASSERT_TRUE(renderer.OnFrameTimeSeconds(3));
  EXPECT_DOUBLE_EQ(3, renderer.CurrentAnimationSeconds());
  SampledCircleCanvas canvas;
  renderer.Render(&canvas);
  EXPECT_FLOAT_EQ(30, canvas.cx);
}

TEST(SVGDOMUpdates, AnimationBatchCommitsBindingTimingAndValuesTogether) {
  auto dom = Parse(
      R"(<circle id="a" r="3" fill="red"/><circle id="b" r="3" fill="green"/>
    <animate id="track" xlink:href="#a" attributeName="fill" values="red;blue" dur="2s"/>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("track");
  auto check = [&](double end, uint32_t a, uint32_t b) {
    EXPECT_DOUBLE_EQ(end, dom->AnimationTimelineEndSeconds());
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    ASSERT_EQ(2u, canvas.draws.size());
    EXPECT_EQ(a, canvas.draws[0].color);
    EXPECT_EQ(b, canvas.draws[1].color);
  };
  auto previous = [&] {
    check(2, NSVG_RGB(128, 0, 128), NSVG_RGB(0, 128, 0));
  };
  previous();
  for (const auto& bad : std::vector<parser::SrSVGDOM::AnimationAttributes>{
           {{"href", "#b"}, {"dur", "3s"}, {"values", "red;bad"}},
           {{"href", "#b"}, {"attributeName", "cx"}},
           {{"href", "#b"}, {"dur", "1s"}, {"keyTimes", "0;.3;1"}},
           {{"href", "#b"}, {"dur", "1s"}, {"dur", "2s"}},
           {{"id", "other"}},
           {{"style", "fill:red"}},
           {{"values", ""}}}) {
    EXPECT_FALSE(dom->SetAnimationAttributes(track, bad));
    EXPECT_EQ(track, dom->GetElementById("track"));
    previous();
  }
  ASSERT_TRUE(dom->SetAnimationAttributes(
      track, {{"href", "#b"}, {"dur", "4s"}, {"values", "black;white"}}));
  check(4, NSVG_RGB(255, 0, 0), NSVG_RGB(64, 64, 64));
  ASSERT_TRUE(dom->RemoveAttribute(track, "href"));
  check(4, NSVG_RGB(64, 64, 64), NSVG_RGB(0, 128, 0));
  EXPECT_FALSE(dom->SetAnimationAttributes(dom->Root(), {{"dur", "1s"}}));
  auto removed = dom->RemoveChild(track);
  EXPECT_FALSE(dom->SetAnimationAttributes(removed.get(), {{"dur", "1s"}}));
  EXPECT_EQ(0, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, RendererTracksLiveEditsWithoutResettingTheClock) {
  auto dom = Parse(R"(<circle id="c" r="5" cx="10"/>)");
  ASSERT_TRUE(dom);
  auto* live = dom.get();
  renderer::SrSVGAnimatedRenderer renderer;
  renderer.SetDOM(std::move(dom));
  EXPECT_FALSE(renderer.HasAnimations());
  auto track = live->CreateElement("animate");
  auto* a = track.get();
  ASSERT_TRUE(live->InsertBefore(live->GetElementById("c"), track));
  ASSERT_TRUE(live->SetAnimationAttributes(
      a, {{"values", "0;100"}, {"attributeName", "cx"}, {"dur", "2s"}}));
  renderer.StartAnimationAtTimeSeconds(0);
  ASSERT_TRUE(renderer.OnFrameTimeSeconds(1));
  SampledCircleCanvas canvas;
  renderer.Render(&canvas);
  EXPECT_FLOAT_EQ(50, canvas.cx);
  ASSERT_TRUE(live->SetAttribute(a, "dur", "4s"));
  EXPECT_DOUBLE_EQ(4, renderer.AnimationTimelineEndSeconds());
  EXPECT_DOUBLE_EQ(1, renderer.CurrentAnimationSeconds());
  renderer.Render(&canvas);
  EXPECT_FLOAT_EQ(25, canvas.cx);
  ASSERT_TRUE(live->SetAttribute(a, "repeatCount", "indefinite"));
  EXPECT_TRUE(std::isinf(renderer.AnimationTimelineEndSeconds()));
  EXPECT_TRUE(renderer.NeedsAnimationFrame());
  ASSERT_TRUE(live->RemoveChild(a));
  EXPECT_FALSE(renderer.NeedsAnimationFrame());
  EXPECT_FALSE(renderer.HasAnimations());
  EXPECT_DOUBLE_EQ(0, renderer.AnimationTimelineEndSeconds());
  renderer.Render(&canvas);
  EXPECT_FLOAT_EQ(10, canvas.cx);
}

TEST(SVGDOMUpdates, IncompleteAndInvalidTracksDoNotExtendPlayback) {
  auto dom = Parse(R"(<circle id="dot" r="5" cx="7">
    <animate id="a" attributeName="cx" dur="2s" repeatCount="indefinite"/>
    <animateMotion dur="2s" repeatCount="indefinite"><mpath href="#p"/></animateMotion>
    </circle><defs><path id="p"><set id="s" attributeName="d"
    from="M0 0L80 0" dur="2s" fill="freeze"/></path></defs>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto* s = dom->GetElementById("s");
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(a, "values", "0;100"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  EXPECT_FALSE(dom->SetAttribute(a, "attributeName", "fill"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  ASSERT_TRUE(dom->RemoveAttribute(a, "values"));
  ASSERT_TRUE(dom->SetAttribute(a, "attributeName", "fill"));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(s, "to", "M0 0L80 0"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 3);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(40, canvas.draws.front().matrix[4]);
  ASSERT_TRUE(dom->SetAttribute(s, "fill", "remove"));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  auto invalid = Parse(R"(<defs><path id="p"><set attributeName="d" to="bogus"
    dur="2s" fill="freeze"/></path></defs><circle r="3"><animateMotion dur="2s"
    repeatCount="indefinite"><mpath href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(invalid);
  EXPECT_DOUBLE_EQ(0, invalid->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, CommonDeclarationsAndAnimationEndpointsShareValidation) {
  auto dom = Parse(
      R"svg(<g stroke-width="10"><circle id="dot" r="3" stroke="blue" stroke-width="2">
    <set id="w" attributeName="stroke-width" to="5" dur="2s"/>
    <set id="cap" attributeName="stroke-linecap" to="round" dur="2s"/>
    <set id="t" attributeName="transform" to="translate(50)" dur="2s"/>
    </circle></g>)svg");
  ASSERT_TRUE(dom);
  auto* dot = dom->GetElementById("dot");
  for (const auto& [id, name] :
       parser::SrSVGDOM::AnimationAttributes{{"w", "stroke-width"},
                                             {"cap", "stroke-linecap"},
                                             {"t", "transform"}}) {
    EXPECT_FALSE(dom->SetAttribute(dot, name.c_str(), "bad"));
    EXPECT_FALSE(dom->SetAttribute(dom->GetElementById(id), "to", "bad"));
  }
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("w"), "to", "inherit"));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_FLOAT_EQ(10, canvas.draws[0].stroke_width);
  EXPECT_EQ(SR_SVG_STROKE_CAP_ROUND, canvas.draws[0].stroke_cap);
  EXPECT_FLOAT_EQ(50, canvas.draws[0].matrix[4]);
  EXPECT_FLOAT_EQ(2, canvas.draws[1].stroke_width);
  EXPECT_FLOAT_EQ(0, canvas.draws[1].matrix[4]);
}

TEST(SVGDOMUpdates, ParsedBasesSurviveCompetingTracksAndSeeks) {
  auto dom = Parse(R"svg(<path id="p" d="M0 0L20 20" fill="blue" stroke="black">
    <animate attributeName="d" values="M0 0L10 10;M0 0L90 90" dur="2s"/>
    <set attributeName="fill" to="red" dur="2s"/>
    <set attributeName="fill" to="lime" begin="1s" dur="1s"/>
    <set attributeName="stroke-dasharray" to="4 3" dur="2s"/>
    </path>)svg");
  ASSERT_TRUE(dom);
  auto* path = static_cast<element::SrSVGPath*>(dom->GetElementById("p"));
  ASSERT_TRUE(path);
  auto check = [&](uint32_t base) {
    const auto* original = path->path_data();
    const auto* paint = path->fill_;
    ASSERT_TRUE(original);
    ASSERT_TRUE(paint);
    RecordingCanvas canvas;
    for (double t : {1.5, .5, 3., .5}) {
      dom->RenderAtTime(&canvas, t);
      // The original resources stay alive throughout the sample.
      ASSERT_EQ(original, path->path_data());
      ASSERT_EQ(paint, path->fill_);
      EXPECT_FALSE(path->has_stroke_dash_array_);
    }
    dom->Render(&canvas);
    ASSERT_EQ(5u, canvas.draws.size());
    EXPECT_EQ(NSVG_RGB(0, 255, 0), canvas.draws[0].color);
    EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[1].color);
    EXPECT_EQ(base, canvas.draws[2].color);
    EXPECT_EQ(base, canvas.draws[4].color);
    EXPECT_EQ((std::vector<float>{4, 3}), canvas.draws[0].stroke_dash_array);
    EXPECT_TRUE(canvas.draws[4].stroke_dash_array.empty());
  };
  check(NSVG_RGB(0, 0, 255));
  ASSERT_TRUE(dom->SetAttribute(path, "d", "M0 0L40 40"));
  ASSERT_TRUE(dom->SetAttribute(path, "fill", "yellow"));
  check(NSVG_RGB(255, 255, 0));
}

TEST(SVGDOMUpdates, PaintFallbackSurvivesInlineStyleAndLiveEdits) {
  auto dom = Parse(R"svg(<defs><linearGradient id="g"/></defs>
    <circle id="c" r="4" style="fill:url(#g) red;stroke:url(#g) none">
      <set id="a" attributeName="fill" to="blue" dur="1s"/>
    </circle>)svg");
  ASSERT_TRUE(dom);
  auto* c = dom->GetElementById("c");
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, .5);
  dom->RenderAtTime(&canvas, 2);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[0].color);
  EXPECT_EQ(SERVAL_PAINT_IRI, canvas.draws[1].fill_type);
  EXPECT_EQ(SERVAL_PAINT_IRI, canvas.draws[1].stroke_type);
  auto* gradient = dom->GetElementById("g");
  ASSERT_TRUE(dom->SetAttribute(gradient, "id", "other"));
  dom->Render(&canvas);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws.back().color);
  EXPECT_EQ(SERVAL_PAINT_NONE, canvas.draws.back().stroke_type);
  EXPECT_FALSE(dom->SetAttribute(c, "fill", "url(#g) bogus"));
  ASSERT_TRUE(dom->SetAttribute(c, "fill", "url(#g) currentColor"));
  dom->SetComputedColor(c, NSVG_RGB(1, 2, 3));
  dom->Render(&canvas);
  EXPECT_EQ(NSVG_RGB(1, 2, 3), canvas.draws.back().color);
  ASSERT_TRUE(dom->SetAttribute(gradient, "id", "g"));
  dom->Render(&canvas);
  EXPECT_EQ(SERVAL_PAINT_IRI, canvas.draws.back().fill_type);
}

TEST(SVGDOMUpdates, InvalidLivePaintPreservesBaseAndInheritedColor) {
  auto dom = Parse(R"(<g id="g" color="red"><circle id="c" r="5"
      fill="currentColor" stroke="blue"><set attributeName="fill"
      to="lime" dur="1s"/></circle></g>
      <defs><linearGradient><stop id="s" stop-color="blue"/></linearGradient>
      <filter><feFlood id="f" flood-color="red"/></filter></defs>)");
  ASSERT_TRUE(dom);
  auto* c = dom->GetElementById("c");
  EXPECT_FALSE(dom->SetAttribute(c, "fill", "bogus"));
  EXPECT_FALSE(dom->SetAttribute(c, "stroke", "url()"));
  EXPECT_FALSE(dom->SetAttribute(dom->GetElementById("g"), "color", "bad"));
  EXPECT_FALSE(
      dom->SetAttribute(dom->GetElementById("s"), "stop-color", "bad"));
  EXPECT_FALSE(
      dom->SetAttribute(dom->GetElementById("f"), "flood-color", "bad"));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 0);
  dom->RenderAtTime(&canvas, 2);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(0, 255, 0), canvas.draws[0].color);
  EXPECT_EQ(NSVG_RGB(255, 0, 0), canvas.draws[1].color);
  EXPECT_EQ(NSVG_RGB(0, 0, 255), canvas.draws[1].stroke_color);
}

TEST(SVGDOMUpdates, MotionPathOnlySchedulesForGeometryTracks) {
  auto dom = Parse(R"(<defs><path id="p" d="M0 0L100 0">
    <set attributeName="fill" to="red" dur="2s"/></path></defs>
    <circle r="4"><animateMotion dur="2s" repeatCount="indefinite">
      <mpath href="#p"/></animateMotion></circle>
    <set id="geometry" href="#p" attributeName="d" begin="1s"
      to="M0 0L100 0" dur="3s"/>)");
  ASSERT_TRUE(dom);
  auto* path = dom->GetElementById("p");
  auto* track = dom->GetElementById("geometry");
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  ASSERT_TRUE(dom->RemoveAttribute(path, "d"));
  EXPECT_DOUBLE_EQ(4, dom->AnimationTimelineEndSeconds());
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(50, canvas.draws[0].matrix[4]);
  ASSERT_TRUE(dom->SetAttribute(track, "fill", "freeze"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  ASSERT_TRUE(dom->RemoveChild(track));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(path, "d", "M0 0L80 0"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  ASSERT_TRUE(dom->RemoveAttribute(path, "d"));
  renderer::SrSVGAnimatedRenderer renderer;
  renderer.SetDOM(std::move(dom));
  renderer.StartAnimationAtTimeSeconds(0);
  renderer.OnFrameTimeSeconds(3);
  EXPECT_FALSE(renderer.NeedsAnimationFrame());
}

TEST(SVGDOMUpdates, InvalidLiveEndpointsAndValuesLeaveTracksIntact) {
  auto dom = Parse(R"(<circle cx="10" r="5" stroke="red" stroke-width="5">
    <animate id="x" attributeName="cx" to="50" dur="2s"/>
    <animate id="w" attributeName="stroke-width" values="10;30" dur="2s"/>
    <animateTransform id="t" type="translate" values="0 0;30 30" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* x = dom->GetElementById("x");
  EXPECT_FALSE(dom->SetAttribute(x, "attributeName", "bogus"));
  for (const char* name : {"from", "to", "by"})
    EXPECT_FALSE(dom->SetAttribute(x, name, "bogus"));
  auto* w = dom->GetElementById("w");
  EXPECT_FALSE(dom->SetAttribute(w, "values", "10;-30"));
  auto* t = dom->GetElementById("t");
  EXPECT_FALSE(dom->SetAttribute(t, "values", "0 0;70 70 70"));
  EXPECT_FALSE(dom->SetAttribute(t, "to", "1 2 3"));
  SampledCircleCanvas circle;
  dom->RenderAtTime(&circle, 1);
  EXPECT_FLOAT_EQ(30, circle.cx);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(20, canvas.draws[0].stroke_width);
  EXPECT_FLOAT_EQ(15, canvas.draws[0].matrix[4]);
  ASSERT_TRUE(dom->SetAttribute(x, "to", "-10"));
  ASSERT_TRUE(dom->SetAttribute(w, "by", "-5"));
  EXPECT_FALSE(dom->SetAttribute(t, "type", "rotate"));
  ASSERT_TRUE(dom->SetAnimationAttributes(
      t, {{"type", "rotate"}, {"values", "0;90 5 5"}}));
  EXPECT_FALSE(dom->SetAttribute(t, "from", "90 5"));
}

TEST(SVGDOMUpdates, CurrentColorEndpointsResampleForEachInstance) {
  auto dom = Parse(R"(<defs><circle id="dot" r="3" fill="blue" stroke="red">
    <animate id="a" attributeName="fill" to="currentColor" dur="2s"/>
    <animate attributeName="stroke" values="currentColor;blue" dur="2s"/>
    </circle></defs><use id="u" href="#dot" color="red"/>
    <use href="#dot" color="lime"/>)");
  ASSERT_TRUE(dom);
  auto check = [&](uint32_t first) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    ASSERT_EQ(2u, canvas.draws.size());
    EXPECT_EQ(first, canvas.draws[0].color);
    EXPECT_EQ(first, canvas.draws[0].stroke_color);
    EXPECT_EQ(NSVG_RGB(0, 128, 128), canvas.draws[1].color);
    EXPECT_EQ(NSVG_RGB(0, 128, 128), canvas.draws[1].stroke_color);
  };
  check(NSVG_RGB(128, 0, 128));
  dom->SetComputedColor(dom->GetElementById("u"), NSVG_RGB(200, 0, 0));
  check(NSVG_RGB(100, 0, 128));
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("a"), "from", "currentColor"));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("a"), "to", "blue"));
  check(NSVG_RGB(100, 0, 128));
}

TEST(SVGDOMUpdates, LiveTrackCanChangeAttributeBeforeRetargeting) {
  auto dom = Parse(R"(<defs><linearGradient id="g"><stop id="s" offset=".2"/>
    </linearGradient></defs><circle r="5"><animate id="a" attributeName="cx"
    by=".4" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto* stop = static_cast<element::SrSVGStop*>(dom->GetElementById("s"));
  ASSERT_TRUE(stop);
  EXPECT_FALSE(dom->SetAttribute(a, "attributeName", "offset"));
  auto update = dom->BeginUpdate();
  ASSERT_TRUE(dom->SetAttribute(a, "attributeName", "offset"));
  ASSERT_TRUE(dom->SetAttribute(a, "href", "#s"));
  ASSERT_TRUE(update.Commit());
  EXPECT_FALSE(dom->SetAttribute(a, "by", "10px"));
  SrSVGRenderContext context{};
  stop->ApplyAnimations(1, nullptr);
  EXPECT_FLOAT_EQ(.4f, stop->offset(context));
  stop->RestoreAnimatedAttributes();
  EXPECT_FLOAT_EQ(.2f, stop->offset(context));
}

TEST(SVGDOMUpdates, ColorInheritTracksParentAndUseAfterLiveEdits) {
  auto dom = Parse(R"(<g id="g" color="red">
    <circle id="c" r="3" color="red" style="color:inherit" fill="currentColor"/>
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

TEST(SVGDOMUpdates, InvalidKeysDoNotRequestFramesAndCanRecover) {
  auto dom = Parse(R"(<circle cx="5" r="3">
    <animate id="a" attributeName="cx" values="10;50" keyTimes=".2;1"
             dur="2s" repeatCount="indefinite"/></circle>)");
  ASSERT_TRUE(dom);
  auto* track = dom->GetElementById("a");
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(track, "calcMode", "paced"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  EXPECT_FALSE(dom->SetAttribute(track, "calcMode", "linear"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  ASSERT_TRUE(dom->SetAnimationAttributes(
      track, {{"calcMode", "linear"}, {"keyTimes", "0;1"}}));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(30, canvas.cx);
  EXPECT_FALSE(dom->SetAttribute(track, "values", "10;30;50"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  ASSERT_TRUE(dom->RemoveAttribute(track, "values"));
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

float SampleCircleX(parser::SrSVGDOM& dom, double seconds) {
  SampledCircleCanvas canvas;
  dom.RenderAtTime(&canvas, seconds);
  return canvas.cx;
}

TEST(SVGDOMUpdates, MotionPathWithoutKeyPointsHonorsDiscreteAndSpline) {
  auto dom = Parse(R"(<circle r="3">
    <animateMotion id="a" path="M0 0 H20 H100" dur="2s" fill="freeze"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto sample = [&](double time) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, time);
    return canvas.draws.at(0).matrix[4];
  };
  EXPECT_FLOAT_EQ(50, sample(1));
  ASSERT_TRUE(dom->SetAttribute(a, "calcMode", "discrete"));
  EXPECT_FLOAT_EQ(0, sample(.5));
  EXPECT_FLOAT_EQ(20, sample(1));
  EXPECT_FLOAT_EQ(100, sample(1.5));
  // Curve tessellation must not introduce extra discrete steps.
  ASSERT_TRUE(dom->SetAttribute(a, "path", "M0 0 Q10 20 20 0 H100"));
  EXPECT_FLOAT_EQ(20, sample(1));
  ASSERT_TRUE(dom->SetAttribute(a, "keyTimes", "0;.2;.8"));
  EXPECT_FALSE(dom->SetAttribute(a, "keyTimes", "0;1"));
  EXPECT_FLOAT_EQ(20, sample(.5));
  EXPECT_FLOAT_EQ(20, sample(1.5));
  EXPECT_FLOAT_EQ(100, sample(2));
  ASSERT_TRUE(dom->SetAnimationAttributes(a, {{"path", "M0 0 H100"},
                                              {"calcMode", "spline"},
                                              {"keyTimes", "0;1"},
                                              {"keySplines", ".42 0 1 1"}}));
  EXPECT_NEAR(31.536, sample(1), .001);
  ASSERT_TRUE(dom->SetAttribute(a, "keyPoints", "0;1"));
  EXPECT_NEAR(31.536, sample(1), .001);
  ASSERT_TRUE(dom->RemoveAttribute(a, "keyPoints"));
  EXPECT_NEAR(31.536, sample(1), .001);
  ASSERT_TRUE(dom->SetAnimationAttributes(
      a, {{"keyTimes", "0;.8;1"}, {"keySplines", ".42 0 1 1;0 0 1 1"}}));
  EXPECT_NEAR(31.536, sample(1), .001);
  EXPECT_NEAR(80, sample(1.6), .001);
  ASSERT_TRUE(dom->SetAttribute(a, "calcMode", "paced"));
  EXPECT_FLOAT_EQ(50, sample(1));
}

TEST(SVGDOMUpdates, DiscreteMotionFollowsEditedMPathVertices) {
  auto dom = Parse(R"(<defs><path id="p" d="M0 0 H20 H100"/></defs>
    <circle r="3"><animateMotion dur="2s" calcMode="discrete" keyTimes="0;.3;.7">
    <mpath href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  renderer::SrSVGPlaybackState clock;
  dom->AttachPlaybackState(clock);
  clock.StartAtTimeSeconds(0);
  EXPECT_TRUE(clock.NeedsAnimationFrame());
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("p"), "d", "M0 0 H80 H100"));
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_FLOAT_EQ(20, canvas.draws[0].matrix[4]);
  EXPECT_FLOAT_EQ(80, canvas.draws[1].matrix[4]);
  EXPECT_FLOAT_EQ(0, canvas.draws[2].matrix[4]);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("p"), "d", "M0 0 H100"));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  EXPECT_FALSE(clock.NeedsAnimationFrame());
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(0, canvas.draws.back().matrix[4]);
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("p"), "d", "M0 0 H60 H100"));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  EXPECT_TRUE(clock.NeedsAnimationFrame());
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(60, canvas.draws.back().matrix[4]);
}

TEST(SVGDOMUpdates, MotionMovesDoNotAddDiscreteTimeKeys) {
  for (bool reference : {false, true}) {
    const std::string route =
        reference ? R"(><mpath href="#p"/>)" : R"(path="M0 0 M10 0 H30 H100">)";
    auto dom = Parse(R"(<defs><path id="p" d="M0 0 M10 0 H30 H100"/></defs>
      <circle r="3"><animateMotion id="a" dur="2s" calcMode="discrete"
      fill="freeze" keyTimes="0;.4;.8" )" +
                     route + "</animateMotion></circle>");
    ASSERT_TRUE(dom);
    auto* target = dom->GetElementById(reference ? "p" : "a");
    auto set = [&](const char* d) {
      return dom->SetAttribute(target, reference ? "d" : "path", d);
    };
    renderer::SrSVGPlaybackState clock;
    dom->AttachPlaybackState(clock);
    clock.Start();
    auto check = [&](float start, float mid, float end) {
      EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
      EXPECT_TRUE(clock.NeedsAnimationFrame());
      RecordingCanvas canvas;
      for (double t : {0., 1., 2.})
        dom->RenderAtTime(&canvas, t);
      ASSERT_EQ(3u, canvas.draws.size());
      EXPECT_FLOAT_EQ(start, canvas.draws[0].matrix[4]);
      EXPECT_FLOAT_EQ(mid, canvas.draws[1].matrix[4]);
      EXPECT_FLOAT_EQ(end, canvas.draws[2].matrix[4]);
    };
    check(10, 30, 100);
    ASSERT_TRUE(set("M10 0 H40 M80 0 H120"));
    check(10, 40, 120);
    // Same number of operations, but one more timed vertex.
    EXPECT_EQ(reference, set("M10 0 H40 H80 H120"));
    if (reference) {
      EXPECT_FALSE(clock.NeedsAnimationFrame());
      EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
    } else {
      check(10, 40, 120);
    }
    ASSERT_TRUE(set("M5 0 M20 0 H50 H120"));
    check(20, 50, 120);
  }
}

TEST(SVGDOMUpdates, MotionReferenceValidatesKeysAgainstFinalStaticPath) {
  auto dom = Parse(R"(<defs><path id="p" d="M10 0 H30 H100"/></defs>
    <circle r="3"><animateMotion id="a" dur="2s" calcMode="discrete"
      keyTimes="0;.4;.8"><mpath id="ref" href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto* p = dom->GetElementById("p");
  auto* ref = dom->GetElementById("ref");
  EXPECT_FALSE(dom->SetAttribute(a, "keyTimes", "0;1"));
  EXPECT_FALSE(
      dom->SetAnimationAttributes(a, {{"keyTimes", "0;1"}, {"dur", "4s"}}));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(30, canvas.draws.back().matrix[4]);

  auto update = dom->BeginUpdate();
  ASSERT_TRUE(dom->SetAttribute(a, "keyTimes", "0;.4"));
  ASSERT_TRUE(dom->SetAttribute(p, "d", "M0 0 H70"));
  ASSERT_TRUE(update.Commit());
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(70, canvas.draws.back().matrix[4]);
  ASSERT_TRUE(dom->SetAttribute(ref, "href", "#later"));
  ASSERT_TRUE(dom->SetAttribute(a, "keyTimes", "0;.3;.7"));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(p, "id", "later"));
  ASSERT_TRUE(dom->SetAttribute(p, "d", "M0 0 H60 H90"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(60, canvas.draws.back().matrix[4]);
}

TEST(SVGDOMUpdates, ImpossibleMotionKeysPreserveTheWorkingTrack) {
  for (const char* geometry :
       {R"(<set attributeName="d" to="M10 0 H110"/>)",
        R"(<set attributeName="d" to="M10 0 H110" dur="1s" fill="freeze"/>)",
        R"(<animate attributeName="d" from="M10 0 H70" to="M10 0 H110"
                       dur="1s" fill="freeze"/>)",
        R"(<animate attributeName="d" values="M10 0 H70;M10 0 M10 0 H110"
                       dur="1s" repeatCount="indefinite"/>)",
        R"(<set attributeName="d" to="M10 0 H40 H80" begin="indefinite"/>)"}) {
    SCOPED_TRACE(geometry);
    auto dom = Parse(std::string(R"(<defs><path id="p" d="M10 0 H70">)") +
                     geometry + R"(</path></defs><circle r="5">
        <animateMotion id="m" calcMode="discrete" keyTimes="0;.5"
            dur="2s" repeatCount="indefinite"><mpath href="#p"/>
        </animateMotion></circle>)");
    ASSERT_TRUE(dom);
    auto* motion = dom->GetElementById("m");
    EXPECT_FALSE(dom->SetAttribute(motion, "keyTimes", "0;.4;.8"));
    EXPECT_FALSE(dom->SetAnimationAttributes(
        motion, {{"keyTimes", "0;.4;.8"}, {"dur", "8s"}}));
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_GE(canvas.draws[0].matrix[4], 70);
    // Explicit distances have their own timing, independent of vertex count.
    EXPECT_TRUE(dom->SetAnimationAttributes(
        motion, {{"keyTimes", "0;.4;.8"}, {"keyPoints", "0;.5;1"}}));
  }
}

TEST(SVGDOMUpdates, FrozenGeometrySuspendsAndReactivatesDiscreteMotion) {
  renderer::SrSVGPlaybackState playback;
  auto dom = Parse(R"(<defs><path id="p" d="M10 0 H70">
    <set id="s" attributeName="d" to="M10 0 H110" dur="1s" fill="freeze"/>
    </path></defs><circle r="5"><animateMotion id="m" calcMode="discrete"
    keyTimes="0;.4;.8" dur="2s" repeatCount="indefinite">
    <mpath href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  dom->AttachPlaybackState(playback);
  playback.StartAtTimeSeconds(0);
  auto check = [&](double end, float x) {
    EXPECT_DOUBLE_EQ(end, dom->AnimationTimelineEndSeconds());
    EXPECT_EQ(end > playback.CurrentSeconds(), playback.NeedsAnimationFrame());
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 101);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_FLOAT_EQ(x, canvas.draws.back().matrix[4]);
  };
  constexpr auto forever = std::numeric_limits<double>::infinity();
  check(1, 0);
  playback.OnFrameTimeSeconds(100);
  EXPECT_FALSE(playback.NeedsAnimationFrame());
  auto* path = dom->GetElementById("p");
  auto* set = dom->GetElementById("s");
  ASSERT_TRUE(dom->SetAttribute(path, "d", "M10 0 H35 H70"));
  check(1, 0);  // The matching base is still masked by the frozen set.
  ASSERT_TRUE(dom->SetAttribute(set, "to", "M10 0 H55 H110"));
  check(forever, 55);
  ASSERT_TRUE(dom->SetAttribute(set, "to", "M10 0 H110"));
  check(1, 0);
  ASSERT_TRUE(dom->RemoveAttribute(set, "fill"));
  check(forever, 35);
  ASSERT_TRUE(dom->RemoveAttribute(path, "d"));
  check(1, 0);
  ASSERT_TRUE(dom->SetAttribute(set, "to", "M10 0 H55 H110"));
  check(1, 0);  // The compatible interval ends at one second.
  ASSERT_TRUE(dom->SetAttribute(set, "fill", "freeze"));
  check(forever, 55);
}

TEST(SVGDOMUpdates, AHiddenMotionBaseCannotAuthorizeConflictingKeys) {
  auto dom = Parse(R"(<defs><path id="p" d="M10 0 H30 H100">
    <set id="s" attributeName="d" to="M10 0 H70" dur="1s" fill="freeze"/>
    </path></defs><circle r="5"><animateMotion id="m" calcMode="discrete"
    keyTimes="0;.5" dur="2s" repeatCount="indefinite">
    <mpath href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  auto* motion = dom->GetElementById("m");
  auto* set = dom->GetElementById("s");
  EXPECT_FALSE(dom->SetAttribute(motion, "keyTimes", "0;.4;.8"));
  auto batch = dom->BeginUpdate();
  ASSERT_TRUE(dom->SetAttribute(motion, "keyTimes", "0;.4;.8"));
  ASSERT_TRUE(dom->RemoveAttribute(set, "fill"));
  ASSERT_TRUE(batch.Commit());
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, .5);
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_FLOAT_EQ(0, canvas.draws[0].matrix[4]);
  EXPECT_FLOAT_EQ(30, canvas.draws[1].matrix[4]);
}

TEST(SVGDOMUpdates, OnlyVisibleMotionPathLayersAuthorizeKeys) {
  auto dom = Parse(R"(<defs><path id="p" d="M10 0 H60">
    <set attributeName="d" to="M10 0 H40 H60" dur="1s"/>
    <set id="cover" attributeName="d" to="M100 0 H130" begin="0s"/>
    </path></defs><circle r="5"><animateMotion id="m" calcMode="discrete"
    keyTimes="0;.5" dur="2s" repeatCount="indefinite">
    <mpath href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  auto* motion = dom->GetElementById("m");
  auto* cover = dom->GetElementById("cover");
  auto check = [&](double t, float x) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, t);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_FLOAT_EQ(x, canvas.draws[0].matrix[4]);
  };
  EXPECT_FALSE(dom->SetAttribute(motion, "keyTimes", "0;.4;.8"));
  EXPECT_FALSE(dom->SetAnimationAttributes(
      motion, {{"keyTimes", "0;.4;.8"}, {"dur", "8s"}}));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  check(.25, 100);
  check(1.25, 130);
  // The lower set is visible for half a second, not just at the
  // start or in the settled state. Removing the cover at t=1 is too late.
  ASSERT_TRUE(dom->SetAttribute(cover, "dur", "1s"));
  EXPECT_FALSE(dom->SetAttribute(motion, "keyTimes", "0;.4;.8"));
  ASSERT_TRUE(dom->SetAttribute(cover, "dur", ".5s"));
  EXPECT_TRUE(dom->SetAttribute(motion, "keyTimes", "0;.4;.8"));
  check(.9, 40);
  check(1, 0);
  EXPECT_DOUBLE_EQ(1, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, MotionKeysNeedGeometryDuringAnEffectiveMotionInterval) {
  auto dom = Parse(R"(<defs><path id="p" d="M30 0 H70">
    <set id="g" attributeName="d" to="M90 0 H120 H150" begin="2s" dur="1s"/>
    </path></defs><circle r="3"><animateMotion id="m" dur="1s" begin="0s;3s"
    calcMode="discrete" keyTimes="0;.5"><mpath href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  auto* m = dom->GetElementById("m");
  auto* g = dom->GetElementById("g");
  auto check = [&](double t, float x) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, t);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_FLOAT_EQ(x, canvas.draws[0].matrix[4]);
  };
  // The only three-key path begins after the first run and disappears
  // exactly when the second one starts. Neither run may be replaced.
  EXPECT_FALSE(dom->SetAttribute(m, "keyTimes", "0;.4;.8"));
  EXPECT_FALSE(dom->SetAnimationAttributes(
      m, {{"keyTimes", "0;.4;.8"}, {"begin", "0s"}}));
  check(.25, 30);
  check(.75, 70);
  check(3.75, 70);
  // A frozen motion samples the new geometry even in the restart gap.
  ASSERT_TRUE(dom->SetAnimationAttributes(
      m, {{"keyTimes", "0;.4;.8"}, {"fill", "freeze"}}));
  check(2.5, 150);
  ASSERT_TRUE(dom->RemoveAttribute(m, "fill"));
  ASSERT_TRUE(dom->SetAttribute(m, "keyTimes", "0;.5"));
  // The start boundary is inclusive: the second run now matches.
  ASSERT_TRUE(dom->SetAttribute(g, "begin", "3s"));
  ASSERT_TRUE(dom->SetAttribute(m, "keyTimes", "0;.4;.8"));
  check(3, 90);
  check(3.5, 120);
}

TEST(SVGDOMUpdates, MotionKeyEditsUseStagedSyncbaseTimes) {
  auto dom = Parse(R"(<defs><path id="p" d="M30 0 H70">
    <set id="s" attributeName="d" to="M90 0 H120 H150" begin="m.end"/>
    </path></defs><circle r="3"><animateMotion id="m" dur="1s"
    calcMode="discrete" keyTimes="0;.5"><mpath href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  auto* m = dom->GetElementById("m");
  // Extending the motion moves the set with it; the two still never overlap.
  EXPECT_FALSE(
      dom->SetAnimationAttributes(m, {{"dur", "3s"}, {"keyTimes", "0;.4;.8"}}));
  EXPECT_EQ(m, dom->GetElementById("m"));
  EXPECT_DOUBLE_EQ(1, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("s"), "begin", "m.end-.5s"));
  ASSERT_TRUE(
      dom->SetAnimationAttributes(m, {{"dur", "3s"}, {"keyTimes", "0;.4;.8"}}));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 2.75);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(150, canvas.draws[0].matrix[4]);
}

TEST(SVGDOMUpdates, MotionPathKeysMustBeReachedBeforeReplacement) {
  auto dom = Parse(R"(<defs><path id="p" d="M10 0 H60">
    <animate attributeName="d" values="M10 0 H60;M10 0 H40 H60"
      calcMode="discrete" dur="1s" repeatCount="indefinite"/>
    <set id="cover" attributeName="d" to="M100 0 H130" begin=".5s"/>
    </path></defs><circle r="5"><animateMotion id="m" calcMode="discrete"
    keyTimes="0;.5" dur="1s" repeatCount="indefinite">
    <mpath href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  auto* motion = dom->GetElementById("m");
  EXPECT_FALSE(dom->SetAttribute(motion, "keyTimes", "0;.4;.8"));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("cover"), "begin", ".6s"));
  EXPECT_TRUE(dom->SetAttribute(motion, "keyTimes", "0;.4;.8"));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, .55);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(40, canvas.draws[0].matrix[4]);
}

TEST(SVGDOMUpdates, RepeatedToOnlyPathCannotExposeSimultaneouslyReplacedKey) {
  auto dom = Parse(R"(<defs><path id="p" d="M10 0 H60">
    <animate attributeName="d" values="M10 0 H60;M10 0 H40 H60"
      calcMode="discrete" dur="1s" repeatCount="indefinite"/>
    <animate id="cover" attributeName="d" to="M100 0 H130" calcMode="discrete"
      dur="1s" repeatCount="indefinite"/>
    </path></defs><circle r="5"><animateMotion id="m" calcMode="discrete"
    keyTimes="0;.5" dur="1s" repeatCount="indefinite">
    <mpath href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  auto* motion = dom->GetElementById("m");
  EXPECT_FALSE(dom->SetAttribute(motion, "keyTimes", "0;.4;.8"));
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("cover"), "keyTimes", "0;.75"));
  EXPECT_TRUE(dom->SetAttribute(motion, "keyTimes", "0;.4;.8"));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 2.5);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(40, canvas.draws[0].matrix[4]);
}

TEST(SVGDOMUpdates, ToOnlyPathUsesTheLowerTopologyUntilItsEndpoint) {
  auto dom = Parse(R"(<defs><path id="p" d="M10 0 H35 H80">
    <animate id="a" attributeName="d" to="M10 0 H70" dur="2s"
             repeatCount=".5" fill="freeze"/>
    </path></defs><circle r="5"><animateMotion calcMode="discrete"
    keyTimes="0;.4;.8" dur="2s" repeatCount="indefinite">
    <mpath href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 3);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("a"), "repeatCount"));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  dom->RenderAtTime(&canvas, 3);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_FLOAT_EQ(35, canvas.draws[0].matrix[4]);
  EXPECT_FLOAT_EQ(0, canvas.draws[1].matrix[4]);
}

TEST(SVGDOMUpdates, MotionUsesTheFinalSampleOfLayeredPathAnimations) {
  auto dom = Parse(R"(<defs><path id="p" d="M0 0 H100">
    <animate id="a" attributeName="d" calcMode="discrete" dur="2s"
      values="M10 0 H45 H90;M10 0 H100" fill="freeze"/>
    <set id="s" attributeName="d" begin=".5s" to="M0 0 H25 H100"
         dur="1s" fill="freeze"/>
    </path></defs><circle r="5"><animateMotion calcMode="discrete"
      keyTimes="0;.2;.8" dur="2s" repeatCount="indefinite">
      <mpath href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  auto check = [&](bool active, float x) {
    EXPECT_DOUBLE_EQ(active ? std::numeric_limits<double>::infinity() : 2,
                     dom->AnimationTimelineEndSeconds());
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 3);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_FLOAT_EQ(x, canvas.draws[0].matrix[4]);
  };
  check(true, 25);
  ASSERT_TRUE(dom->RemoveChild(dom->GetElementById("s")));
  check(false, 0);
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("a"), "repeatCount", ".25"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 3);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(45, canvas.draws[0].matrix[4]);
}

TEST(SVGDOMUpdates, MotionReferenceAllowsAnimatedPathWithDifferentKeyCount) {
  auto dom = Parse(R"(<defs><path id="p" d="M0 0 H100"/>
      <path id="old" d="M10 0 H50"/>
      <set id="set" href="#old" attributeName="d" to="M0 0 H25 H100"
           begin=".5s" dur="1s"/>
    </defs><circle r="3"><animateMotion id="a" dur="2s"
    calcMode="discrete"><mpath id="ref" href="#p"/></animateMotion></circle>)");
  ASSERT_TRUE(dom);
  auto batch = dom->BeginUpdate();
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("a"), "keyTimes", "0;.3;.7"));
  auto* path = dom->GetElementById("p");
  ASSERT_TRUE(dom->SetAttribute(path, "id", "new"));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("ref"), "href", "#new"));
  ASSERT_TRUE(dom->SetAnimationAttributes(
      dom->GetElementById("set"), {{"href", "#new"}, {"to", "M0 0 H40 H100"}}));
  ASSERT_TRUE(batch.Commit());
  RecordingCanvas canvas;
  for (double t : {0., 1., 1.6})
    dom->RenderAtTime(&canvas, t);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_FLOAT_EQ(0, canvas.draws[0].matrix[4]);
  EXPECT_FLOAT_EQ(40, canvas.draws[1].matrix[4]);
  EXPECT_FLOAT_EQ(0, canvas.draws[2].matrix[4]);
}

TEST(SVGDOMUpdates, PacedMotionSkipsGapsAndUsesEachSubpathTangent) {
  auto dom = Parse(R"(<defs><path id="p" d="M0 0 H20 M80 0 H100"/></defs>
      <circle r="3"><animateMotion dur="2s" rotate="auto">
      <mpath href="#p"/></animateMotion></circle>
      <circle r="3"><animateMotion dur="2s" path="M0 0 H20 M80 0 H100"/></circle>)");
  ASSERT_TRUE(dom);
  RecordingCanvas canvas;
  for (double t : {.5, 1., 1.5})
    dom->RenderAtTime(&canvas, t);
  ASSERT_EQ(6u, canvas.draws.size());
  const float expected[] = {10, 10, 20, 20, 90, 90};
  for (size_t i = 0; i < canvas.draws.size(); ++i)
    EXPECT_FLOAT_EQ(expected[i], canvas.draws[i].matrix[4]);

  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("p"), "d",
                                "M0 0 M10 0 H30 M80 0 V20"));
  dom->RenderAtTime(&canvas, 0);
  dom->RenderAtTime(&canvas, 1.5);
  ASSERT_EQ(10u, canvas.draws.size());
  EXPECT_FLOAT_EQ(10, canvas.draws[6].matrix[4]);
  EXPECT_FLOAT_EQ(80, canvas.draws[8].matrix[4]);
  EXPECT_FLOAT_EQ(10, canvas.draws[8].matrix[5]);
  EXPECT_NEAR(1, canvas.draws[8].matrix[1], .0001);
}

TEST(SVGDOMUpdates, RepeatedKeyTimesSelectTheLastKeyAtTheBoundary) {
  auto dom = Parse(R"(<circle cx="7" r="3"><animate id="a" attributeName="cx"
      values="0;100" dur="2s" fill="freeze"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto edit = dom->BeginUpdate();
  ASSERT_TRUE(dom->SetAttribute(a, "values", "0;10;70;100"));
  ASSERT_TRUE(dom->SetAttribute(a, "keyTimes", "0;.5;.5;1"));
  ASSERT_TRUE(edit.Commit());
  EXPECT_NEAR(9.9999, SampleCircleX(*dom, .99999), .0001);
  EXPECT_FLOAT_EQ(70, SampleCircleX(*dom, 1));
  EXPECT_NEAR(70.0003, SampleCircleX(*dom, 1.00001), .0001);
  EXPECT_FLOAT_EQ(100, SampleCircleX(*dom, 2));
  // A partial freeze samples just inside the active interval.
  ASSERT_TRUE(dom->SetAttribute(a, "end", "1s"));
  EXPECT_FLOAT_EQ(10, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->RemoveAttribute(a, "end"));
  ASSERT_TRUE(
      dom->SetAnimationAttributes(a, {{"calcMode", "spline"},
                                      {"keySplines", "0 0 1 1;0 0 1 1;0 0 1 1"},
                                      {"begin", ".1s"},
                                      {"dur", ".4s"}}));
  EXPECT_FLOAT_EQ(70, SampleCircleX(*dom, .3));
  ASSERT_TRUE(dom->SetAttribute(a, "keyTimes", "0;0;1;1"));
  EXPECT_FLOAT_EQ(10, SampleCircleX(*dom, .1));
  EXPECT_FLOAT_EQ(100, SampleCircleX(*dom, .5));
}

TEST(SVGDOMUpdates, IndefiniteDurationHoldsFirstValueWithoutRequestingFrames) {
  auto dom = Parse(R"(<circle cx="7" r="3"><animate id="a" attributeName="cx"
      values="20;100" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_FLOAT_EQ(60, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->SetAttribute(a, "dur", "indefinite"));
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->SetAttribute(a, "calcMode", "discrete"));
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, 1000));
  ASSERT_TRUE(
      dom->SetAnimationAttributes(a, {{"begin", ".5s"}, {"end", "2s"}}));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(7, SampleCircleX(*dom, .25));
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, .5));
  EXPECT_FLOAT_EQ(7, SampleCircleX(*dom, 2));
  ASSERT_TRUE(dom->SetAttribute(a, "fill", "freeze"));
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, 3));
  ASSERT_TRUE(dom->RemoveAttribute(a, "dur"));
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->SetAnimationAttributes(
      a, {{"begin", "0"}, {"dur", "2s"}, {"calcMode", "linear"}}));
  EXPECT_FLOAT_EQ(60, SampleCircleX(*dom, 1));
  SampledCircleCanvas canvas;
  dom->Render(&canvas);
  EXPECT_FLOAT_EQ(7, canvas.cx);
}

TEST(SVGDOMUpdates, IndefiniteStartStopsTheClockAndInvalidDurStaysDormant) {
  auto dom = Parse(R"(<circle cx="7" r="3"><animate id="a" attributeName="cx"
    values="20;100" dur="bad" begin="1s"/></circle>)");
  ASSERT_TRUE(dom);
  EXPECT_FLOAT_EQ(7, SampleCircleX(*dom, 2));
  auto* a = dom->GetElementById("a");
  ASSERT_TRUE(dom->RemoveAttribute(a, "dur"));
  EXPECT_FALSE(dom->SetAttribute(a, "dur", "0s"));
  renderer::SrSVGPlaybackState state;
  dom->AttachPlaybackState(state);
  state.StartAtTimeSeconds(0);
  EXPECT_TRUE(state.NeedsAnimationFrame());
  EXPECT_FLOAT_EQ(7, SampleCircleX(*dom, state.CurrentSeconds()));
  EXPECT_FALSE(state.OnFrameTimeSeconds(1));
  EXPECT_FALSE(state.NeedsAnimationFrame());
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, state.CurrentSeconds()));
  ASSERT_TRUE(dom->SetAttribute(a, "dur", "2s"));
  EXPECT_TRUE(state.NeedsAnimationFrame());
}

TEST(SVGDOMUpdates, SmilEndBoundsSetsWithoutFiniteDuration) {
  auto dom = Parse(R"(<circle cx="6" r="3">
    <set id="a" attributeName="cx" to="90" begin="1s" end="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, .5));
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 1));
  EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, 2));
  ASSERT_TRUE(dom->SetAttribute(a, "dur", "indefinite"));
  ASSERT_TRUE(dom->SetAttribute(a, "end", "3s"));
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 2));
  EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, 3));
  for (auto end : {"1s", ".5s"}) {
    ASSERT_TRUE(dom->SetAttribute(a, "end", end));
    EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
    EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, 2));
  }
  ASSERT_TRUE(dom->SetAttribute(a, "end", "2s;4s"));
  ASSERT_TRUE(dom->SetAttribute(a, "begin", "1s;2s"));
  EXPECT_DOUBLE_EQ(4, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 2));
  EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, 4));
  ASSERT_TRUE(dom->SetAttribute(a, "begin", "1s"));
  ASSERT_TRUE(dom->RemoveAttribute(a, "end"));
  EXPECT_DOUBLE_EQ(1, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 4));
}

TEST(SVGDOMUpdates, SmilMinExtendsTheIntervalWithoutAddingRepeats) {
  auto dom = Parse(R"(<circle cx="20" cy="5" r="3">
    <animate id="a" attributeName="cx" values="10;90" dur="1s" min="3s"
             begin="0s;2s" restart="whenNotActive"/>
    <set attributeName="cy" begin="a.end" dur="1s" to="40"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto check = [&](double time, float x, float y) {
    SampledCircleCanvas canvas;
    dom->RenderAtTime(&canvas, time);
    EXPECT_FLOAT_EQ(x, canvas.cx);
    EXPECT_FLOAT_EQ(y, canvas.cy);
  };
  EXPECT_DOUBLE_EQ(4, dom->AnimationTimelineEndSeconds());
  check(.5, 50, 5);
  check(1, 20, 5);
  check(1.5, 20, 5);
  check(2.5, 20, 5);
  check(3, 20, 40);
  ASSERT_TRUE(dom->SetAttribute(a, "fill", "freeze"));
  check(1.5, 90, 5);
  check(3, 90, 40);
  ASSERT_TRUE(dom->SetAttribute(a, "repeatCount", "1.5"));
  check(1.25, 30, 5);
  check(2.5, 50, 5);
  check(3, 50, 40);
  ASSERT_TRUE(dom->RemoveAttribute(a, "min"));
  check(1.5, 50, 40);
  check(2.5, 50, 5);
}

TEST(SVGDOMUpdates, SmilMinAndMaxConstrainOnlyValidActiveDurations) {
  auto dom = Parse(R"(<circle cx="20" r="3">
    <animate id="a" attributeName="cx" values="10;70" dur="3s"
             min="5s" max="1s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(40, SampleCircleX(*dom, 1.5));
  ASSERT_TRUE(dom->SetAttribute(a, "min", "1s"));
  EXPECT_DOUBLE_EQ(1, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, 1.5));
  ASSERT_TRUE(dom->RemoveAttribute(a, "max"));
  ASSERT_TRUE(dom->SetAttribute(a, "end", ".5s"));
  // min can extend a short explicit end while the simple duration runs.
  EXPECT_FLOAT_EQ(25, SampleCircleX(*dom, .75));
  ASSERT_TRUE(dom->SetAttribute(a, "min", "4s"));
  EXPECT_DOUBLE_EQ(4, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(40, SampleCircleX(*dom, 1.5));
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, 3.5));
  ASSERT_TRUE(dom->SetAttribute(a, "max", "1s"));
  EXPECT_DOUBLE_EQ(.5, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, SmilMissingDurationStillSuppliesSyncTimes) {
  auto dom = Parse(R"(<circle cx="20" cy="40" r="5">
    <animate id="a" attributeName="cy" begin="1s" from="10" to="90"/>
    <set id="b" attributeName="cx" begin="a.begin" to="90" dur="1s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, .5));
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1.5);
  EXPECT_FLOAT_EQ(90, canvas.cx);
  EXPECT_FLOAT_EQ(10, canvas.cy);
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, 2));

  // An unbounded interval has no finite end until one is supplied.
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("b"), "begin", "a.end"));
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, 1.5));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("a"), "end", "3s"));
  EXPECT_DOUBLE_EQ(4, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 3.5));
}

TEST(SVGDOMUpdates, SmilRemovingDurationKeepsTheDependentClockRunning) {
  renderer::SrSVGPlaybackState clock;
  auto dom = Parse(R"(<circle cx="20" cy="40" r="5">
    <animate id="a" attributeName="cy" begin="1s" from="10" to="90" dur="2s"/>
    <set attributeName="cx" begin="a.begin" to="90" dur="1s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  dom->AttachPlaybackState(clock);
  clock.StartAtTimeSeconds(0);
  EXPECT_DOUBLE_EQ(3, clock.AnimationTimelineEndSeconds());
  ASSERT_TRUE(clock.OnFrameTimeSeconds(1.25));
  ASSERT_TRUE(dom->RemoveAttribute(a, "dur"));
  EXPECT_DOUBLE_EQ(2, clock.AnimationTimelineEndSeconds());
  EXPECT_TRUE(clock.OnFrameTimeSeconds(1.5));
  EXPECT_DOUBLE_EQ(1.5, clock.CurrentSeconds());
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, clock.CurrentSeconds()));
  ASSERT_TRUE(dom->SetAttribute(a, "dur", "indefinite"));
  EXPECT_DOUBLE_EQ(2, clock.AnimationTimelineEndSeconds());
  EXPECT_FALSE(clock.OnFrameTimeSeconds(2));
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, clock.CurrentSeconds()));
  ASSERT_TRUE(dom->SetAttribute(a, "dur", "2s"));
  EXPECT_DOUBLE_EQ(3, clock.AnimationTimelineEndSeconds());
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1.5);
  EXPECT_FLOAT_EQ(30, canvas.cy);
}

TEST(SVGDOMUpdates, SmilRepeatDurCanSpecifyRepetitionAlone) {
  auto dom = Parse(R"(<circle cx="6" r="3">
    <animate id="a" attributeName="cx" from="10" to="90" dur="1s"
             repeatDur="2.5s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_DOUBLE_EQ(2.5, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(30, SampleCircleX(*dom, 2.25));
  EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, 2.5));
  ASSERT_TRUE(dom->SetAttribute(a, "fill", "freeze"));
  EXPECT_FLOAT_EQ(50, SampleCircleX(*dom, 3));
  ASSERT_TRUE(dom->SetAttribute(a, "repeatCount", "2"));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  ASSERT_TRUE(dom->SetAttribute(a, "repeatDur", "indefinite"));
  EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 3));
  ASSERT_TRUE(dom->RemoveAttribute(a, "repeatCount"));
  EXPECT_TRUE(std::isinf(dom->AnimationTimelineEndSeconds()));
  ASSERT_TRUE(dom->RemoveAttribute(a, "repeatDur"));
  EXPECT_DOUBLE_EQ(1, dom->AnimationTimelineEndSeconds());
}

TEST(SVGDOMUpdates, SmilContentFreezesAtTheLastCompleteRepeat) {
  constexpr char content[] = R"(<svg viewBox="0 0 200 100">
    <circle cx="20" r="5"><animate attributeName="cx" from="10" to="90"
      dur="300ms" repeatDur="900ms" fill="freeze"/></circle></svg>)";
  renderer::SrSVGAnimatedRenderer player;
  ASSERT_TRUE(player.SetContent(content, sizeof(content) - 1, nullptr));
  EXPECT_DOUBLE_EQ(.9, player.AnimationTimelineEndSeconds());
  player.StartAnimationAtTimeSeconds(0);
  SampledCircleCanvas canvas;
  ASSERT_TRUE(player.OnFrameTimeSeconds(.89));
  player.Render(&canvas);
  EXPECT_NEAR(87.3333, canvas.cx, .001);
  EXPECT_FALSE(player.OnFrameTimeSeconds(.9));
  player.Render(&canvas);
  EXPECT_FLOAT_EQ(90, canvas.cx);
  EXPECT_FALSE(player.OnFrameTimeSeconds(1));
  player.Render(&canvas);
  EXPECT_FLOAT_EQ(90, canvas.cx);
}

TEST(SVGDOMUpdates, SmilEditedRepeatDurKeepsIterationAndProgressTogether) {
  auto dom = Parse(R"(<circle cx="20" r="5"><animate id="a" attributeName="cx"
    from="0" to="30" dur="100ms" repeatCount="3" fill="freeze"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_FLOAT_EQ(30, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->RemoveAttribute(a, "repeatCount"));
  ASSERT_TRUE(dom->SetAnimationAttributes(
      a, {{"dur", "300ms"}, {"repeatDur", "900ms"}}));
  EXPECT_FLOAT_EQ(30, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->SetAttribute(a, "repeatDur", "750ms"));
  EXPECT_FLOAT_EQ(15, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->SetAttribute(a, "repeatDur", "900.001ms"));
  EXPECT_NEAR(.0001, SampleCircleX(*dom, 1), .000001);

  // Both millisecond values round during conversion. Their quotient
  // is two representable doubles above 15.
  ASSERT_TRUE(dom->SetAnimationAttributes(
      a, {{"dur", "141ms"}, {"repeatDur", "2115ms"}, {"to", "10"}}));
  EXPECT_FLOAT_EQ(10, SampleCircleX(*dom, 3));
  ASSERT_TRUE(dom->SetAttribute(a, "accumulate", "sum"));
  EXPECT_FLOAT_EQ(150, SampleCircleX(*dom, 3));
  ASSERT_TRUE(dom->RemoveAttribute(a, "repeatDur"));
  EXPECT_FLOAT_EQ(10, SampleCircleX(*dom, 1));
  SampledCircleCanvas canvas;
  dom->Render(&canvas);
  EXPECT_FLOAT_EQ(20, canvas.cx);
}

TEST(SVGDOMUpdates, SmilPartialRepeatFreezesBeforeTheNextDiscreteKey) {
  auto dom = Parse(R"(<path fill="red" d="M0 0H80V80Z">
    <animate id="rule" attributeName="fill-rule" values="nonzero;evenodd"
             begin="800ms" dur="400ms" repeatCount="1.5" fill="freeze"/>
    <animate id="cap" attributeName="stroke-linecap" values="butt;round"
             begin="800ms" dur="400ms" repeatDur="600ms" fill="freeze"/>
    </path>)");
  ASSERT_TRUE(dom);
  auto check = [&](double time, bool second) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, time);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_EQ(second ? SR_SVG_EO_FILL : SR_SVG_FILL, canvas.draws[0].fill_rule);
    EXPECT_EQ(second ? SR_SVG_STROKE_CAP_ROUND : SR_SVG_STROKE_CAP_BUTT,
              canvas.draws[0].stroke_cap);
  };
  auto* rule = dom->GetElementById("rule");
  auto* cap = dom->GetElementById("cap");
  EXPECT_DOUBLE_EQ(1.4, dom->AnimationTimelineEndSeconds());
  check(1, true);
  check(1.2, false);
  check(1.4, false);
  check(2, false);
  ASSERT_TRUE(dom->SetAttribute(rule, "repeatDur", "600ms"));
  ASSERT_TRUE(dom->SetAttribute(cap, "repeatCount", "1.5"));
  check(2, false);
  ASSERT_TRUE(dom->RemoveAttribute(rule, "repeatCount"));
  ASSERT_TRUE(dom->RemoveAttribute(cap, "repeatDur"));
  check(2, false);
  ASSERT_TRUE(dom->SetAttribute(rule, "repeatDur", "600.000001ms"));
  ASSERT_TRUE(dom->SetAttribute(cap, "repeatCount", "2"));
  check(2, true);
}

TEST(SVGDOMUpdates, SmilDiscreteKeysUseAbsoluteFrameTimes) {
  auto dom = Parse(R"(<circle r="3" cx="20">
    <animate id="a" attributeName="cx" values="40;80" calcMode="discrete"
             begin=".8s" dur=".4s" repeatCount="1.5" fill="freeze"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_FLOAT_EQ(40, SampleCircleX(*dom, .999999999));
  EXPECT_FLOAT_EQ(80, SampleCircleX(*dom, 1));
  EXPECT_FLOAT_EQ(80, SampleCircleX(*dom, 1.000000001));
  EXPECT_FLOAT_EQ(40, SampleCircleX(*dom, 1.4));
  ASSERT_TRUE(dom->SetAttribute(a, "keyTimes", "0;.25"));
  EXPECT_FLOAT_EQ(40, SampleCircleX(*dom, .899999999));
  EXPECT_FLOAT_EQ(80, SampleCircleX(*dom, .9));
  EXPECT_FLOAT_EQ(80, SampleCircleX(*dom, 1.3));
  ASSERT_TRUE(dom->SetAttribute(a, "end", "1.3s"));
  EXPECT_FLOAT_EQ(40, SampleCircleX(*dom, 1.3));
}

TEST(SVGDOMUpdates, SmilSyncOffsetsShareDirectStartAndEndBoundaries) {
  auto dom = Parse(R"(<circle cx="20" r="3">
    <set id="s" attributeName="cy" to="40" begin=".1s" dur=".1s"/>
    <set id="a" attributeName="cx" to="80" begin="s.begin+.2s" dur="1s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  for (const auto* begin : {"s.begin+.2s", ".3s", "s.end+.1s"}) {
    ASSERT_TRUE(dom->SetAttribute(a, "begin", begin));
    EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, .299999999));
    EXPECT_FLOAT_EQ(80, SampleCircleX(*dom, .3));
    EXPECT_FLOAT_EQ(80, SampleCircleX(*dom, .300000001));
  }
  ASSERT_TRUE(dom->SetAnimationAttributes(
      a, {{"begin", "0;s.begin+.2s"}, {"end", "s.end+.1s;.6s"}}));
  EXPECT_FLOAT_EQ(80, SampleCircleX(*dom, .299999999));
  EXPECT_FLOAT_EQ(80, SampleCircleX(*dom, .3));
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, .6));
}

TEST(SVGDOMUpdates, SmilSyncbaseUsesAcceptedStartsAndInterruptedEnds) {
  auto dom = Parse(R"(<circle cx="6" r="3">
    <animate id="clock" attributeName="cy" values="10;20" begin="0;1s"
             dur="2s" restart="never"/>
    <set id="a" attributeName="cx" to="90" begin="clock.begin" dur=".5s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* clock = dom->GetElementById("clock");
  auto* a = dom->GetElementById("a");
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, .25));
  EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, 1.25));
  ASSERT_TRUE(dom->SetAttribute(a, "begin", "clock.end"));
  EXPECT_DOUBLE_EQ(2.5, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 2.25));
  EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, 3.25));
  ASSERT_TRUE(dom->SetAttribute(clock, "restart", "whenNotActive"));
  ASSERT_TRUE(dom->SetAttribute(clock, "begin", "0;1s;4s"));
  EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, 3.25));
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 6.25));
  ASSERT_TRUE(dom->SetAttribute(clock, "restart", "always"));
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 1.25));
  EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, 2.25));
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 3.25));
  ASSERT_TRUE(dom->SetAttribute(a, "begin", "clock.end-.25s"));
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, .75));
}

TEST(SVGDOMUpdates, SmilEndCanReferBackToTheCurrentBegin) {
  auto dom = Parse(R"(<circle cx="6" r="3">
    <set id="a" attributeName="cx" to="90" begin="1s"
         end="a.begin+3s;a.begin+2s;a.begin+4s"/>
    <set id="b" attributeName="cy" to="12" begin="a.begin+1s" dur=".5s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  EXPECT_DOUBLE_EQ(3, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 2.5));
  EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, 3));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("a"), "end", "b.end;4s"));
  EXPECT_DOUBLE_EQ(2.5, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, 2.5));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("b"), "dur", "3s"));
  EXPECT_DOUBLE_EQ(5, dom->AnimationTimelineEndSeconds());
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 3));
  EXPECT_FLOAT_EQ(6, SampleCircleX(*dom, 4));
}

TEST(SVGDOMUpdates, SmilLiveBeginChangesCompositionBeforeEvaluatingToAndBy) {
  auto dom = Parse(R"(<circle cx="10" r="3">
    <set id="a" attributeName="cx" to="70" begin="0s" dur="4s"/>
    <set id="b" attributeName="cx" to="30" begin="1s" dur="4s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_FLOAT_EQ(30, SampleCircleX(*dom, 2.5));
  ASSERT_TRUE(dom->SetAttribute(a, "begin", "2s"));
  EXPECT_FLOAT_EQ(70, SampleCircleX(*dom, 2.5));
  EXPECT_FLOAT_EQ(30, SampleCircleX(*dom, 1.5));
  ASSERT_TRUE(dom->SetAttribute(a, "begin", "b.begin"));
  EXPECT_FLOAT_EQ(70, SampleCircleX(*dom, 2.5));
  ASSERT_TRUE(dom->SetAttribute(a, "begin", "1s"));
  EXPECT_FLOAT_EQ(30, SampleCircleX(*dom, 2.5));

  dom = Parse(R"(<circle cx="10" r="3">
    <animate attributeName="cx" by="20" begin="2s" dur="2s"/>
    <animate attributeName="cx" to="90" begin="1s" dur="4s"/>
    <set attributeName="cx" to="30" dur="1s" repeatCount="6"/>
    </circle>)");
  ASSERT_TRUE(dom);
  // Repeating the lower track does not promote it above the to-animation.
  EXPECT_FLOAT_EQ(70, SampleCircleX(*dom, 3));
  EXPECT_FLOAT_EQ(75, SampleCircleX(*dom, 4));
}

TEST(SVGDOMUpdates, SmilSyncPriorityIsLimitedToCompetingProperties) {
  auto dom = Parse(R"(<circle r="3">
    <set id="dependent" attributeName="cy" to="70" begin="base.begin"/>
    <set attributeName="cx" to="30"/>
    <set id="base" attributeName="cx" to="50"/>
    </circle>
    <set id="bridge" href="#absent" attributeName="r" to="8"
         begin="base.begin"/>)");
  ASSERT_TRUE(dom);
  // A dependency on cx from cy cannot change the order of the cx tracks.
  EXPECT_FLOAT_EQ(50, SampleCircleX(*dom, 0));
  ASSERT_TRUE(dom->SetAnimationAttributes(
      dom->GetElementById("dependent"),
      {{"attributeName", "cx"}, {"begin", "bridge.begin"}}));
  EXPECT_FLOAT_EQ(70, SampleCircleX(*dom, 0));
}

TEST(SVGDOMUpdates, SmilStopsShareIntervalPriorityAndRestoreTheirBase) {
  auto dom = Parse(R"svg(<defs><linearGradient id="g"><stop offset=".1">
    <set id="high" attributeName="offset" to=".7" begin="2s" dur="1s"/>
    <set attributeName="offset" to=".3" begin="1s" dur="4s"/>
    </stop></linearGradient></defs><circle r="3" fill="url(#g)"/>)svg");
  ASSERT_TRUE(dom);
  auto check = [&](double time, float value) {
    StopColorCanvas canvas;
    dom->RenderAtTime(&canvas, time);
    ASSERT_EQ(1u, canvas.stops.size());
    EXPECT_FLOAT_EQ(value, canvas.stops[0].offset.value);
  };
  check(2.5, .7f);
  check(3, .3f);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("high"), "begin", "1s"));
  check(1.5, .3f);
  check(6, .1f);
}

TEST(SVGDOMUpdates, SmilUserUnitsAndPixelsShareLengthArithmetic) {
  auto dom = Parse(R"(<circle cx="20" r="3">
    <animate id="a" attributeName="cx" by="40px" dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_FLOAT_EQ(40, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->SetAttribute(a, "from", "10"));
  EXPECT_FLOAT_EQ(30, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->SetAttribute(a, "from", "10px"));
  ASSERT_TRUE(dom->SetAttribute(a, "to", "90"));
  EXPECT_FLOAT_EQ(50, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->SetAnimationAttributes(
      a, {{"values", "0;10px;40px"}, {"calcMode", "paced"}}));
  EXPECT_FLOAT_EQ(10, SampleCircleX(*dom, .5));
  EXPECT_FLOAT_EQ(30, SampleCircleX(*dom, 1.5));
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, 2));
}

TEST(SVGDOMUpdates, SmilMixedLengthsResolveAgainstTheCurrentViewport) {
  auto dom = Parse(R"(<circle cx="20" cy="10" r="4">
    <animate id="a" attributeName="cx" from="20" by="40%" dur="2s"/>
    <animate attributeName="cy" by="40%" dur="2s"/>
    <animate attributeName="r" from="10%" to="10px" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(60, canvas.cx);
  EXPECT_FLOAT_EQ(30, canvas.cy);
  EXPECT_NEAR(5 + .05 * std::sqrt(25000), canvas.radius, .0001);
  ASSERT_TRUE(dom->SetAttribute(a, "by", "80"));
  EXPECT_FLOAT_EQ(60, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->SetAttribute(a, "by", "40%"));
  EXPECT_FLOAT_EQ(60, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->SetAttribute(dom->Root(), "viewBox", "0 0 300 400"));
  dom->RenderAtTime(&canvas, {0, 0, 600, 800}, 1);
  EXPECT_FLOAT_EQ(80, canvas.cx);
  EXPECT_FLOAT_EQ(90, canvas.cy);
  ASSERT_TRUE(dom->RemoveAttribute(dom->Root(), "viewBox"));
  dom->RenderAtTime(&canvas, {0, 0, 400, 200}, 1);
  EXPECT_FLOAT_EQ(100, canvas.cx);
  EXPECT_FLOAT_EQ(50, canvas.cy);
  dom->RenderAtTime(&canvas, {0, 0, 400, 200}, 2);
  EXPECT_FLOAT_EQ(20, canvas.cx);
  EXPECT_FLOAT_EQ(10, canvas.cy);
  EXPECT_FLOAT_EQ(4, canvas.radius);
}

TEST(SVGDOMUpdates, SmilMixedValuesFollowAnimatedViewBoxAndUnderlyingValues) {
  auto dom = Parse(R"(<animate attributeName="viewBox" dur="2s"
                       values="0 0 200 100;0 0 400 100"/>
    <circle r="4" cx="10%">
      <animate id="a" attributeName="cx" to="90" dur="2s"/>
      <animate attributeName="cy" calcMode="paced" values="0;20%;80" dur="2s"/>
      <animate attributeName="fill-opacity" from=".2" by="60%" dur="2s"/>
    </circle>)");
  ASSERT_TRUE(dom);
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(60, canvas.cx);
  EXPECT_FLOAT_EQ(40, canvas.cy);
  RecordingCanvas paints;
  dom->RenderAtTime(&paints, 1);
  ASSERT_EQ(1u, paints.draws.size());
  EXPECT_FLOAT_EQ(.5f, paints.draws[0].opacity);
  ASSERT_TRUE(dom->SetAnimationAttributes(
      dom->GetElementById("a"), {{"from", "10%"}, {"additive", "sum"}}));
  EXPECT_FLOAT_EQ(90, SampleCircleX(*dom, 1));
  EXPECT_FLOAT_EQ(20, SampleCircleX(*dom, 2));
}

TEST(SVGDOMUpdates, SmilMixedLengthsUseLocalPercentageBases) {
  auto dom = Parse(R"svg(<text font-size="20"><tspan>abc
      <animate attributeName="font-size" from="10" by="50%" dur="2s"/>
    </tspan></text>
    <marker id="m" markerWidth="40" markerHeight="20" viewBox="0 0 40 20">
      <circle r="2"><animate attributeName="cx" from="4" by="50%" dur="2s"/>
      </circle>
    </marker>
    <path d="M10 10L20 10" marker-end="url(#m)"/>)svg");
  ASSERT_TRUE(dom);
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_FALSE(canvas.font_sizes.empty());
  EXPECT_FLOAT_EQ(15, canvas.font_sizes.front());
  EXPECT_FLOAT_EQ(14, canvas.cx);
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("m"), "viewBox", "0 0 20 20"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(9, canvas.cx);
}

TEST(SVGDOMUpdates, SmilMixedLengthsUseTheNestedSvgViewport) {
  auto dom = Parse(R"(<svg id="inner" viewBox="0 0 80 40"><g>
    <circle r="2"><animate attributeName="cx" from="4" by="50%" dur="2s"/>
    </circle></g></svg>)");
  ASSERT_TRUE(dom);
  EXPECT_FLOAT_EQ(24, SampleCircleX(*dom, 1));
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("inner"), "viewBox", "0 0 40 20"));
  EXPECT_FLOAT_EQ(14, SampleCircleX(*dom, 1));
}

TEST(SVGDOMUpdates, TextPositionUsesTheSampledFontSizeInEitherTrackOrder) {
  auto dom = Parse(R"(<text id="t" x="1em" y="2em" font-size="20">Abc
    <animate id="x" attributeName="x" from="1em" to="60" dur="2s"/>
    <animate attributeName="y" to="100" dur="2s"/>
    <animate id="size" attributeName="font-size" from="20" to="40"
             dur="2s" begin="indefinite"/></text>)");
  ASSERT_TRUE(dom);
  auto check = [&](float start, float mid) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 0);
    dom->RenderAtTime(&canvas, 1);
    dom->Render(&canvas);
    EXPECT_EQ((std::vector<float>{start, mid / 2 + 30, start}), canvas.text_x);
    EXPECT_EQ((std::vector<float>{2 * start, mid + 50, 2 * start}),
              canvas.text_y);
  };
  check(20, 20);
  auto* text = dom->GetElementById("t");
  auto* size = dom->GetElementById("size");
  ASSERT_TRUE(dom->SetAttribute(text, "font-size", "40"));
  check(40, 40);
  ASSERT_TRUE(dom->SetAttribute(text, "font-size", "20"));
  ASSERT_TRUE(dom->RemoveAttribute(size, "begin"));
  check(20, 30);
  ASSERT_TRUE(dom->MoveBefore(text, size, dom->GetElementById("x")));
  check(20, 30);
}

TEST(SVGDOMUpdates, ResourceRegionsFollowDefinitionMovesAndViewBoxEdits) {
  struct Regions : RecordingCanvas {
    const SrSVGRenderContext* context = nullptr;
    std::vector<float> masks, filters, tiles;
    void SetRenderContext(const SrSVGRenderContext* c) override { context = c; }
    bool SupportsFilters() const override { return true; }
    bool SupportsFilterModel(const canvas::SrFilterModel&) const override {
      return true;
    }
    bool TryBeginFilterLayer(const SrSVGBox*,
                             const canvas::SrFilterModel& model) override {
      filters.push_back(model.region.width);
      return false;
    }
    bool TryBeginMaskLayer(const SrSVGBox* box, bool) override {
      if (box)
        masks.push_back(box->width);
      return false;
    }
    void DrawRect(const char* id, float x, float y, float, float, float w,
                  float h, const SrSVGRenderState&) override {
      if (id && !strcmp(id, "tile")) {
        element::ResolvedPattern pattern;
        ASSERT_TRUE(element::ResolvePatternFromIri("#p", *context, {x, y, w, h},
                                                   {}, &pattern));
        tiles.push_back(pattern.width);
      }
    }
  };
  auto dom = Parse(R"svg(<svg id="inner" viewBox="0 0 80 40">
    <defs id="defs">
      <mask id="m" maskUnits="userSpaceOnUse" width="50%" height="20">
        <animate attributeName="width" from="8" to="50%" dur="2s"/>
        <rect width="100%" height="20" fill="white"/>
      </mask>
      <filter id="f" filterUnits="userSpaceOnUse" width="50%" height="20">
        <animate attributeName="width" from="8" to="50%" dur="2s"/>
        <feOffset dx="1"/>
      </filter>
      <pattern id="p" patternUnits="userSpaceOnUse" width="50%" height="20">
        <animate attributeName="width" from="8" to="50%" dur="2s"/>
        <rect width="4" height="20"/>
      </pattern>
    </defs>
    <rect width="50" height="20" mask="url(#m)"/>
    <rect width="50" height="20" filter="url(#f)"/>
    <rect id="tile" width="50" height="20" fill="url(#p)"/>
    </svg>)svg");
  ASSERT_TRUE(dom);
  auto check = [&](float width) {
    Regions canvas;
    dom->RenderAtTime(&canvas, 1);
    dom->Render(&canvas);
    const std::vector<float> expected{4 + width / 4, width / 2};
    EXPECT_EQ(expected, canvas.masks);
    EXPECT_EQ(expected, canvas.filters);
    EXPECT_EQ(expected, canvas.tiles);
  };
  check(80);
  auto* inner = dom->GetElementById("inner");
  ASSERT_TRUE(dom->SetAttribute(inner, "viewBox", "0 0 40 20"));
  check(40);
  auto* defs = dom->GetElementById("defs");
  ASSERT_TRUE(dom->MoveBefore(dom->Root(), defs, inner));
  check(200);
  ASSERT_TRUE(dom->MoveBefore(inner, defs));
  check(40);
  auto viewport = dom->CreateElement("animate", "view");
  auto* animation = viewport.get();
  ASSERT_TRUE(dom->InsertBefore(inner, viewport));
  ASSERT_TRUE(
      dom->SetAnimationAttributes(animation, {{"attributeName", "viewBox"},
                                              {"from", "0 0 40 20"},
                                              {"to", "0 0 80 40"},
                                              {"dur", "2s"}}));
  Regions canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  const std::vector<float> expected{19, 20};
  EXPECT_EQ(expected, canvas.masks);
  EXPECT_EQ(expected, canvas.filters);
  EXPECT_EQ(expected, canvas.tiles);
}

TEST(SVGDOMUpdates, NestedViewportResolvesSizeAndRestoresSiblingCoordinates) {
  auto dom = Parse(R"(<svg id="inner" width="80" height="40">
      <circle cx="50%" cy="50%" r="2">
        <animate attributeName="cx" from="8" to="50%" dur="2s"/>
      </circle></svg><circle cx="50%" cy="50%" r="2"/>)");
  ASSERT_TRUE(dom);
  struct Circles : RecordingCanvas {
    std::vector<float> xs, ys;
    void DrawCircle(const char*, float x, float y, float,
                    const SrSVGRenderState&) override {
      xs.push_back(x);
      ys.push_back(y);
    }
  };
  auto* inner = dom->GetElementById("inner");
  auto check = [&](float x, float y) {
    Circles canvas;
    dom->RenderAtTime(&canvas, {0, 0, 600, 300}, 1);
    dom->Render(&canvas);
    EXPECT_EQ((std::vector<float>{4 + x / 2, 100, x, 100}), canvas.xs);
    EXPECT_EQ((std::vector<float>{y, 50, y, 50}), canvas.ys);
  };
  check(40, 20);
  ASSERT_TRUE(dom->SetAttribute(inner, "width", "20%"));
  ASSERT_TRUE(dom->SetAttribute(inner, "height", "20"));
  check(20, 10);
  ASSERT_TRUE(dom->SetAttribute(inner, "viewBox", "0 0 60 30"));
  check(30, 15);
  ASSERT_TRUE(dom->RemoveAttribute(inner, "viewBox"));
  check(20, 10);
  ASSERT_TRUE(dom->RemoveAttribute(inner, "width"));
  check(100, 10);
  ASSERT_TRUE(dom->SetAttribute(inner, "height", "0"));
  Circles canvas;
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  EXPECT_EQ((std::vector<float>{100, 100}), canvas.xs);
}

TEST(SVGDOMUpdates, NestedViewportUsesParentSizeForMissingDimensions) {
  auto dom = Parse(R"(<svg id="outer" width="80" height="40"><svg id="inner">
      <animate attributeName="width" to="40" dur="2s"/>
      <circle cx="50%" cy="50%" r="2"/></svg></svg>)");
  ASSERT_TRUE(dom);
  SampledCircleCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(30, canvas.cx);
  EXPECT_FLOAT_EQ(20, canvas.cy);
  dom->Render(&canvas);
  EXPECT_FLOAT_EQ(40, canvas.cx);
  ASSERT_TRUE(dom->MoveBefore(dom->Root(), dom->GetElementById("inner")));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(60, canvas.cx);
  EXPECT_FLOAT_EQ(50, canvas.cy);
}

TEST(SVGDOMUpdates, AnimatedViewportSizesFeedNestedResourceLengths) {
  auto dom = Parse(R"svg(<svg id="outer" width="80" height="40">
    <animate attributeName="width" from="80" to="40" dur="2s"/>
    <svg width="50%" height="50%">
      <defs id="defs"><clipPath id="clip"><rect width="50%" height="50%">
        <animate attributeName="width" from="4" to="50%" dur="2s"/>
      </rect></clipPath></defs>
      <circle cx="50%" cy="50%" r="1"/>
    </svg></svg>
    <rect width="100" height="50" clip-path="url(#clip)"/>)svg");
  ASSERT_TRUE(dom);
  struct RectPaths : TestPathFactory {
    std::vector<SrSVGBox> boxes;
    std::unique_ptr<canvas::Path> CreateRect(float x, float y, float rx,
                                             float ry, float w,
                                             float h) override {
      boxes.push_back({x, y, w, h});
      return TestPathFactory::CreateRect(x, y, rx, ry, w, h);
    }
  };
  struct Canvas : SampledCircleCanvas {
    RectPaths paths;
    canvas::PathFactory* PathFactory() override { return &paths; }
  };
  auto check = [&](double time, float cx, float width, float height) {
    Canvas canvas;
    dom->RenderAtTime(&canvas, time);
    EXPECT_FLOAT_EQ(cx, canvas.cx);
    EXPECT_FLOAT_EQ(10, canvas.cy);
    ASSERT_EQ(3u, canvas.paths.boxes.size());
    EXPECT_FLOAT_EQ(width, canvas.paths.boxes.back().width);
    EXPECT_FLOAT_EQ(height, canvas.paths.boxes.back().height);
  };
  check(1, 15, 9.5, 10);
  check(2, 20, 20, 10);
  ASSERT_TRUE(dom->MoveBefore(dom->Root(), dom->GetElementById("defs")));
  check(1, 15, 52, 50);
}

TEST(SVGDOMUpdates, OnlyTheRootInitializesTheCanvasViewport) {
  auto dom = Parse(R"(<rect width="200" height="100" fill="white"/>
    <svg id="inner" width="80" height="40" viewBox="0 0 40 20">
      <rect width="50" height="50"/>
    </svg><svg><defs/></svg><rect width="4" height="4"/>)");
  ASSERT_TRUE(dom);
  struct Frames : RecordingCanvas {
    int clears = 0;
    void SetViewBox(float, float, float, float) override {
      ++clears;
      draws.clear();
    }
  } canvas;
  dom->Render(&canvas);
  EXPECT_EQ(1, canvas.clears);
  ASSERT_EQ(3u, canvas.draws.size());
  EXPECT_EQ(NSVG_RGB(255, 255, 255), canvas.draws[0].color);
  EXPECT_FLOAT_EQ(2, canvas.draws[1].matrix[0]);
  EXPECT_FLOAT_EQ(1, canvas.draws[2].matrix[0]);
  ASSERT_FALSE(canvas.clips.empty());
  EXPECT_FLOAT_EQ(80, canvas.clips.front().width);
  EXPECT_FLOAT_EQ(40, canvas.clips.front().height);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("inner"), "width", "0"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_EQ(2, canvas.clears);
  EXPECT_EQ(2u, canvas.draws.size());
}

TEST(SVGDOMUpdates, NestedTransformMovesTheClipBeforeViewBoxScaling) {
  auto dom = Parse(R"svg(<svg id="inner" width="80" height="40"
      viewBox="0 0 40 20" transform="translate(10 0)">
      <rect width="100%" height="100%"/>
      <animateTransform attributeName="transform" type="translate"
                        from="0 0" to="100 0" dur="2s"/>
      <animateMotion path="M0 0 H20" dur="2s"/>
    </svg><rect width="3" height="4"/>)svg");
  ASSERT_TRUE(dom);
  struct Canvas : RecordingCanvas {
    std::vector<std::array<float, 6>> clip_matrices;
    void ClipPath(canvas::Path* path, SrSVGFillRule rule) override {
      clip_matrices.push_back(matrix);
      RecordingCanvas::ClipPath(path, rule);
    }
  } canvas;
  auto check = [&](float x, bool sibling) {
    ASSERT_EQ(1u, canvas.clip_matrices.size());
    EXPECT_FLOAT_EQ(1, canvas.clip_matrices.front()[0]);
    EXPECT_FLOAT_EQ(x, canvas.clip_matrices.front()[4]);
    ASSERT_EQ(sibling ? 2u : 1u, canvas.draws.size());
    EXPECT_FLOAT_EQ(2, canvas.draws[0].matrix[0]);
    EXPECT_FLOAT_EQ(x, canvas.draws[0].matrix[4]);
    if (sibling) {
      EXPECT_FLOAT_EQ(1, canvas.draws[1].matrix[0]);
      EXPECT_FLOAT_EQ(0, canvas.draws[1].matrix[4]);
    }
    EXPECT_TRUE(canvas.stack.empty());
    EXPECT_FLOAT_EQ(0, canvas.matrix[4]);
    canvas.clip_matrices.clear();
    canvas.draws.clear();
  };
  dom->Render(&canvas);
  check(10, true);
  auto* inner = dom->GetElementById("inner");
  ASSERT_TRUE(dom->SetAttribute(inner, "transform", "translate(100 0)"));
  dom->RenderAtTime(&canvas, 1);
  check(60, true);
  dom->Render(&canvas);
  check(100, true);
  SrSVGRenderContext context{};
  context.view_port = {0, 0, 200, 100};
  context.view_box = {1, 2, 3, 4};
  auto* root = dom->Root()->AsContainer();
  ASSERT_TRUE(root->RenderChildAt(&canvas, context, 0));
  check(100, false);
  ASSERT_TRUE(root->RenderChildPathAt(&canvas, context, {0, 0}));
  check(100, false);
  EXPECT_FLOAT_EQ(3, context.view_box.width);
  ASSERT_TRUE(dom->RemoveAttribute(inner, "transform"));
  dom->Render(&canvas);
  check(0, true);
}

TEST(SVGDOMUpdates, SharedAnimatedClipKeepsItsDefinitionViewport) {
  struct RectPaths : TestPathFactory {
    std::vector<float> positions;
    std::unique_ptr<canvas::Path> CreateRect(float x, float y, float rx,
                                             float ry, float w,
                                             float h) override {
      positions.push_back(x);
      return TestPathFactory::CreateRect(x, y, rx, ry, w, h);
    }
  };
  struct Canvas : RecordingCanvas {
    RectPaths paths;
    std::vector<float> positions;
    canvas::PathFactory* PathFactory() override { return &paths; }
    void DrawRect(const char*, float x, float, float, float, float, float,
                  const SrSVGRenderState&) override {
      positions.push_back(x);
    }
  };
  auto dom = Parse(R"svg(<svg id="inner" viewBox="0 0 80 40">
    <defs><clipPath id="clip"><rect width="8" height="12">
      <animate id="a" attributeName="x" from="4" by="50%" dur="2s"/>
    </rect></clipPath></defs>
    <rect width="8" height="12" clip-path="url(#clip)">
      <animate id="b" attributeName="x" from="4" by="50%" dur="2s"/>
    </rect></svg>
    <rect width="8" height="12" clip-path="url(#clip)">
      <animate id="c" attributeName="x" from="4" by="50%" dur="2s"/>
    </rect>)svg");
  ASSERT_TRUE(dom);
  auto check = [&](float inner, float outer) {
    Canvas canvas;
    dom->RenderAtTime(&canvas, 1);
    dom->Render(&canvas);
    EXPECT_EQ((std::vector<float>{inner, outer, 0, 0}), canvas.positions);
    // Each frame clips to the nested viewport, then applies the two
    // references using the clip definition's own coordinate system.
    EXPECT_EQ((std::vector<float>{0, inner, inner, 0, 0, 0}),
              canvas.paths.positions);
    ASSERT_EQ(6u, canvas.clips.size());
    EXPECT_FLOAT_EQ(200, canvas.clips[0].width);
    EXPECT_FLOAT_EQ(200, canvas.clips[3].width);
  };
  check(24, 54);
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("inner"), "viewBox", "0 0 40 20"));
  check(14, 54);
  for (auto* id : {"a", "b", "c"})
    ASSERT_TRUE(dom->SetAttribute(dom->GetElementById(id), "to", "50%"));
  check(12, 52);
}

TEST(SVGDOMUpdates, FontSizeAnimationUsesTheComputedParentSizeOnce) {
  auto dom = Parse(R"(<text font-size="20"><tspan id="parent" font-size="150%">
    <tspan id="child">abc<animate id="a" attributeName="font-size"
      to="40" begin="1s" dur="2s"/></tspan></tspan></text>)");
  ASSERT_TRUE(dom);
  auto* parent = dom->GetElementById("parent");
  auto* child = dom->GetElementById("child");
  auto check = [&](float base, float middle) {
    RecordingCanvas canvas;
    for (double t : {0., 1., 2., 3.})
      dom->RenderAtTime(&canvas, t);
    dom->Render(&canvas);
    EXPECT_EQ((std::vector<float>{base, base, middle, base, base}),
              canvas.font_sizes);
  };
  check(30, 35);
  ASSERT_TRUE(dom->SetAttribute(parent, "font-size", "125%"));
  check(25, 32.5f);
  ASSERT_TRUE(dom->SetAttribute(child, "font-size", "200%"));
  check(50, 45);
  ASSERT_TRUE(dom->RemoveAttribute(child, "font-size"));
  ASSERT_TRUE(dom->SetAttribute(parent, "font-size", "1.5em"));
  auto* track = dom->GetElementById("a");
  ASSERT_TRUE(dom->SetAttribute(track, "by", "10"));
  ASSERT_TRUE(dom->RemoveAttribute(track, "to"));
  check(30, 35);
  ASSERT_TRUE(dom->RemoveAttribute(parent, "font-size"));
  check(20, 25);

  auto resize = dom->CreateElement("animate");
  auto* animation = resize.get();
  ASSERT_TRUE(dom->InsertBefore(parent, resize));
  ASSERT_TRUE(
      dom->SetAnimationAttributes(animation, {{"attributeName", "font-size"},
                                              {"from", "100%"},
                                              {"to", "200%"},
                                              {"dur", "4s"}}));
  RecordingCanvas canvas;
  for (double t : {1., 2., 3., 4.})
    dom->RenderAtTime(&canvas, t);
  // The child adds 5 to its parent's live size of 30 at the midpoint.
  EXPECT_EQ((std::vector<float>{25, 35, 35, 20}), canvas.font_sizes);
}

TEST(SVGDOMUpdates, SmilMarkerReferenceUsesItsOwnAnimatedBox) {
  auto dom = Parse(R"svg(<marker id="m" markerWidth="40" markerHeight="20"
      viewBox="10 0 40 20" markerUnits="userSpaceOnUse">
    <animate id="ref" attributeName="refX" from="10" to="50%" dur="2s"/>
    <path id="point" d="M10 0L20 0"/></marker>
    <path d="M0 10L80 10" marker-end="url(#m)"/>)svg");
  ASSERT_TRUE(dom);
  auto check = [&](float translate) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1);
    ASSERT_EQ(2u, canvas.draws.size());
    EXPECT_EQ("point", canvas.draws[1].id);
    EXPECT_FLOAT_EQ(translate, canvas.draws[1].matrix[4]);
  };
  // A 50% endpoint includes the box origin. A 50% delta is just a length.
  check(60);
  auto* ref = dom->GetElementById("ref");
  ASSERT_TRUE(dom->SetAttribute(ref, "by", "50%"));
  ASSERT_TRUE(dom->RemoveAttribute(ref, "to"));
  check(60);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("m"), "viewBox"));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("m"), "markerWidth", "20"));
  check(65);
}

TEST(SVGDOMUpdates, SmilMixedRegionLengthsFollowAnimatedUnits) {
  auto dom = Parse(R"(<filter id="f" width=".2">
    <animate attributeName="width" from=".2" by="40%" dur="2s"/>
    <set id="units" attributeName="filterUnits" to="userSpaceOnUse"
         begin=".5s" dur="1s"/>
    </filter><circle r="3"/>)");
  ASSERT_TRUE(dom);
  struct Capture : RecordingCanvas {
    const element::SrSVGFilter* filter = nullptr;
    float width = 0;
    void DrawCircle(const char*, float, float, float,
                    const SrSVGRenderState&) override {
      SrSVGRenderContext context{};
      context.view_box = {0, 0, 200, 100};
      width = filter->ResolveFilterRegion({0, 0, 50, 20}, context).width;
    }
  } canvas;
  canvas.filter = static_cast<element::SrSVGFilter*>(dom->GetElementById("f"));
  ASSERT_TRUE(canvas.filter);
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(40.2f, canvas.width);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("units"), "to",
                                "objectBoundingBox"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(20, canvas.width);
  dom->RenderAtTime(&canvas, 2);
  EXPECT_FLOAT_EQ(10, canvas.width);
}

TEST(SVGDOMUpdates, SmilAccumulatesTheFinalValueOfEachCompletedRepeat) {
  auto dom = Parse(R"(<circle cx="20" r="3">
    <animate id="a" attributeName="cx" from="10" to="40" dur="1s"
             accumulate="sum" repeatCount="3" fill="freeze"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto check = [&] {
    EXPECT_FLOAT_EQ(25, SampleCircleX(*dom, .5));
    EXPECT_FLOAT_EQ(50, SampleCircleX(*dom, 1));
    EXPECT_FLOAT_EQ(65, SampleCircleX(*dom, 1.5));
    EXPECT_FLOAT_EQ(120, SampleCircleX(*dom, 3));
  };
  check();
  ASSERT_TRUE(dom->SetAttribute(a, "values", "10;25;40"));
  check();
  ASSERT_TRUE(dom->RemoveAttribute(a, "values"));
  ASSERT_TRUE(dom->RemoveAttribute(a, "to"));
  ASSERT_TRUE(dom->SetAttribute(a, "by", "30"));
  check();
  ASSERT_TRUE(dom->RemoveAttribute(a, "from"));
  EXPECT_FLOAT_EQ(65, SampleCircleX(*dom, 1.5));
  ASSERT_TRUE(dom->RemoveAttribute(a, "accumulate"));
  EXPECT_FLOAT_EQ(35, SampleCircleX(*dom, 1.5));
}

TEST(SVGDOMUpdates, SmilDelayedRepeatsStartAtTheAccumulatedValue) {
  auto dom = Parse(R"(<circle r="3">
    <animate id="a" attributeName="cx" from="1" to="4" dur="100ms"
             begin="10s" accumulate="sum" repeatCount="4" fill="freeze"/>
    </circle>)");
  ASSERT_TRUE(dom);
  EXPECT_FLOAT_EQ(5, SampleCircleX(*dom, 10.1));
  EXPECT_FLOAT_EQ(13, SampleCircleX(*dom, 10.3));
  EXPECT_FLOAT_EQ(16, SampleCircleX(*dom, 10.4));
  ASSERT_TRUE(dom->SetAnimationAttributes(
      dom->GetElementById("a"),
      {{"begin", "100ms"}, {"dur", "140ms"}, {"repeatCount", "14"}}));
  // 100ms + 13 * 140ms is the start of the last iteration.
  EXPECT_FLOAT_EQ(53, SampleCircleX(*dom, 1.92));
  EXPECT_FLOAT_EQ(56, SampleCircleX(*dom, 2.06));
}

TEST(SVGDOMUpdates, SmilAccumulatesColorAndMotionEndpoints) {
  auto dom = Parse(R"(<circle r="3">
    <animate id="c" attributeName="fill" from="#0a0000" by="#1e0000"
             dur="1s" accumulate="sum" repeatCount="3"/>
    <animateMotion id="m" path="M10 0L40 0" dur="1s"
                   accumulate="sum" repeatCount="3"/></circle>)");
  ASSERT_TRUE(dom);
  auto check = [&] {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, 1.5);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_EQ(NSVG_RGB(65, 0, 0), canvas.draws[0].color);
    EXPECT_FLOAT_EQ(65, canvas.draws[0].matrix[4]);
  };
  check();
  auto* motion = dom->GetElementById("m");
  ASSERT_TRUE(dom->RemoveAttribute(motion, "path"));
  ASSERT_TRUE(dom->SetAttribute(motion, "values", "10 0;40 0"));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("c"), "to", "#280000"));
  check();
}

TEST(SVGDOMUpdates, SmilNonInterpolableAttributesUseDiscreteTiming) {
  auto dom = Parse(R"(<circle stroke="black" stroke-linecap="square" r="3">
    <animate id="a" attributeName="stroke-linecap" values="butt;round"
             dur="2s"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto check = [&](double time, SrSVGStrokeCap cap) {
    RecordingCanvas canvas;
    dom->RenderAtTime(&canvas, time);
    ASSERT_EQ(1u, canvas.draws.size());
    EXPECT_EQ(cap, canvas.draws[0].stroke_cap);
  };
  check(.99, SR_SVG_STROKE_CAP_BUTT);
  check(1, SR_SVG_STROKE_CAP_ROUND);
  check(2, SR_SVG_STROKE_CAP_SQUARE);
  ASSERT_TRUE(dom->SetAttribute(a, "calcMode", "linear"));
  check(1.5, SR_SVG_STROKE_CAP_ROUND);
  ASSERT_TRUE(dom->SetAttribute(a, "calcMode", "discrete"));
  ASSERT_TRUE(dom->RemoveAttribute(a, "calcMode"));
  check(1.5, SR_SVG_STROKE_CAP_ROUND);
  ASSERT_TRUE(dom->SetAttribute(a, "keyTimes", "0;.75"));
  check(1, SR_SVG_STROKE_CAP_BUTT);
  check(1.5, SR_SVG_STROKE_CAP_ROUND);
  ASSERT_TRUE(dom->RemoveAttribute(a, "keyTimes"));
  ASSERT_TRUE(dom->SetAnimationAttributes(
      a, {{"attributeName", "cx"}, {"values", "10;90"}}));
  EXPECT_FLOAT_EQ(50, SampleCircleX(*dom, 1));
}

TEST(SVGDOMUpdates, SmilToOnlyUsesTheUnderlyingValueOnce) {
  auto dom = Parse(R"(<circle id="dot" cx="20" r="3">
    <animate id="a" attributeName="cx" to="80" dur="2s" additive="sum"
             accumulate="sum" repeatCount="2"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  EXPECT_FLOAT_EQ(50, SampleCircleX(*dom, 1));
  EXPECT_FLOAT_EQ(50, SampleCircleX(*dom, 3));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("dot"), "cx", "40"));
  EXPECT_FLOAT_EQ(60, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->SetAttribute(a, "from", "10"));
  EXPECT_FLOAT_EQ(85, SampleCircleX(*dom, 1));
  ASSERT_TRUE(dom->RemoveAttribute(a, "from"));
  EXPECT_FLOAT_EQ(60, SampleCircleX(*dom, 1));
  EXPECT_FLOAT_EQ(40, SampleCircleX(*dom, 4));
}

TEST(SVGDOMUpdates, SmilKeyListsAllowOneTrailingSemicolon) {
  auto dom = Parse(R"(<circle cx="6" r="3">
    <animate id="a" attributeName="cx" values="10;50;" dur="2s"
             calcMode="spline" keyTimes="0;1; " keySplines="0 0 1 1;"/>
    <animateMotion id="m" path="M0 0 L100 0" calcMode="linear" dur="2s"
                   keyPoints="0;1; " keyTimes="0;1;"/></circle>)");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto* m = dom->GetElementById("m");
  EXPECT_NEAR(30, SampleCircleX(*dom, 1), .01f);
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_NEAR(50, canvas.draws[0].matrix[4], .01f);
  ASSERT_TRUE(dom->SetAttribute(a, "keyTimes", "0;1;"));
  ASSERT_TRUE(dom->SetAttribute(a, "keySplines", "0 0 1 0; "));
  ASSERT_TRUE(dom->SetAttribute(m, "keyPoints", "0;.5;"));
  EXPECT_FALSE(dom->SetAttribute(a, "keyTimes", "0;;1"));
  EXPECT_FALSE(dom->SetAttribute(m, "keyPoints", "0;.5;;"));
  EXPECT_NEAR(15, SampleCircleX(*dom, 1), .01f);
  dom->RenderAtTime(&canvas, 1);
  ASSERT_EQ(2u, canvas.draws.size());
  EXPECT_NEAR(25, canvas.draws[1].matrix[4], .01f);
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
                    "0 0 1 1;;0 0 1 1", "0 0 1 1;;", "0+0 1 1"})
    EXPECT_FALSE(dom->SetAttribute(a, "keySplines", bad)) << bad;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_NEAR(15, canvas.cx, .01f);
  EXPECT_FALSE(dom->SetAttribute(a, "keySplines", "0,0,1,1 ; 0 0 1 0"));
  ASSERT_TRUE(
      dom->SetAnimationAttributes(a, {{"keySplines", "0,0,1,1 ; 0 0 1 0"},
                                      {"keyTimes", "0;.5;1"},
                                      {"values", "10;30;50"}}));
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
    EXPECT_FALSE(dom->SetAttribute(track, "calcMode", "linear"));
    check(30);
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
  EXPECT_FALSE(dom->SetAttribute(track, "calcMode", "spline"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(30, canvas.cx);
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
  EXPECT_FALSE(dom->SetAttribute(track, "calcMode", "spline"));
  check(20);
  ASSERT_TRUE(dom->SetAttribute(track, "keySplines", "0 0 1 1;0 0 1 1"));
  ASSERT_TRUE(dom->SetAttribute(track, "calcMode", "spline"));
  check(20);
  EXPECT_FALSE(dom->SetAttribute(track, "keyTimes", "0;.25;.75"));
  check(20);
  ASSERT_TRUE(dom->SetAnimationAttributes(
      track, {{"calcMode", "discrete"}, {"keyTimes", "0;.25;.75"}}));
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
  EXPECT_FALSE(dom->SetAttribute(track, "keyPoints", "0;.25;1"));
  check(50);
  ASSERT_TRUE(dom->RemoveAttribute(track, "keyTimes"));
  ASSERT_TRUE(dom->SetAttribute(track, "keyPoints", "0;.25;1"));
  check(0);
  EXPECT_FALSE(dom->SetAttribute(track, "keyTimes", "0;1"));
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

TEST(SVGDOMUpdates, CurrentColorFollowsLiveParents) {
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
    {"g", "svg", "fill", "red"},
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
  // The inline declaration is also the base for this to-only animation.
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

TEST(SVGDOMUpdates, InlineStyleRestoredAfterDynamicAnimation) {
  auto dom = Parse(
      R"(<circle id="c" r="5" fill="white" style="fill:green;fill:red"/>)");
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

TEST(SVGDOMUpdates, XlinkAnimationOverridesAndRestoresThePreferredBaseHref) {
  for (const auto* refs :
       {R"(href="#a" xlink:href="#b")", R"(xlink:href="#b" href="#a")"}) {
    auto dom =
        Parse(std::string(R"(<defs><circle id="a" r="3"/><circle id="b" r="4"/>
      </defs><use id="u" )") +
              refs + R"(>
        <set id="s" attributeName="xlink:href" to="#b" dur="2s"/>
      </use>)");
    ASSERT_TRUE(dom);
    auto* u = dom->GetElementById("u");
    auto* s = dom->GetElementById("s");
    EXPECT_DOUBLE_EQ(2, dom->AnimationTimelineEndSeconds());
    RecordingCanvas canvas;
    dom->Render(&canvas);
    dom->RenderAtTime(&canvas, 1);
    dom->RenderAtTime(&canvas, 3);
    ASSERT_TRUE(dom->SetAttribute(s, "attributeName", "href"));
    ASSERT_TRUE(dom->SetAttribute(s, "attributeName", "xlink:href"));
    ASSERT_TRUE(dom->RemoveAttribute(u, "href"));
    ASSERT_TRUE(dom->SetAttribute(s, "to", "#a"));
    dom->RenderAtTime(&canvas, 1);
    dom->Render(&canvas);
    ASSERT_EQ(5u, canvas.draws.size());
    EXPECT_EQ("a", canvas.draws[0].id);
    EXPECT_EQ("b", canvas.draws[1].id);
    EXPECT_EQ("a", canvas.draws[2].id);
    EXPECT_EQ("a", canvas.draws[3].id);
    EXPECT_EQ("b", canvas.draws[4].id);
  }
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

TEST(SVGDOMUpdates,
     RemovedGeometryInterpolatesFromAuthoredBaseAndRestoresZero) {
  auto dom = Parse(R"(<circle id="c" cx="40" cy="20" r="2">
    <animate attributeName="cx" to="200" dur="2s"/>
    <animate attributeName="cy" to="100" dur="2s"/>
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

TEST(SVGDOMUpdates, OnlyStaticRectGeometryCopiesTheOtherRadius) {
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
  auto* x = dom->GetElementById("x");
  auto* y = dom->GetElementById("y");
  dom->RenderAtTime(&canvas, 1);
  EXPECT_EQ((std::vector<float>{17, 17}), canvas.radii);
  canvas.radii.clear();
  ASSERT_TRUE(dom->RemoveAttribute(x, "rx"));
  ASSERT_TRUE(dom->RemoveAttribute(y, "ry"));
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, 1);
  dom->Render(&canvas);
  EXPECT_EQ((std::vector<float>{10, 12, 15, 15, 10, 12}), canvas.radii);
  // The viewport is 200 by 100. Never re-interpret ry against the width
  // or rx against the height when sampling the other axis.
  ASSERT_TRUE(dom->SetAttribute(x, "ry", "10%"));
  ASSERT_TRUE(dom->SetAttribute(y, "rx", "10%"));
  canvas.radii.clear();
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, 1);
  dom->RenderAtTime(&canvas, 2);
  EXPECT_EQ((std::vector<float>{10, 20, 15, 15, 10, 20}), canvas.radii);
}

TEST(SVGDOMUpdates, ToAnimationsFollowInheritedOpacity) {
  auto dom = Parse(R"(<g id="p" fill-opacity=".6" stroke-opacity=".8"
     ><g><circle id="c" r="3" stroke="red"
      fill-opacity=".9" stroke-opacity=".9">
    <animate attributeName="fill-opacity" to=".2" dur="2s"/>
    <animate attributeName="stroke-opacity" to=".4" dur="2s"/>
    </circle></g></g>)");
  ASSERT_TRUE(dom);
  for (auto* name : {"fill-opacity", "stroke-opacity"})
    ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("c"), name));
  RecordingCanvas canvas;
  dom->RenderAtTime(&canvas, 1.5);
  ASSERT_EQ(1u, canvas.draws.size());
  EXPECT_FLOAT_EQ(.3f, canvas.draws.back().opacity);
  EXPECT_FLOAT_EQ(.5f, canvas.draws.back().stroke_opacity);
  auto* parent = dom->GetElementById("p");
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
      <animate attributeName="stroke-width" to="30" dur="2s"/>
    </circle></g></g>
    <g id="b" fill="#0000c8" stroke="#c80000" stroke-width="4"/>)");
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
      <animate attributeName="offset" to=".8" dur="2s"/>
      <animate attributeName="stop-opacity" to=".2" dur="2s"/>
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
    <animate attributeName="flood-opacity" to=".2" dur="2s"/>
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
  EXPECT_DOUBLE_EQ(0, dom->AnimationTimelineEndSeconds());
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(0, canvas.cx);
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

class GradientGeometryCanvas : public RecordingCanvas {
 public:
  float x1 = -1, x2 = -1, y1 = -1, y2 = -1;
  float cx = -1, cy = -1, radius = -1, fx = -1, fy = -1;
  std::vector<float> endpoints;

  void UpdateLinearGradient(const char*, const float (&)[6], GradientSpread,
                            float left, float right, float top, float bottom,
                            const std::vector<SrStop>&,
                            SrSVGObjectBoundingBoxUnitType) override {
    x1 = left;
    x2 = right;
    y1 = top;
    y2 = bottom;
    endpoints.push_back(right);
  }
  void UpdateRadialGradient(const char*, const float (&)[6], GradientSpread,
                            float x, float y, float r, float focus_x,
                            float focus_y, const std::vector<SrStop>&,
                            SrSVGObjectBoundingBoxUnitType) override {
    cx = x;
    cy = y;
    radius = r;
    fx = focus_x;
    fy = focus_y;
  }
};

TEST(SVGDOMUpdates, GradientLengthsFollowUnitsAcrossSamplingAndReset) {
  auto dom = Parse(R"svg(<defs>
    <linearGradient id="g" gradientUnits="userSpaceOnUse" x1="10%" y1="10%"
                    x2="20" y2="50%">
      <animate id="a" attributeName="x2" from="20" by="80" dur="2s"/>
      <animate attributeName="y2" from="20" by="40%" dur="2s"/>
    </linearGradient></defs>
    <rect width="200" height="100" fill="url(#g)"/>)svg");
  ASSERT_TRUE(dom);
  auto* a = dom->GetElementById("a");
  auto* g = dom->GetElementById("g");
  GradientGeometryCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(60, canvas.x2);
  EXPECT_FLOAT_EQ(40, canvas.y2);
  ASSERT_TRUE(dom->SetAttribute(a, "by", "40%"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(60, canvas.x2);
  EXPECT_FLOAT_EQ(20, canvas.x1);
  EXPECT_FLOAT_EQ(10, canvas.y1);
  ASSERT_TRUE(dom->RemoveAttribute(g, "gradientUnits"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(20.2f, canvas.x2);
  EXPECT_FLOAT_EQ(.1f, canvas.y1);
  ASSERT_TRUE(dom->SetAttribute(g, "gradientUnits", "userSpaceOnUse"));
  ASSERT_TRUE(dom->RemoveAttribute(g, "x2"));
  dom->Render(&canvas);
  EXPECT_FLOAT_EQ(200, canvas.x2);
  EXPECT_FLOAT_EQ(50, canvas.y2);
  ASSERT_TRUE(dom->SetAttribute(dom->Root(), "viewBox", "0 0 400 200"));
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(100, canvas.x2);
  EXPECT_FLOAT_EQ(60, canvas.y2);
  dom->Render(&canvas);
  EXPECT_FLOAT_EQ(400, canvas.x2);
}

TEST(SVGDOMUpdates, RadialGradientUsesTheSampledUnitsAndCenter) {
  auto dom = Parse(R"svg(<defs><radialGradient id="g">
      <animate attributeName="fx" to="100" dur="2s"/>
      <animate attributeName="cx" from="20" by="40%" dur="2s"/>
      <animate attributeName="cy" from="20" by="40%" dur="2s"/>
      <animate attributeName="r" from="20" by="40%" dur="2s"/>
      <set attributeName="gradientUnits" to="userSpaceOnUse" dur="2s"/>
    </radialGradient></defs><circle r="8" fill="url(#g)"/>)svg");
  ASSERT_TRUE(dom);
  GradientGeometryCanvas canvas;
  dom->RenderAtTime(&canvas, 1);
  EXPECT_FLOAT_EQ(60, canvas.cx);
  EXPECT_FLOAT_EQ(40, canvas.cy);
  EXPECT_FLOAT_EQ(80, canvas.fx);
  EXPECT_FLOAT_EQ(40, canvas.fy);
  EXPECT_NEAR(20 + .2 * std::sqrt(25000.), canvas.radius, .001);
  dom->RenderAtTime(&canvas, 3);
  EXPECT_FLOAT_EQ(.5f, canvas.cx);
  EXPECT_FLOAT_EQ(.5f, canvas.fx);
  EXPECT_FLOAT_EQ(.5f, canvas.radius);
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("g"), "gradientUnits",
                                "userSpaceOnUse"));
  dom->Render(&canvas);
  EXPECT_FLOAT_EQ(100, canvas.cx);
  EXPECT_FLOAT_EQ(50, canvas.cy);
  EXPECT_FLOAT_EQ(100, canvas.fx);
  EXPECT_FLOAT_EQ(50, canvas.fy);
  EXPECT_NEAR(.5 * std::sqrt(25000.), canvas.radius, .001);
}

TEST(SVGDOMUpdates, ReferencedGradientUsesItsOwnViewportAcrossConsumers) {
  auto dom = Parse(R"svg(<defs>
    <linearGradient id="g" gradientUnits="userSpaceOnUse">
      <animate attributeName="x2" from="20" by="40%" dur="2s"/>
    </linearGradient></defs>
    <circle r="5" fill="url(#g)"/>
    <svg id="inner" viewBox="0 0 100 50"><circle r="5" fill="url(#g)"/></svg>
    <circle r="5" fill="url(#g)"/>)svg");
  ASSERT_TRUE(dom);
  auto sample = [&](double t) {
    GradientGeometryCanvas canvas;
    dom->RenderAtTime(&canvas, t);
    return canvas.endpoints;
  };
  EXPECT_EQ((std::vector<float>{60, 60, 60}), sample(1));
  ASSERT_TRUE(dom->SetAttribute(dom->GetElementById("inner"), "viewBox",
                                "0 0 300 150"));
  EXPECT_EQ((std::vector<float>{60, 60, 60}), sample(1));
  EXPECT_EQ((std::vector<float>{200, 200, 200}), sample(3));
  auto* inner = dom->GetElementById("inner");
  ASSERT_TRUE(dom->MoveBefore(inner, dom->FirstChild(dom->Root()),
                              dom->FirstChild(inner)));
  EXPECT_EQ((std::vector<float>{80, 80, 80}), sample(1));
  EXPECT_EQ((std::vector<float>{300, 300, 300}), sample(3));
}

TEST(SVGDOMUpdates, GradientBaseAfterSampling) {
  GradientGeometryCanvas canvas;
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

TEST(SVGDOMUpdates, ClipRuleAppliesToEachChildBeforeUnion) {
  struct Paths : TestPathFactory {
    std::vector<SrSVGFillRule> rules;
    void Op(canvas::Path*, canvas::Path* child, canvas::OP op) override {
      ASSERT_EQ(op, canvas::OP::UNION);
      rules.push_back(static_cast<TestPath*>(child)->fill_rule);
    }
  };
  struct Canvas : RecordingCanvas {
    Paths paths;
    canvas::PathFactory* PathFactory() override { return &paths; }
  } canvas;
  auto dom = Parse(R"svg(<defs>
    <path id="ring" d="M0 0H100V100H0Z M20 20H80V80H20Z"/>
    <clipPath id="clip" clip-rule="evenodd">
      <use href="#ring"/>
      <path id="override" style="clip-rule:nonzero" fill-rule="evenodd"
          d="M40 40H90V90H40Z M50 50H70V70H50Z"/>
      <set attributeName="clip-rule" to="nonzero" dur="1s"/>
    </clipPath></defs><rect width="100" height="100" clip-path="url(#clip)"/>)svg");
  ASSERT_TRUE(dom);
  auto* clip = dom->GetElementById("clip");
  auto check = [&](double time, SrSVGFillRule first, SrSVGFillRule second) {
    canvas.paths.rules.clear();
    dom->RenderAtTime(&canvas, time);
    EXPECT_EQ(canvas.paths.rules, (std::vector<SrSVGFillRule>{first, second}));
  };
  check(.5, SR_SVG_FILL, SR_SVG_FILL);
  check(1, SR_SVG_EO_FILL, SR_SVG_FILL);
  auto* shape = dom->GetElementById("override");
  ASSERT_FALSE(dom->SetAttribute(shape, "clip-rule", "unknown"));
  check(1, SR_SVG_EO_FILL, SR_SVG_FILL);
  ASSERT_TRUE(dom->SetAttribute(shape, "clip-rule", "inherit"));
  check(1, SR_SVG_EO_FILL, SR_SVG_EO_FILL);
  ASSERT_TRUE(
      dom->SetAttribute(dom->GetElementById("ring"), "clip-rule", "nonzero"));
  check(1, SR_SVG_FILL, SR_SVG_EO_FILL);
  ASSERT_TRUE(dom->RemoveAttribute(dom->GetElementById("ring"), "clip-rule"));
  ASSERT_TRUE(dom->RemoveAttribute(shape, "clip-rule"));
  ASSERT_TRUE(dom->RemoveAttribute(clip, "clip-rule"));
  check(1, SR_SVG_FILL, SR_SVG_FILL);
  ASSERT_TRUE(dom->SetAttribute(clip, "clip-rule", "evenodd"));
  check(1, SR_SVG_EO_FILL, SR_SVG_EO_FILL);
}

TEST(SVGDOMUpdates, InvalidClipRulePreservesTheBaseAcrossAnimation) {
  auto dom = Parse(R"svg(<defs>
    <clipPath id="clip" clip-rule="invalid"><rect width="50" height="20"/>
      <set id="rule" attributeName="clip-rule" to="nonzero" dur="1s"/>
    </clipPath></defs><rect width="100" height="20" clip-path="url(#clip)"/>)svg");
  ASSERT_TRUE(dom);
  auto* clip =
      static_cast<element::SrSVGClipPath*>(dom->GetElementById("clip"));
  ASSERT_TRUE(clip);
  EXPECT_EQ(clip->clip_rule(), SR_SVG_FILL);
  ASSERT_TRUE(dom->SetAttribute(clip, "clip-rule", "evenodd"));
  EXPECT_FALSE(dom->SetAttribute(clip, "clip-rule", "invalid"));
  EXPECT_FALSE(dom->SetAttribute(dom->GetElementById("rule"), "to", "bad"));
  struct Paths : TestPathFactory {
    std::vector<SrSVGFillRule> rules;
    void Op(canvas::Path*, canvas::Path* child, canvas::OP) override {
      rules.push_back(static_cast<TestPath*>(child)->fill_rule);
    }
  };
  struct Canvas : RecordingCanvas {
    Paths paths;
    canvas::PathFactory* PathFactory() override { return &paths; }
  } canvas;
  dom->Render(&canvas);
  dom->RenderAtTime(&canvas, .5);
  dom->RenderAtTime(&canvas, 1);
  EXPECT_EQ(clip->clip_rule(), SR_SVG_EO_FILL);
  ASSERT_TRUE(dom->RemoveAttribute(clip, "clip-rule"));
  dom->Render(&canvas);
  EXPECT_EQ(clip->clip_rule(), SR_SVG_FILL);
  EXPECT_EQ(canvas.paths.rules,
            (std::vector<SrSVGFillRule>{SR_SVG_EO_FILL, SR_SVG_FILL,
                                        SR_SVG_EO_FILL, SR_SVG_FILL}));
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
  original->ParseAndSetAttribute("color", "green");
  auto shape = std::unique_ptr<element::SrSVGPath>(element::SrSVGPath::Make());
  auto use = std::unique_ptr<element::SrSVGUse>(element::SrSVGUse::Make());
  ASSERT_TRUE(shape->ParseAndSetAttribute("d", "M10 10L20 10"));
  shape->inherit_fill_paint_ = original->fill_;
  shape->inherit_stroke_paint_ = original->stroke_;
  ASSERT_TRUE(shape->ParseAndSetAttribute("clip-path", "url(#clip)"));
  ASSERT_TRUE(shape->ParseAndSetAttribute("mask", "url(#mask)"));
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
    ASSERT_TRUE(shape->clip_path_);
    ASSERT_TRUE(shape->mask_);
    EXPECT_STREQ("#clip", shape->clip_path_->content.iri);
    EXPECT_STREQ("#mask", shape->mask_->content.iri);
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
