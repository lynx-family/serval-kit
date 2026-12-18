// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_ELEMENT_SRSVGNODE_H_
#define SVG_INCLUDE_ELEMENT_SRSVGNODE_H_

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include "SrSVGTypes.h"
#include "canvas/SrCanvas.h"

namespace serval::svg {

namespace parser {
class SrSVGDOM;
struct SrSVGTraversalState;
}  // namespace parser

namespace canvas {
class SrCanvas;
}  // namespace canvas

namespace element {

class SrSVGAnimation;
class SrSVGContainer;
class SrSVGNodeBase;

using IDMapper = std::unordered_map<std::string, SrSVGNodeBase*>;

enum class SrSVGTag {
  kAnimate,
  kAnimateColor,
  kAnimateMotion,
  kAnimateTransform,
  kCircle,
  kClipPath,
  kDefs,
  kEllipse,
  kFeBlend,
  kFeColorMatrix,
  kFeComposite,
  kFeFlood,
  kFeGaussianBlur,
  kFeOffset,
  kFilter,
  kG,
  kImage,
  kLine,
  kLinearGradient,
  kMask,
  kMarker,
  kMPath,
  kPath,
  kPattern,
  kPolygon,
  kPolyline,
  kRadialGradient,
  kRect,
  kStop,
  kSvg,
  kSet,
  kText,
  kTextLiteral,
  kTSpan,
  kUse
};

class SrSVGNodeBase {
 public:
  virtual ~SrSVGNodeBase() = default;
  void Render(canvas::SrCanvas* canvas, SrSVGRenderContext& context);
  virtual bool ParseAndSetAttribute(const char* name, const char* value) = 0;
  virtual bool SetAnimatedPathData(const SrPathData* path_data) {
    return false;
  }
  void SetDiagnosticSink(const SrSVGDiagnosticSink* diagnostic_sink) {
    diagnostic_sink_ = diagnostic_sink;
  }
  virtual void AppendChild(SrSVGNodeBase*) {}
  SrSVGContainer* AsContainer();
  virtual std::unique_ptr<canvas::Path> AsPath(
      canvas::PathFactory* path_factory, SrSVGRenderContext* context,
      bool include_transform = true) const {
    return nullptr;
  }
  virtual bool IsSVGNode() const { return false; }
  SrSVGTag Tag() const { return tag_; }
  const std::string& Id() const { return id_; }
  virtual void StoreAttribute(const char* name, const char* value) {}
  virtual void AddAnimation(SrSVGAnimation*) {}
  virtual bool HasAnimations() const { return false; }
  virtual void ApplyAnimations(double, const IDMapper*) {}
  virtual void RestoreAnimatedAttributes() {}

 protected:
  explicit SrSVGNodeBase(SrSVGTag tag) : tag_(tag) {}
  enum class RenderMode { kNormal, kReferencedMaskOrMarker };
  // A nonempty path selects the source children only. Clip, mask and filter
  // processing, including any referenced content, stays on the normal path.
  bool RenderInternal(canvas::SrCanvas* canvas, SrSVGRenderContext& context,
                      const size_t* path, size_t count,
                      RenderMode mode = RenderMode::kNormal);
  virtual bool HasChildren() const { return false; }
  virtual void OnRender(canvas::SrCanvas* canvas, SrSVGRenderContext& context) {
  }
  virtual bool OnPrepareToRender(canvas::SrCanvas* canvas,
                                 SrSVGRenderContext& context) const {
    return false;
  }
  // Attribute setters retain their default or current value if parsing fails.
  enum class LengthRange { kAny, kNonNegative };
  template <typename Length>
  static bool ParseLengthAttribute(const char* value, Length& out,
                                   LengthRange range = LengthRange::kAny) {
    SrSVGLength length;
    if (!parse_serval_length(value, &length) ||
        (range == LengthRange::kNonNegative && length.value < 0.f))
      return false;
    out = length;
    return true;
  }
  static bool IsValidPaintDeclaration(std::string_view name,
                                      const std::string& value);
  void ParseStyle(const char* str);
  bool ParseNameValue(const char* start, const char* end);

 public:
  // The document parent also exists for definitions, stops and SMIL tracks
  // that do not occur in their parent's paint list.
  SrSVGNodeBase* authored_parent_{nullptr};
  std::optional<SrSVGColor> color_;
  std::optional<SrSVGColor> inherit_color_;
  const SrSVGDiagnosticSink* diagnostic_sink_{nullptr};

 protected:
  std::string id_;

 private:
  SrSVGTag tag_;
};

enum class SrSVGTransformBox {
  kViewBox,
  kFillBox,
  kStrokeBox,
};

class SrSVGNode : public SrSVGNodeBase {
  friend class parser::SrSVGDOM;
  using MarkerReferences = std::array<std::optional<std::string>, 3>;

 public:
  // Leave xform unchanged on failure. The legacy wrapper uses identity.
  static bool TryParseTransform(const char* str, float* xform);
  struct StrokeStyle {
    SrSVGStrokeCap cap{SR_SVG_STROKE_CAP_BUTT};
    SrSVGStrokeJoin join{SR_SVG_STROKE_JOIN_MITER};
    float miter_limit{s_stroke_miter_limit};
    SrSVGLength offset{0.f, SR_SVG_UNITS_NUMBER};
    const std::vector<float>* dashes{nullptr};
  };
  // Temporarily apply parent inheritance to a child or a use reference.
  // Nested rendering restores each node's previous state on scope exit.
  class ScopedInheritance {
   public:
    ScopedInheritance(SrSVGNode& node, const SrSVGNode& parent,
                      const SrSVGRenderContext& context);
    ~ScopedInheritance();
    ScopedInheritance(const ScopedInheritance&) = delete;
    ScopedInheritance& operator=(const ScopedInheritance&) = delete;

   private:
    struct InheritedState {
      SrSVGPaint* fill_paint;
      SrSVGPaint* stroke_paint;
      SrSVGPaint* clip_path;
      SrSVGPaint* mask;
      std::optional<SrSVGLength> stroke_width;
      std::optional<float> fill_opacity;
      std::optional<float> stroke_opacity;
      std::optional<SrSVGColor> color;
      MarkerReferences markers;
      std::optional<bool> visible;
      bool scoped_paints;
      const StrokeStyle* stroke;
    };
    struct SavedSample {
      std::string name;
      std::string value;
      SrSVGPaint* paint;
    };
    SrSVGNode& node_;
    InheritedState state_;
    StrokeStyle stroke_;
    std::vector<SavedSample> samples_;
  };

  static void ParseTransform(const char* str, float* xform);
  static int ParseMatrix(float* xform, const char* str);
  static int ParseTranslate(float* xform, const char* str);
  static int ParseScale(float* xform, const char* str);
  static int ParseRotate(float* xform, const char* str);
  static int ParseSkewX(float* xform, const char* str);
  static int ParseSkewY(float* xform, const char* str);
  static int ParseTransformArgs(const char* str, float* args, int maxNa,
                                int* na);
  static const char* ParseNumber(const char* s, char* it, int size);
  static double Atof(const char* s);
  static float ClampOpacity(float opacity);

 public:
  ~SrSVGNode() override;

  bool ParseAndSetAttribute(const char* name, const char* value) override;
  void StoreAttribute(const char* name, const char* value) override;
  void AddAnimation(SrSVGAnimation* animation) override;
  bool HasAnimations() const override { return !animations_.empty(); }
  void ApplyAnimations(double seconds, const IDMapper* id_mapper) override;
  void RestoreAnimatedAttributes() override;
  bool HasTransformOrigin() const { return has_transform_origin_; }
  float TransformOriginX() const { return transform_origin_x_; }
  float TransformOriginY() const { return transform_origin_y_; }
  bool ResolveTransformOrigin(float* x, float* y,
                              const SrSVGRenderContext& context,
                              canvas::PathFactory* path_factory) const;
  void ResolvedTransform(float (&xform)[6], const SrSVGRenderContext& context,
                         canvas::PathFactory* path_factory) const;

  bool IsSVGNode() const override { return true; }

 protected:
  explicit SrSVGNode(SrSVGTag tag) : SrSVGNodeBase(tag) {}

  bool IsVisible() const;
  StrokeStyle ResolveStrokeStyle() const;
  static SrSVGNodeBase* ResolvePaintServer(const SrSVGPaint* paint,
                                           const SrSVGRenderContext& context);
  std::unique_ptr<canvas::Path> ChildPath(SrSVGNodeBase* child,
                                          canvas::PathFactory* factory,
                                          SrSVGRenderContext* context) const;

  bool OnPrepareToRender(canvas::SrCanvas* canvas,
                         SrSVGRenderContext& context) const override;
  virtual void ClearAnimatedAttribute(const std::string& name);

  // Resolve missing lengths whose starting value depends on the consuming
  // viewport, text run or filter input. Never persist a consumer's result.
  float SampleLength(const std::string& name, float initial,
                     const SrSVGRenderContext& context,
                     SrSVGLengthType axis) const;

 private:
  struct DeferredLength {
    double seconds;
  };
  using AnimatedAttribute = std::variant<std::string, MarkerReferences,
                                         DeferredLength, std::monostate>;
  bool NeedsLengthContext(const std::string& name) const;
  bool ParseStrokeDashArray(const char* value);
  void ParseTransformOrigin(const char* value);
  void ParseTransformBox(const char* value);
  static std::string CssColorValue(uint32_t argb);
  const std::string* PresentationValue(const std::string& name) const;
  std::string AnimationBaseValue(
      const std::string& name, const IDMapper* ids,
      std::optional<uint32_t> default_color,
      const parser::SrSVGTraversalState* instance) const;
  enum class SamplePhase { kPath, kProperties, kPattern, kInstance };
  void ApplyAnimationTracks(
      double seconds, const IDMapper* id_mapper, SamplePhase phase,
      std::optional<uint32_t> default_color = std::nullopt,
      const parser::SrSVGTraversalState* instance = nullptr,
      const SrSVGRenderContext* lengths = nullptr);
  void ApplyMarkerAnimation(const SrSVGAnimation& animation,
                            std::string_view attribute, double seconds,
                            const IDMapper* id_mapper);

 public:
  static const float s_stroke_miter_limit;
  SrSVGPaint* fill_{nullptr};
  SrSVGPaint* stroke_{nullptr};
  SrSVGPaint* clip_path_{nullptr};
  SrSVGPaint* mask_{nullptr};
  SrSVGPaint* filter_{nullptr};
  // Unset means inherit; an empty string explicitly disables the marker.
  MarkerReferences markers_;
  MarkerReferences inherit_markers_;
  std::optional<float> opacity_;
  std::optional<float> fill_opacity_;
  std::optional<float> stroke_opacity_;
  std::optional<bool> preserve_xml_space_;
  std::optional<SrSVGLength>
      stroke_width_;  //{.value = 1.0f, .unit = SR_SVG_UNITS_PX}

  std::optional<SrSVGStrokeJoin> stroke_join_;
  std::optional<SrSVGStrokeCap> stroke_cap_;
  std::optional<float> stroke_miter_limit_;
  std::optional<SrSVGLength> stroke_dash_offset_;
  bool has_stroke_dash_array_{false};
  std::vector<float> stroke_dash_array_;
  const StrokeStyle* inherited_stroke_{nullptr};

  SrSVGVectorEffect vector_effect_{SR_SVG_VECTOR_EFFECT_NONE};
  bool has_transform_origin_{false};
  SrSVGLength transform_origin_x_length_{0.f, SR_SVG_UNITS_NUMBER};
  SrSVGLength transform_origin_y_length_{0.f, SR_SVG_UNITS_NUMBER};
  float transform_origin_x_{0.f};
  float transform_origin_y_{0.f};
  SrSVGTransformBox transform_box_{SrSVGTransformBox::kViewBox};

  std::optional<bool> visible_;
  std::optional<bool> inherit_visible_;
  bool display_none_{false};
  bool scoped_paints_{false};

  // Resolve authored inheritance from the live parent during rendering.
  const SrSVGNode* InheritanceParent() const {
    return authored_parent_ && authored_parent_->IsSVGNode()
               ? static_cast<const SrSVGNode*>(authored_parent_)
               : nullptr;
  }
  SrSVGPaint* ResolvePaint(SrSVGPaint* SrSVGNode::*local,
                           SrSVGPaint* SrSVGNode::*inherited) const;

  //inherit
  SrSVGPaint* inherit_fill_paint_{nullptr};
  SrSVGPaint* inherit_stroke_paint_{nullptr};
  SrSVGPaint* inherit_clip_path_{nullptr};
  SrSVGPaint* inherit_mask_{nullptr};
  std::optional<float> inherit_fill_opacity_;
  std::optional<float> inherit_stroke_opacity_;
  std::optional<SrSVGLength> inherit_stroke_width_;
  float transform_[6]{1.f, 0.f, 0.f, 1.f, 0.f, 0.f};

 private:
  std::unordered_map<std::string, std::string> base_attributes_;
  std::unordered_map<std::string, AnimatedAttribute> animated_attributes_;
  std::vector<SrSVGAnimation*> animations_;
};

}  // namespace element
}  // namespace serval::svg

#endif  // SVG_INCLUDE_ELEMENT_SRSVGNODE_H_
