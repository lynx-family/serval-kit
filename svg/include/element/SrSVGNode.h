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
#include <utility>
#include <variant>
#include <vector>

#include "SrSVGTypes.h"
#include "canvas/SrCanvas.h"

struct SrSVGParseError;

namespace serval::svg {

namespace parser {
class SrSVGDOM;
struct SrSVGXmlAttributes;
struct SrSVGTraversalState;
}  // namespace parser

namespace canvas {
class SrCanvas;
}  // namespace canvas

namespace element {

class SrSVGAnimation;
struct SrSVGAnimationContext;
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
  friend class parser::SrSVGDOM;
  friend struct parser::SrSVGXmlAttributes;
  friend class SrSVGContainer;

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
  // The default maps geometry into the parent's user space. Pass false for
  // local bounds once this element's coordinate system is already in effect.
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
  virtual bool HasChildren() const { return false; }
  virtual void OnRender(canvas::SrCanvas* canvas, SrSVGRenderContext& context) {
  }
  virtual bool OnPrepareToRender(canvas::SrCanvas* canvas,
                                 SrSVGRenderContext& context) const {
    return true;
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
  static bool ParseNumberAttribute(const char* value, float* out,
                                   bool allow_percent = false);
  static bool ParseCoordinateUnits(const char* value,
                                   SrSVGObjectBoundingBoxUnitType& units);
  static bool ParseFillRule(const char* value, SrSVGFillRule& out);
  static uint32_t DefinitionColor(const SrSVGNodeBase* node, uint32_t fallback);
  static const char* InitialValue(SrSVGTag tag, std::string_view name);
  static bool IsValidPaintDeclaration(std::string_view name, const char* value);
  void ParseStyle(const char* str);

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
  using PaintContent = void (*)(SrSVGNodeBase&, canvas::SrCanvas*,
                                SrSVGRenderContext&, void*);
  void RenderWithContent(canvas::SrCanvas* canvas, SrSVGRenderContext& context,
                         PaintContent paint, void* data);
  // Only the parser and DOM commit base values. Samples and restoration
  // use the typed setter without replacing a declaration.
  enum class AttributeSource { kXml, kInlineStyle, kDynamic };
  bool SetBaseAttribute(const char* name, const char* value,
                        AttributeSource source);
  SrSVGTag tag_;
};

// Composition supported by a presentation attribute. Motion and typed
// transform animations supply their own vector operations.
enum class AnimationValueType {
  kDiscrete,
  kScalar,
  kFraction,
  kColor,
  kFilterParameters,
  kNumberList,
  kPath
};

enum class SrSVGTransformBox {
  kViewBox,
  kFillBox,
  kStrokeBox,
};

class SrSVGNode : public SrSVGNodeBase {
  friend class parser::SrSVGDOM;
  friend class SrSVGAnimation;
  friend class SrSVGStop;
  friend class SrSVGNodeBase;
  using MarkerReferences = std::array<std::optional<std::string>, 3>;

  // A sample keeps the parsed base of the first write, even when multiple
  // tracks compose on one field. Resource snapshots own the displaced data.
  template <typename T>
  struct SavedField {
    T* field;
    T base;
    void Swap() { std::swap(*field, base); }
  };
  template <typename T, void (*Release)(T*)>
  struct SavedResource {
    T** field;
    std::unique_ptr<T, decltype(Release)> base;
    explicit SavedResource(T*& slot)
        : field(&slot), base(std::exchange(slot, nullptr), Release) {}
    void Swap() { base.reset(std::exchange(*field, base.release())); }
  };
  struct SavedTransform {
    float* field;
    std::array<float, 6> base;
    void Swap();
  };
  struct SavedDashes {
    SrSVGNode* node;
    bool present;
    std::vector<float> base;
    void Swap();
  };
  // Keep the sampled text and the original field to restore after rendering.
  struct AnimatedAttributeState {
    std::string text;
    std::variant<std::monostate, SavedField<SrSVGLength>,
                 SavedField<std::optional<SrSVGLength>>,
                 SavedField<std::optional<SrSVGColor>>,
                 SavedField<std::optional<float>>,
                 SavedField<std::optional<bool>>,
                 SavedField<std::optional<SrSVGFillRule>>,
                 SavedField<std::optional<std::vector<std::string>>>,
                 SavedField<std::optional<SrSVGStrokeCap>>,
                 SavedField<std::optional<SrSVGStrokeJoin>>,
                 SavedField<SrSVGTransformBox>, SavedTransform, SavedDashes,
                 SavedResource<SrSVGPaint, release_serval_paint>,
                 SavedResource<SrPathData, release_serval_path>>
        original;
    bool Swap();
  };

  using AnimatedAttribute =
      std::variant<AnimatedAttributeState, MarkerReferences, std::monostate>;
  // Only animated targets need this storage. Motion is supplemental to
  // the element transform and never changes its underlying value.
  struct AnimationFrameState {
    std::unordered_map<std::string, AnimatedAttribute> attributes;
    std::optional<std::array<float, 6>> motion;
  };

  // Resource references can change the percentage basis without changing
  // the definition's inheritance parent.
  class ScopedInstanceResampling {
   public:
    ScopedInstanceResampling(SrSVGNode& node,
                             const SrSVGRenderContext& context);
    ~ScopedInstanceResampling();
    ScopedInstanceResampling(const ScopedInstanceResampling&) = delete;
    ScopedInstanceResampling& operator=(const ScopedInstanceResampling&) =
        delete;

   private:
    struct SavedSample {
      std::string name;
      std::optional<AnimatedAttributeState> value;
    };
    SrSVGNode& node_;
    std::vector<SavedSample> samples_;
  };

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
  class ScopedRenderInheritance {
   public:
    ScopedRenderInheritance(SrSVGNode& node, const SrSVGNode& parent,
                            const SrSVGRenderContext& context);
    ~ScopedRenderInheritance();
    ScopedRenderInheritance(const ScopedRenderInheritance&) = delete;
    ScopedRenderInheritance& operator=(const ScopedRenderInheritance&) = delete;

   private:
    friend class SrSVGNode;
    struct InheritedState {
      SrSVGPaint* fill_paint;
      SrSVGPaint* stroke_paint;
      std::optional<SrSVGLength> stroke_width;
      std::optional<float> fill_opacity;
      std::optional<float> stroke_opacity;
      std::optional<SrSVGColor> color;
      MarkerReferences markers;
      const ScopedRenderInheritance* scope;
    };
    SrSVGNode& node_;
    const StrokeStyle parent_stroke_;
    // Also capture the parent's scope: a reference can re-enter an active
    // document node, so following just its current scope could form a cycle.
    const SrSVGNode& parent_;
    const ScopedRenderInheritance* parent_scope_;
    const SrSVGPaint* parent_clip_;
    const SrSVGPaint* parent_mask_;
    InheritedState state_;
    ScopedInstanceResampling resampling_;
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

  // Resolve user-space percentages before applying a reference's transform.
  SrSVGRenderContext DefinitionContext(const SrSVGRenderContext& context) const;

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
  SrSVGFillRule clip_rule() const;
  // Clip queries carry the rule through the instance tree alongside the geometry.
  virtual std::unique_ptr<canvas::Path> AsClipPath(canvas::PathFactory* factory,
                                                   SrSVGRenderContext* context,
                                                   SrSVGFillRule rule) const;

 protected:
  explicit SrSVGNode(SrSVGTag tag) : SrSVGNodeBase(tag) {}
  SrSVGFillRule InheritClipRule(SrSVGFillRule inherited) const {
    return clip_rule_.value_or(inherited);
  }

  // Called only for persistent node fields. During XML loading or ordinary
  // DOM edits there is no active sample and no extra storage is allocated.
  template <typename T>
  void SaveField(T& field) {
    if (sampling_)
      sampling_->original = SavedField<T>{&field, field};
  }
  template <typename Length>
  bool ParseLengthAttribute(const char* value, Length& out,
                            LengthRange range = LengthRange::kAny) {
    SrSVGLength parsed;
    if (!SrSVGNodeBase::ParseLengthAttribute(value, parsed, range))
      return false;
    SaveField(out);
    out = parsed;
    return true;
  }
  void SavePath(SrPathData*& path);
  StrokeStyle ResolveStrokeStyle() const;
  void ApplyFontProperties(float& weight, bool& italic,
                           std::vector<std::string>& families) const;
  void InheritFontProperties(float& weight, bool& italic,
                             std::vector<std::string>& families) const {
    InheritFontProperties(render_inheritance_, weight, italic, families);
  }
  void InheritFontProperties(const ScopedRenderInheritance* scope,
                             float& weight, bool& italic,
                             std::vector<std::string>& families) const;
  std::optional<float> font_weight_;
  std::optional<bool> font_italic_;
  std::optional<std::vector<std::string>> font_families_;
  static SrSVGNode* ResolvePaintServer(const SrSVGPaint* paint,
                                       const SrSVGRenderContext& context);
  SrSVGPaint PaintFallback(const char* name,
                           const SrSVGRenderContext& context) const;
  std::unique_ptr<canvas::Path> ChildPath(
      SrSVGNodeBase* child, canvas::PathFactory* factory,
      SrSVGRenderContext* context,
      std::optional<SrSVGFillRule> clip_rule = std::nullopt) const;

  void PreparePaintServers(canvas::SrCanvas* canvas,
                           SrSVGRenderContext& context) const;
  SrSVGLengthType LengthAxis(SrSVGLengthType axis,
                             const IDMapper* ids = nullptr) const;
  virtual bool ApplyTransform(canvas::SrCanvas* canvas,
                              SrSVGRenderContext& context) const;
  bool OnPrepareToRender(canvas::SrCanvas* canvas,
                         SrSVGRenderContext& context) const override;
  virtual void ClearAnimatedAttribute(const std::string& name);

 private:
  std::optional<SrSVGFillRule> clip_rule_;
  const ScopedRenderInheritance* render_inheritance_{nullptr};
  const SrSVGPaint* EffectPaint(SrSVGPaint* SrSVGNode::*field) const;
  void ApplyClip(canvas::SrCanvas* canvas, SrSVGRenderContext& context) const;
  AnimatedAttributeState* sampling_{nullptr};
  static bool ParseOpacityAttribute(const char* value,
                                    std::optional<float>& out);
  struct AttributeRule;
  static AttributeRule AttributeRuleFor(std::optional<SrSVGTag> tag,
                                        std::string_view name);
  static bool IsInstanceProperty(SrSVGTag tag, std::string_view name);
  static bool IsKnownAnimationAttribute(
      std::string_view name, std::optional<SrSVGTag> target = std::nullopt);
  static AnimationValueType AnimationTypeFor(std::string_view name);
  static bool ValidAnimationValue(const std::string& name, const char* value,
                                  bool delta, SrSVGParseError* error = nullptr);
  bool ParseStrokeDashArray(const char* value);
  void ParseTransformOrigin(const char* value);
  bool ParseTransformBox(const char* value);
  static std::string CssColorValue(uint32_t argb);
  const std::string* PresentationValue(const std::string& name) const;
  std::string AnimationBaseValue(const std::string& name, const IDMapper* ids,
                                 std::optional<uint32_t> default_color,
                                 const parser::SrSVGTraversalState* instance,
                                 bool inherited = false) const;
  bool UsesBoundingBoxUnits(const IDMapper* ids) const;
  enum class SamplePhase { kPath, kProperties, kPattern, kInstance };
  void ApplyAnimationTracks(
      double seconds, const IDMapper* id_mapper, SamplePhase phase,
      std::optional<uint32_t> default_color = std::nullopt,
      const SrSVGRenderContext* context = nullptr);
  bool ApplyAnimatedValue(const std::string& name, std::string value,
                          const SrPathData* path = nullptr);
  void ApplyMarkerAnimation(const SrSVGAnimation& animation,
                            std::string_view attribute, double seconds,
                            const IDMapper* id_mapper,
                            const SrSVGAnimationContext& sample);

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

  SrSVGVectorEffect vector_effect_{SR_SVG_VECTOR_EFFECT_NONE};
  bool has_transform_origin_{false};
  SrSVGLength transform_origin_x_length_{0.f, SR_SVG_UNITS_NUMBER};
  SrSVGLength transform_origin_y_length_{0.f, SR_SVG_UNITS_NUMBER};
  float transform_origin_x_{0.f};
  float transform_origin_y_{0.f};
  SrSVGTransformBox transform_box_{SrSVGTransformBox::kViewBox};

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
  std::optional<float> inherit_fill_opacity_;
  std::optional<float> inherit_stroke_opacity_;
  std::optional<SrSVGLength> inherit_stroke_width_;
  float transform_[6]{1.f, 0.f, 0.f, 1.f, 0.f, 0.f};

 private:
  std::unordered_map<std::string, std::string> base_attributes_;
  std::unique_ptr<AnimationFrameState> animation_frame_;
  std::vector<SrSVGAnimation*> animations_;
};

}  // namespace element
}  // namespace serval::svg

#endif  // SVG_INCLUDE_ELEMENT_SRSVGNODE_H_
