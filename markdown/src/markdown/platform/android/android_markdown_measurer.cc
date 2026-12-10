// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/platform/android/android_markdown_measurer.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>

#include "markdown/element/markdown_context.h"
#include "markdown/platform/android/android_serval_markdown_view.h"
#include "markdown/platform/android/internal/scoped_java_ref.h"
#include "markdown/platform/android/markdown_platform_android.h"
#include "markdown/platform/android/markdown_run_delegate.h"
#include "markdown/utils/markdown_screen_metrics.h"
#include "markdown/utils/markdown_string_utils.h"
#include "markdown/view/markdown_view.h"

namespace serval::markdown {
namespace {

android::ScopedLocalJavaRef<jstring> NewStringFromUtf8(JNIEnv* env,
                                                       const char* value) {
  const auto utf16 = U8StringToU16(value);
  return {env, env->NewString(reinterpret_cast<const jchar*>(utf16.data()),
                              static_cast<jsize>(utf16.size()))};
}

template <size_t N, typename... Args>
bool QueryPlaceholder(jobject measurer, jmethodID method, const char* id,
                      jfloat (&values)[N], Args... args) {
  auto* env = MarkdownClassCache::GetEnv();
  if (!env)
    return false;
  android::ScopedLocalJavaRef<jobject> owner(env, env->NewLocalRef(measurer));
  if (!owner.Get())
    return false;
  auto key = NewStringFromUtf8(env, id);
  android::ScopedLocalJavaRef<jfloatArray> metrics(env, env->NewFloatArray(N));
  env->SetFloatArrayRegion(metrics.Get(), 0, N, values);
  bool lazyable = env->CallBooleanMethod(owner.Get(), method, key.Get(),
                                         args..., metrics.Get());
  if (lazyable)
    env->GetFloatArrayRegion(metrics.Get(), 0, N, values);
  return lazyable;
}

class AndroidFormulaRunDelegate final : public MarkdownRunDelegate {
 public:
  AndroidFormulaRunDelegate(JNIEnv* env, jobject measurer, jmethodID release,
                            int id, float advance, float ascent, float descent)
      : MarkdownRunDelegate(id, advance, descent - ascent),
        measurer_(env, measurer),
        release_(release),
        baseline_(-ascent) {}

  ~AndroidFormulaRunDelegate() override {
    auto* env = MarkdownClassCache::GetEnv();
    if (env != nullptr) {
      android::ScopedLocalJavaRef<jobject> owner(
          env, env->NewLocalRef(measurer_.Get()));
      if (owner.Get()) {
        env->CallVoidMethod(owner.Get(), release_, GetID());
      }
    }
  }

 protected:
  MeasureResult OnMeasure(MeasureSpec spec) override {
    auto result = MarkdownRunDelegate::OnMeasure(spec);
    result.baseline_ = baseline_;
    return result;
  }

 private:
  android::ScopedWeakGlobalJavaRef<jobject> measurer_;
  jmethodID release_;
  float baseline_;
};

int32_t ConvertToAndroidFontWeight(MarkdownFontWeight weight) {
  switch (weight) {
    case MarkdownFontWeight::kBold:
      return 700;
    case MarkdownFontWeight::k100:
      return 100;
    case MarkdownFontWeight::k200:
      return 200;
    case MarkdownFontWeight::k300:
      return 300;
    case MarkdownFontWeight::k400:
      return 400;
    case MarkdownFontWeight::k500:
      return 500;
    case MarkdownFontWeight::k600:
      return 600;
    case MarkdownFontWeight::k700:
      return 700;
    case MarkdownFontWeight::k800:
      return 800;
    case MarkdownFontWeight::k900:
      return 900;
    case MarkdownFontWeight::kNormal:
    default:
      return 400;
  }
}

}  // namespace

AndroidMarkdownMeasurer::Methods AndroidMarkdownMeasurer::methods_{};

void AndroidMarkdownMeasurer::Initialize(JNIEnv* env) {
  auto clazz = env->FindClass("com/lynx/markdown/MarkdownMeasurer");
  methods_.measure_image_ =
      env->GetMethodID(clazz, "measureImage", "(Ljava/lang/String;FFFF[F)Z");
  methods_.measure_inline_view_ = env->GetMethodID(
      clazz, "measureInlineView", "(Ljava/lang/String;IIII[F)Z");
  methods_.measure_formula_ =
      env->GetMethodID(clazz, "measureFormula", "(Ljava/lang/String;FFZ[F)Z");
  methods_.load_image_ =
      env->GetMethodID(clazz, "loadImage", "(Ljava/lang/String;)I");
  methods_.get_image_size_ = env->GetMethodID(clazz, "getImageSize", "(I)J");
  methods_.load_formula_ =
      env->GetMethodID(clazz, "loadFormula", "(Ljava/lang/String;FIFZ[F)I");
  methods_.release_formula_ = env->GetMethodID(clazz, "releaseFormula", "(I)V");
  methods_.load_inline_view_ = env->GetMethodID(
      clazz, "loadInlineView",
      "(Ljava/lang/String;)Lcom/lynx/markdown/IMarkdownViewHandle;");
  methods_.load_font_ =
      env->GetMethodID(clazz, "loadFont", "(Ljava/lang/String;II)J");
  methods_.on_parse_end_ = env->GetMethodID(clazz, "onParseEnd", "()V");
  methods_.on_text_overflow_ =
      env->GetMethodID(clazz, "onTextOverflow", "(I)V");
  methods_.on_draw_start_ = env->GetMethodID(clazz, "onDrawStart", "()V");
  methods_.on_draw_end_ = env->GetMethodID(clazz, "onDrawEnd", "()V");
  methods_.on_animation_step_ =
      env->GetMethodID(clazz, "onAnimationStep", "(II)V");
  methods_.on_link_clicked_ = env->GetMethodID(
      clazz, "onLinkClicked", "(Ljava/lang/String;Ljava/lang/String;)V");
  methods_.on_image_clicked_ =
      env->GetMethodID(clazz, "onImageClicked", "(Ljava/lang/String;)V");
  methods_.on_text_clicked_ = env->GetMethodID(clazz, "onTextClicked", "([B)V");
  methods_.on_selection_changed_ =
      env->GetMethodID(clazz, "onSelectionChanged", "(IIII)V");
  methods_.on_link_appear_ = env->GetMethodID(
      clazz, "onLinkAppear", "(Ljava/lang/String;Ljava/lang/String;)V");
  methods_.on_link_disappear_ = env->GetMethodID(
      clazz, "onLinkDisappear", "(Ljava/lang/String;Ljava/lang/String;)V");
  methods_.on_image_appear_ =
      env->GetMethodID(clazz, "onImageAppear", "(Ljava/lang/String;)V");
  methods_.on_image_disappear_ =
      env->GetMethodID(clazz, "onImageDisappear", "(Ljava/lang/String;)V");
  methods_.request_measure_ = env->GetMethodID(clazz, "requestMeasure", "()V");
  env->DeleteLocalRef(clazz);
}

AndroidMarkdownMeasurer::AndroidMarkdownMeasurer(JNIEnv* env, jobject measurer)
    : measurer_ref_(env, measurer) {
  view_ = std::make_shared<MarkdownView>(
      nullptr, this,
      std::make_shared<MarkdownContext>(CreateAndroidMarkdownPlatform()));
  auto* markdown_view = GetMarkdownView();
  markdown_view->SetSelectionHandleSize(MarkdownScreenMetrics::DPToPx(15));
  markdown_view->SetSelectionHandleTouchMargin(
      MarkdownScreenMetrics::DPToPx(20));
  markdown_view->SetResourceLoader(this);
  markdown_view->SetEventListener(this);
}

AndroidMarkdownMeasurer::~AndroidMarkdownMeasurer() {
  auto* markdown_view = GetMarkdownView();
  markdown_view->SetExposureListener(nullptr);
  markdown_view->SetEventListener(nullptr);
  markdown_view->SetResourceLoader(nullptr);
}

void AndroidMarkdownMeasurer::SetExposureListenerEnabled(bool enabled) {
  GetMarkdownView()->SetExposureListener(enabled ? this : nullptr);
}

void AndroidMarkdownMeasurer::BindView(AndroidServalMarkdownView* view) {
  if (view == nullptr || view_->IsBoundToView()) {
    return;
  }
  view->AttachDrawable(view_);
  view_->SetView(view);
}

void AndroidMarkdownMeasurer::RequestMeasure() {
  auto* env = MarkdownClassCache::GetEnv();
  const auto measurer = measurer_ref_.Get();
  if (env == nullptr || measurer == nullptr) {
    return;
  }
  env->CallVoidMethod(measurer, methods_.request_measure_);
}

ImagePlaceholderSpec AndroidMarkdownMeasurer::MeasureImage(const char* src,
                                                           float desire_width,
                                                           float desire_height,
                                                           float max_width,
                                                           float max_height) {
  jfloat metrics[] = {-1, -1};
  bool lazyable = QueryPlaceholder(measurer_ref_.Get(), methods_.measure_image_,
                                   src, metrics, desire_width, desire_height,
                                   max_width, max_height);
  return {{metrics[0], metrics[1]}, lazyable};
}

InlineViewPlaceholderSpec AndroidMarkdownMeasurer::MeasureInlineView(
    const char* id, float max_width, float max_height) {
  jfloat metrics[] = {-1, -1, 0, 2 /* VERTICAL_ALIGN_BASELINE */, 0};
  bool lazyable = QueryPlaceholder(
      measurer_ref_.Get(), methods_.measure_inline_view_, id, metrics,
      static_cast<jint>(max_width),
      static_cast<jint>(tttext::LayoutMode::kAtMost),
      static_cast<jint>(max_height),
      static_cast<jint>(max_height < 0 ? tttext::LayoutMode::kIndefinite
                                       : tttext::LayoutMode::kAtMost));
  return {
      {metrics[0], metrics[1], metrics[2]},
      AndroidMarkdownView::ConvertVerticalAlign(static_cast<jint>(metrics[3])),
      metrics[4],
      lazyable};
}

DrawablePlaceholderSpec AndroidMarkdownMeasurer::MeasureFormula(
    const char* formula, float font_size, float max_width, bool display_mode) {
  jfloat metrics[] = {-1, 0, 0};
  bool lazyable = QueryPlaceholder(
      measurer_ref_.Get(), methods_.measure_formula_, formula, metrics,
      font_size, max_width, static_cast<jboolean>(display_mode));
  return {{metrics[0], metrics[2] - metrics[1], -metrics[1]}, lazyable};
}

int AndroidMarkdownMeasurer::LoadImage(const char* source) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env == nullptr || measurer_ref_.Get() == nullptr || source == nullptr) {
    return 0;
  }
  auto jstr = android::NewJavaString(env, source);
  return env->CallIntMethod(measurer_ref_.Get(), methods_.load_image_,
                            jstr.Get());
}

SizeF AndroidMarkdownMeasurer::GetImageSize(int32_t id) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env == nullptr || measurer_ref_.Get() == nullptr || id <= 0) {
    return {};
  }
  const auto packed = env->CallLongMethod(
      measurer_ref_.Get(), methods_.get_image_size_, static_cast<jint>(id));
  return {
      .width_ = static_cast<float>(
          std::max(0, MarkdownJNIUtils::GetIntPackFirst(packed))),
      .height_ = static_cast<float>(
          std::max(0, MarkdownJNIUtils::GetIntPackSecond(packed))),
  };
}

std::shared_ptr<AndroidMarkdownView> AndroidMarkdownMeasurer::LoadInlineView(
    const char* id) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env == nullptr || measurer_ref_.Get() == nullptr || id == nullptr) {
    return nullptr;
  }
  auto jstr = android::NewJavaString(env, id);
  auto object = env->CallObjectMethod(measurer_ref_.Get(),
                                      methods_.load_inline_view_, jstr.Get());
  if (object == nullptr) {
    return nullptr;
  }
  auto result = std::make_shared<AndroidMarkdownView>(env, object);
  env->DeleteLocalRef(object);
  return result;
}

int64_t AndroidMarkdownMeasurer::LoadFont(const char* family, int32_t weight,
                                          int32_t style) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env == nullptr || measurer_ref_.Get() == nullptr || family == nullptr) {
    return 0;
  }
  auto jstr = android::NewJavaString(env, family);
  return env->CallLongMethod(measurer_ref_.Get(), methods_.load_font_,
                             jstr.Get(), static_cast<jint>(weight),
                             static_cast<jint>(style));
}

std::shared_ptr<MarkdownDrawable> AndroidMarkdownMeasurer::LoadImage(
    const char* src, float desire_width, float desire_height, float max_width,
    float max_height, float border_radius) {
  const int id = LoadImage(src);
  if (id == 0) {
    return nullptr;
  }
  const auto size = GetImageSize(id);
  return std::make_shared<MarkdownRunDelegate>(
      id, size.width_, size.height_, desire_width, desire_height, max_width,
      max_height, border_radius);
}

std::shared_ptr<MarkdownDrawable> AndroidMarkdownMeasurer::LoadInlineView(
    const char* id_selector, float max_width, float max_height) {
  return std::static_pointer_cast<MarkdownDrawable>(
      LoadInlineView(id_selector));
}

std::shared_ptr<MarkdownDrawable> AndroidMarkdownMeasurer::LoadFormula(
    const char* formula, float font_size, uint32_t color, float max_width,
    bool display_mode) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env == nullptr)
    return nullptr;
  android::ScopedLocalJavaRef<jobject> owner(
      env, env->NewLocalRef(measurer_ref_.Get()));
  if (!owner.Get())
    return nullptr;
  auto text = NewStringFromUtf8(env, formula);
  android::ScopedLocalJavaRef<jfloatArray> metrics(env, env->NewFloatArray(3));
  const auto id =
      env->CallIntMethod(owner.Get(), methods_.load_formula_, text.Get(),
                         font_size, static_cast<jint>(color), max_width,
                         static_cast<jboolean>(display_mode), metrics.Get());
  if (id == 0)
    return nullptr;
  jfloat bounds[3];
  env->GetFloatArrayRegion(metrics.Get(), 0, 3, bounds);
  return std::make_shared<AndroidFormulaRunDelegate>(
      env, owner.Get(), methods_.release_formula_, id, bounds[0], bounds[1],
      bounds[2]);
}

void* AndroidMarkdownMeasurer::LoadFont(const char* family,
                                        MarkdownFontWeight weight) {
  const auto index = LoadFont(family, ConvertToAndroidFontWeight(weight), 0);
  return reinterpret_cast<void*>(static_cast<uintptr_t>(index));
}

MarkdownReplacementView AndroidMarkdownMeasurer::LoadReplacementView(
    void* ud, int32_t id, float max_width, float max_height) {
  return {};
}

void AndroidMarkdownMeasurer::OnParseEnd() {
  auto* env = MarkdownClassCache::GetEnv();
  if (env != nullptr && measurer_ref_.Get() != nullptr) {
    env->CallVoidMethod(measurer_ref_.Get(), methods_.on_parse_end_);
  }
}

void AndroidMarkdownMeasurer::OnTextOverflow(MarkdownTextOverflow overflow) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env != nullptr && measurer_ref_.Get() != nullptr) {
    env->CallVoidMethod(measurer_ref_.Get(), methods_.on_text_overflow_,
                        static_cast<jint>(overflow));
  }
}

void AndroidMarkdownMeasurer::OnDrawStart() {
  auto* env = MarkdownClassCache::GetEnv();
  if (env != nullptr && measurer_ref_.Get() != nullptr) {
    env->CallVoidMethod(measurer_ref_.Get(), methods_.on_draw_start_);
  }
}

void AndroidMarkdownMeasurer::OnDrawEnd() {
  auto* env = MarkdownClassCache::GetEnv();
  if (env != nullptr && measurer_ref_.Get() != nullptr) {
    env->CallVoidMethod(measurer_ref_.Get(), methods_.on_draw_end_);
  }
}

void AndroidMarkdownMeasurer::OnAnimationStep(int32_t animation_step,
                                              int32_t max_animation_step) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env != nullptr && measurer_ref_.Get() != nullptr) {
    env->CallVoidMethod(measurer_ref_.Get(), methods_.on_animation_step_,
                        static_cast<jint>(animation_step),
                        static_cast<jint>(max_animation_step));
  }
}

void AndroidMarkdownMeasurer::OnLinkClicked(const char* url,
                                            const char* content) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env == nullptr || measurer_ref_.Get() == nullptr) {
    return;
  }
  android::ScopedLocalJavaRef<jstring> j_url;
  android::ScopedLocalJavaRef<jstring> j_content;
  if (url != nullptr) {
    j_url = android::NewJavaString(env, url);
  }
  if (content != nullptr) {
    j_content = android::NewJavaString(env, content);
  }
  env->CallVoidMethod(measurer_ref_.Get(), methods_.on_link_clicked_,
                      j_url.Get(), j_content.Get());
}

void AndroidMarkdownMeasurer::OnImageClicked(const char* url) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env == nullptr || measurer_ref_.Get() == nullptr) {
    return;
  }
  android::ScopedLocalJavaRef<jstring> j_url;
  if (url != nullptr) {
    j_url = android::NewJavaString(env, url);
  }
  env->CallVoidMethod(measurer_ref_.Get(), methods_.on_image_clicked_,
                      j_url.Get());
}

void AndroidMarkdownMeasurer::OnTextClicked(const char* id) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env == nullptr || measurer_ref_.Get() == nullptr) {
    return;
  }
  const auto length = static_cast<jsize>(std::strlen(id));
  android::ScopedLocalJavaRef<jbyteArray> bytes(env, env->NewByteArray(length));
  env->SetByteArrayRegion(bytes.Get(), 0, length,
                          reinterpret_cast<const jbyte*>(id));
  env->CallVoidMethod(measurer_ref_.Get(), methods_.on_text_clicked_,
                      bytes.Get());
}

void AndroidMarkdownMeasurer::OnSelectionChanged(int32_t start_index,
                                                 int32_t end_index,
                                                 SelectionHandleType handle,
                                                 SelectionState state) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env != nullptr && measurer_ref_.Get() != nullptr) {
    env->CallVoidMethod(measurer_ref_.Get(), methods_.on_selection_changed_,
                        static_cast<jint>(start_index),
                        static_cast<jint>(end_index), static_cast<jint>(handle),
                        static_cast<jint>(state));
  }
}

void AndroidMarkdownMeasurer::OnLinkAppear(const char* url,
                                           const char* content) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env == nullptr || measurer_ref_.Get() == nullptr) {
    return;
  }
  android::ScopedLocalJavaRef<jstring> j_url;
  android::ScopedLocalJavaRef<jstring> j_content;
  if (url != nullptr) {
    j_url = android::NewJavaString(env, url);
  }
  if (content != nullptr) {
    j_content = android::NewJavaString(env, content);
  }
  env->CallVoidMethod(measurer_ref_.Get(), methods_.on_link_appear_,
                      j_url.Get(), j_content.Get());
}

void AndroidMarkdownMeasurer::OnLinkDisappear(const char* url,
                                              const char* content) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env == nullptr || measurer_ref_.Get() == nullptr) {
    return;
  }
  android::ScopedLocalJavaRef<jstring> j_url;
  android::ScopedLocalJavaRef<jstring> j_content;
  if (url != nullptr) {
    j_url = android::NewJavaString(env, url);
  }
  if (content != nullptr) {
    j_content = android::NewJavaString(env, content);
  }
  env->CallVoidMethod(measurer_ref_.Get(), methods_.on_link_disappear_,
                      j_url.Get(), j_content.Get());
}

void AndroidMarkdownMeasurer::OnImageAppear(const char* url) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env == nullptr || measurer_ref_.Get() == nullptr) {
    return;
  }
  android::ScopedLocalJavaRef<jstring> j_url;
  if (url != nullptr) {
    j_url = android::NewJavaString(env, url);
  }
  env->CallVoidMethod(measurer_ref_.Get(), methods_.on_image_appear_,
                      j_url.Get());
}

void AndroidMarkdownMeasurer::OnImageDisappear(const char* url) {
  auto* env = MarkdownClassCache::GetEnv();
  if (env == nullptr || measurer_ref_.Get() == nullptr) {
    return;
  }
  android::ScopedLocalJavaRef<jstring> j_url;
  if (url != nullptr) {
    j_url = android::NewJavaString(env, url);
  }
  env->CallVoidMethod(measurer_ref_.Get(), methods_.on_image_disappear_,
                      j_url.Get());
}

}  // namespace serval::markdown
