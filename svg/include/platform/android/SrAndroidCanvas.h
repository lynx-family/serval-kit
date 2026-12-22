// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_PLATFORM_ANDROID_SRANDROIDCANVAS_H_
#define SVG_INCLUDE_PLATFORM_ANDROID_SRANDROIDCANVAS_H_

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include "canvas/SrCanvas.h"
#include "canvas/SrCanvasTransformStack.h"
#include "element/SrSVGPatternResolver.h"
#include "platform/android/SrAndroidPathFactory.h"
#include "platform/android/SrJNIUtils.h"
#include "platform/android/SrScopedJavaRef.h"

namespace serval {
namespace svg {
namespace android {

class SrAndroidCanvas : public canvas::SrCanvas {
 public:
  SrAndroidCanvas(JNIEnv* jni_env, jobject j_engine, jobject j_render)
      : SrCanvas(),
        jni_env_(jni_env),
        j_engine_(j_engine),
        j_render_(j_render) {
    path_factory_ = std::make_unique<SrAndroidPathFactory>();
    path_factory_->SetJNIEnv(jni_env);
    path_factory_->SetJEngine(j_engine);
    path_factory_->SetJRender(j_render);
  };
  ~SrAndroidCanvas() override = default;

  void SetRenderContext(const SrSVGRenderContext* context) override {
    current_render_context_ = context;
  }
  void SetViewBox(float x, float y, float width, float height) override;
  void Save() override;
  void Restore() override;
  void Translate(float x, float y) override;
  void Transform(const float (&form)[6]) override;
  bool GetTransform(float (&form)[6]) const override;
  void DrawRect(const char* id, float x, float y, float rx, float ry,
                float width, float height,
                const SrSVGRenderState& render_state) override;
  void DrawLine(const char* id, float start_x, float start_y, float end_x,
                float end_y, const SrSVGRenderState& render_state) override;
  void DrawCircle(const char* id, float cx, float cy, float r,
                  const SrSVGRenderState& render_state) override;
  void DrawEllipse(const char* id, float center_x, float center_y,
                   float radius_x, float radius_y,
                   const SrSVGRenderState& render_state) override;
  void DrawPolygon(const char* id, float points[], uint32_t n_points,
                   const SrSVGRenderState& render_state) override;
  void DrawPolyline(const char* id, float points[], uint32_t n_points,
                    const SrSVGRenderState& render_state) override;
  void DrawPath(const char* id, uint8_t ops[], uint32_t n_ops, float args[],
                uint32_t n_args, const SrSVGRenderState& render_state) override;

  void UpdateLinearGradient(const char* id, const float (&form)[6],
                            const GradientSpread spread, float x1, float x2,
                            float y1, float y2, const std::vector<SrStop>&,
                            SrSVGObjectBoundingBoxUnitType box_type) override;
  void UpdateRadialGradient(
      const char* id, const float (&form)[6], const GradientSpread spread,
      float cx, float cy, float fr, float fx, float fy,
      const std::vector<SrStop>&,
      SrSVGObjectBoundingBoxUnitType bounding_box_type) override;
  void DrawUse(const char* href, float x, float y, float width,
               float height) override;

  void DrawImage(const char* url, float x, float y, float width, float height,
                 const SrSVGPreserveAspectRatio& preserve_aspect_radio,
                 float opacity = 1.f) override;
  void ClipPath(canvas::Path* path, SrSVGFillRule clip_rule) override;
  void ClipUnion(canvas::Path* path) override;
  void ClipRect(float left, float top, float right, float bottom);
  bool SupportsFilters() const override { return true; }
  bool SupportsFilterModel(const canvas::SrFilterModel& filter) const override;
  void SaveLayer(const SrSVGBox* bounds = nullptr) override;
  void RestoreLayer() override;
  void BeginOpacityLayer(const SrSVGBox* bounds, float opacity) override;
  void EndOpacityLayer() override;
  void BeginFilterLayer(const SrSVGBox* bounds,
                        const canvas::SrFilterModel& filter) override;
  void EndFilterLayer() override;
  void BeginMaskLayer(const SrSVGBox* bounds, bool is_luminance) override;
  void BeginMaskContentLayer() override;
  void EndMaskContentLayer() override;
  void EndMaskLayer() override;
  bool TryBeginFilterLayer(const SrSVGBox* bounds,
                           const canvas::SrFilterModel& filter) override;
  bool TryBeginMaskLayer(const SrSVGBox* bounds, bool is_luminance) override;
  bool TryBeginMaskContentLayer() override;
  bool TryBeginOpacityLayer(const SrSVGBox* bounds, float opacity) override;
  canvas::PathFactory* PathFactory() override { return path_factory_.get(); }

 private:
  JavaLocalRef<jobject> MakeFillPaint(JavaLocalRef<jobject>& path_ref,
                                      const SrSVGRenderState& render_state);
  JavaLocalRef<jobject> MakeStrokePaint(JavaLocalRef<jobject>& path_ref,
                                        const SrSVGRenderState& render_state);
  JavaLocalRef<jobject> MakeStopModel(const SrStop& stop);
  void Draw(JavaLocalRef<jobject>& path_ref,
            const SrSVGRenderState& render_state);
  void RenderPatternFill(JavaLocalRef<jobject>& path_ref,
                         const SrSVGRenderState& render_state, const char* iri);
  void RenderPatternStroke(JavaLocalRef<jobject>& path_ref,
                           const SrSVGRenderState& render_state,
                           const char* iri);
  void RenderPatternTiles(JavaLocalRef<jobject>& clip_path_ref,
                          const element::ResolvedPattern& resolved_pattern,
                          const SrSVGBox& target_bounds);
  bool CalculatePathBounds(JavaLocalRef<jobject>& path_ref, SrSVGBox* bounds);

 public:
  std::unique_ptr<SrAndroidPathFactory> path_factory_;
  inline static CachedMethodId g_SVGRenderEngine_makeFillPaintModel_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makeStrokePaintModel_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makeStopModel_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_op_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makeMutablePath_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makeRectPath_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makeCirclePath_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makeLinePath_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makeEllipsePath_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makePolygonPath_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makePolyLinePath_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makePath_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makeStrokePath_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makeTransformedStrokePath_{
      nullptr};
  inline static CachedMethodId g_SVGRenderEngine_setFillType_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makeLinearGradient_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makeRadialGradient_{nullptr};
  inline static CachedMethodId g_SVGRender_setViewBox_{nullptr};
  inline static CachedMethodId g_SVGRender_save_{nullptr};
  inline static CachedMethodId g_SVGRender_restore_{nullptr};
  inline static CachedMethodId g_SVGRender_translate_{nullptr};
  inline static CachedMethodId g_SVGRender_transform_{nullptr};
  inline static CachedMethodId g_SVGRender_draw_{nullptr};
  inline static CachedMethodId g_SVGRender_draw_image_{nullptr};
  inline static CachedMethodId g_SVGRender_clipPath_{nullptr};
  inline static CachedMethodId g_SVGRender_clipUnion_{nullptr};
  inline static CachedMethodId g_SVGRender_clipRect_{nullptr};
  inline static CachedMethodId g_SVGRender_saveLayer_{nullptr};
  inline static CachedMethodId g_SVGRender_restoreLayer_{nullptr};
  inline static CachedMethodId g_SVGRender_beginOpacityLayer_{nullptr};
  inline static CachedMethodId g_SVGRender_beginFilterLayer_{nullptr};
  inline static CachedMethodId g_SVGRender_endFilterLayer_{nullptr};
  inline static CachedMethodId g_SVGRender_beginMaskLayer_{nullptr};
  inline static CachedMethodId g_SVGRender_beginMaskContentLayer_{nullptr};
  inline static CachedMethodId g_SVGRender_endMaskContentLayer_{nullptr};
  inline static CachedMethodId g_SVGRender_endMaskLayer_{nullptr};
  inline static CachedMethodId g_SVGRender_calculatePathBoundsArray_{nullptr};
  inline static CachedMethodId g_SVGRender_applyTransform_{nullptr};
  inline static CachedMethodId g_SVGRenderEngine_makeSpanStringBuilder_{
      nullptr};
  inline static CachedMethodId g_SVGRenderEngine_appendSpan_{nullptr};
  inline static CachedMethodId g_SVGRender_drawText_{nullptr};

 private:
  jobject j_engine_;
  jobject j_render_;
  JNIEnv* jni_env_;
  size_t filter_fallback_depth_{0};
  size_t mask_fallback_depth_{0};
  size_t opacity_fallback_depth_{0};
  const SrSVGRenderContext* current_render_context_{nullptr};
  std::unordered_set<std::string> active_pattern_ids_;
  std::array<float, 6> current_transform_{1.f, 0.f, 0.f, 1.f, 0.f, 0.f};
  canvas::SrCanvasTransformStack transform_stack_;

 public:
  JNIEnv* GetJNIEnv() const { return jni_env_; }
  jobject GetJEngine() const { return j_engine_; }
  jobject GetJRender() const { return j_render_; }
};

}  // namespace android
}  // namespace svg
}  // namespace serval

#endif  // SVG_INCLUDE_PLATFORM_ANDROID_SRANDROIDCANVAS_H_
