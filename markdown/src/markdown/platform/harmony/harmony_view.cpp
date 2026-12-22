// Copyright 2025 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/platform/harmony/internal/harmony_view.h"

#include <arkui/ui_input_event.h>
#include <hilog/log.h>

#include <algorithm>
#include <cstdint>
#include <vector>

#include "markdown/platform/harmony/internal/harmony_markdown_canvas.h"
#include "markdown/utils/markdown_screen_metrics.h"
#include "native_drawing/drawing_canvas.h"

namespace serval::markdown {
HarmonyView::HarmonyView()
    : HarmonyView(ArkUINativeAPI::GetNodeApi()->createNode(ARKUI_NODE_CUSTOM)) {
}
HarmonyView::HarmonyView(ArkUI_NodeHandle handle)
    : handle_(handle), api_(ArkUINativeAPI::GetNodeApi()) {
  api_->addNodeCustomEventReceiver(handle_, CustomEventDispatcher);
  api_->addNodeEventReceiver(handle_, NodeEventDispatcher);
}
HarmonyView::~HarmonyView() {
  api_->removeNodeCustomEventReceiver(handle_, CustomEventDispatcher);
  api_->removeNodeEventReceiver(handle_, NodeEventDispatcher);
  // Wrap destructor, implement child node removal function.
  if (!children_.empty()) {
    RemoveAllChildren();
  }
  // Wrap destructor, unify node resource recovery.
  api_->disposeNode(handle_);
}
void HarmonyView::CustomEventDispatcher(ArkUI_NodeCustomEvent* event) {
  // Get the component instance object and call the related instance method.
  auto* view = reinterpret_cast<HarmonyView*>(
      OH_ArkUI_NodeCustomEvent_GetUserData(event));
  auto type = OH_ArkUI_NodeCustomEvent_GetEventType(event);
  switch (type) {
    case ARKUI_NODE_CUSTOM_EVENT_ON_MEASURE: {
      auto layoutConstrain =
          OH_ArkUI_NodeCustomEvent_GetLayoutConstraintInMeasure(event);
      view->OnMeasure(layoutConstrain);
    } break;
    case ARKUI_NODE_CUSTOM_EVENT_ON_LAYOUT: {
      auto position = OH_ArkUI_NodeCustomEvent_GetPositionInLayout(event);
      view->OnLayout(position.x, position.y);
    } break;
    case ARKUI_NODE_CUSTOM_EVENT_ON_DRAW: {
      auto drawContext = OH_ArkUI_NodeCustomEvent_GetDrawContextInDraw(event);
      view->OnDraw(drawContext);
    } break;
    default:
      break;
  }
}
void HarmonyView::NodeEventDispatcher(ArkUI_NodeEvent* event) {
  auto* view =
      reinterpret_cast<HarmonyView*>(OH_ArkUI_NodeEvent_GetUserData(event));
  auto type = OH_ArkUI_NodeEvent_GetEventType(event);
  switch (type) {
    case NODE_TOUCH_EVENT: {
      auto* input = OH_ArkUI_NodeEvent_GetInputEvent(event);
      int32_t action = OH_ArkUI_UIInputEvent_GetAction(input);
      float x =
          MarkdownScreenMetrics::DPToPx(OH_ArkUI_PointerEvent_GetX(input));
      float y =
          MarkdownScreenMetrics::DPToPx(OH_ArkUI_PointerEvent_GetY(input));
      if (!view->OnTouchEvent(action, x, y)) {
        OH_ArkUI_PointerEvent_SetStopPropagation(input, false);
      }
    } break;
    default:
      break;
  }
}

void HarmonyView::RequestCustomMeasure() {
  api_->registerNodeCustomEvent(handle_, ARKUI_NODE_CUSTOM_EVENT_ON_MEASURE, 0,
                                this);
}
void HarmonyView::RequestCustomLayout() {
  api_->registerNodeCustomEvent(handle_, ARKUI_NODE_CUSTOM_EVENT_ON_LAYOUT, 0,
                                this);
}
void HarmonyView::RequestCustomDraw() {
  api_->registerNodeCustomEvent(handle_, ARKUI_NODE_CUSTOM_EVENT_ON_DRAW, 0,
                                this);
}
void HarmonyView::RequestTouchEvent() {
  api_->registerNodeEvent(handle_, NODE_TOUCH_EVENT, 0, this);
}

void HarmonyView::SetVisibility(ArkUI_Visibility visible) {
  SetIntAttribute(NODE_VISIBILITY, visible);
}

void HarmonyView::SetClipByParent(bool clip) {
  SetIntAttribute(NODE_CLIP, clip ? 1 : 0);
}

void HarmonyView::SetOpacity(float opacity) {
  SetFloatAttribute(NODE_OPACITY, opacity);
}

void HarmonyView::SetPadding(float padding) {
  SetFloatAttribute(NODE_PADDING, padding);
}

void HarmonyView::SetPaddings(float l, float t, float r, float b) {
  float data[]{t, r, b, l};
  SetFloatsAttribute(NODE_PADDING, data, 4);
}

MarginPadding HarmonyView::GetPaddings() {
  auto items = api_->getAttribute(handle_, NODE_PADDING);
  if (items == nullptr || items->size != 4) {
    return {};
  }
  MarginPadding result;
  result.top_ = items->value[0].f32;
  result.right_ = items->value[1].f32;
  result.bottom_ = items->value[2].f32;
  result.left_ = items->value[3].f32;
  return result;
}

void HarmonyView::SetMargin(float margin) {
  SetFloatAttribute(NODE_MARGIN, margin);
}
void HarmonyView::SetMargins(float l, float t, float r, float b) {
  float data[]{t, r, b, l};
  SetFloatsAttribute(NODE_MARGIN, data, 4);
}

MarginPadding HarmonyView::GetMargins() {
  auto items = api_->getAttribute(handle_, NODE_MARGIN);
  if (items == nullptr || items->size != 4) {
    return {};
  }
  MarginPadding result;
  result.top_ = items->value[0].f32;
  result.right_ = items->value[1].f32;
  result.bottom_ = items->value[2].f32;
  result.left_ = items->value[3].f32;
  return result;
}

void HarmonyView::SetIntAttribute(ArkUI_NodeAttributeType type, int32_t v) {
  ArkUI_NumberValue value;
  value.i32 = v;
  ArkUI_AttributeItem attribute;
  attribute.value = &value;
  attribute.size = 1;
  api_->setAttribute(handle_, type, &attribute);
}
void HarmonyView::SetFloatAttribute(ArkUI_NodeAttributeType type, float v) {
  ArkUI_NumberValue value;
  value.f32 = v;
  ArkUI_AttributeItem attribute;
  attribute.value = &value;
  attribute.size = 1;
  api_->setAttribute(handle_, type, &attribute);
}

void HarmonyView::SetFloatsAttribute(ArkUI_NodeAttributeType type, float* v,
                                     int32_t size) {
  std::vector<ArkUI_NumberValue> values;
  values.resize(size);
  for (int i = 0; i < size; i++) {
    values[i].f32 = v[i];
  }
  ArkUI_AttributeItem attribute;
  attribute.value = values.data();
  attribute.size = size;
  api_->setAttribute(handle_, type, &attribute);
}

MeasureResult HarmonyView::OnMeasure(MeasureSpec spec) {
  return MeasureNode(handle_, spec);
}
MeasureResult HarmonyView::MeasureNode(ArkUI_NodeHandle node,
                                       MeasureSpec spec) {
  auto* constraint = OH_ArkUI_LayoutConstraint_Create();
  const auto max_width =
      static_cast<int32_t>(std::min(MaxLayoutSize, spec.width_));
  OH_ArkUI_LayoutConstraint_SetPercentReferenceWidth(constraint, max_width);
  OH_ArkUI_LayoutConstraint_SetPercentReferenceHeight(
      constraint, static_cast<int32_t>(std::min(MaxLayoutSize, spec.height_)));
  OH_ArkUI_LayoutConstraint_SetMaxWidth(constraint, max_width);
  OH_ArkUI_LayoutConstraint_SetMaxHeight(constraint,
                                         static_cast<int32_t>(MaxLayoutSize));
  OH_ArkUI_LayoutConstraint_SetMinWidth(constraint, 0);
  OH_ArkUI_LayoutConstraint_SetMinHeight(constraint, 0);
  api_->measureNode(node, constraint);
  OH_ArkUI_LayoutConstraint_Dispose(constraint);
  const auto size = api_->getMeasuredSize(node);
  const auto width = static_cast<float>(size.width);
  const auto height = static_cast<float>(size.height);
  return {.width_ = width, .height_ = height, .baseline_ = height / 2};
}
void HarmonyView::Align(float left, float top) {
  Layout(left, top);
}
void HarmonyView::Draw(MarkdownCanvas* canvas, float x, float y) {}
void HarmonyView::OnSetBounds(RectF bounds) {
  // Apply actual geometry in px, including custom nodes created after layout.
  // NODE_SIZE only sets a layout property and requires another measure pass.
  ArkUI_NumberValue values[] = {
      {.i32 = static_cast<int32_t>(bounds.GetLeft())},
      {.i32 = static_cast<int32_t>(bounds.GetTop())},
      {.i32 = static_cast<int32_t>(bounds.GetWidth())},
      {.i32 = static_cast<int32_t>(bounds.GetHeight())}};
  ArkUI_AttributeItem item = {values, 4};
  api_->setAttribute(handle_, NODE_LAYOUT_RECT, &item);
}
void HarmonyView::SetVisibility(bool visible) {
  SetVisibility(visible ? ARKUI_VISIBILITY_VISIBLE : ARKUI_VISIBILITY_HIDDEN);
}

void HarmonyView::SetZIndex(int index) {
  SetIntAttribute(NODE_Z_INDEX, index);
}

EtsViewHolder::EtsViewHolder(ArkUI_NodeHandle child) : child_(child) {
  if (const auto parent = api_->getParent(child_); parent != nullptr) {
    api_->removeChild(parent, child_);
  }
  api_->addChild(handle_, child_);
  RequestCustomLayout();
  RequestCustomMeasure();
}
EtsViewHolder::~EtsViewHolder() {
  // A new document may already have reparented the same ArkTS content.
  if (api_->getParent(child_) == handle_) {
    api_->removeChild(handle_, child_);
  }
}
MeasureResult EtsViewHolder::OnMeasure(MeasureSpec spec) {
  // The holder's layout rect can override ArkUI's incoming constraints. Keep
  // Markdown's constraints separately for the child, but measure the holder
  // through ArkUI so its geometry is only written in the custom measure callback.
  child_measure_spec_ = spec;
  // ArkUI cannot observe changes to the cached spec, and may otherwise skip
  // the callback when the holder's layout rect has not changed.
  MarkNeedsMeasure();
  MeasureNode(handle_, spec);
  return child_measure_result_;
}
void EtsViewHolder::OnMeasure(ArkUI_LayoutConstraint* constraint) {
  if (child_measure_spec_) {
    child_measure_result_ = MeasureNode(child_, *child_measure_spec_);
  } else {
    // ArkUI can measure a newly attached holder before Markdown supplies a spec.
    api_->measureNode(child_, constraint);
    const auto size = api_->getMeasuredSize(child_);
    child_measure_result_ = {.width_ = static_cast<float>(size.width),
                             .height_ = static_cast<float>(size.height)};
  }
  if (child_measure_result_.width_ > MaxLayoutSize ||
      child_measure_result_.height_ > MaxLayoutSize) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, 100, "NativeServalMarkdown",
                 "ets view measure too large, width:%f, height:%f",
                 child_measure_result_.width_, child_measure_result_.height_);
  }
  child_measure_result_.width_ =
      std::min(MaxLayoutSize, child_measure_result_.width_);
  child_measure_result_.height_ =
      std::min(MaxLayoutSize, child_measure_result_.height_);
  child_measure_result_.baseline_ = child_measure_result_.height_ / 2;
  SetMeasuredSize(static_cast<int32_t>(child_measure_result_.width_),
                  static_cast<int32_t>(child_measure_result_.height_));
}
void EtsViewHolder::OnLayout(int32_t offset_x, int32_t offset_y) {
  SetLayoutPosition(offset_x, offset_y);
  api_->layoutNode(child_, 0, 0);
}

HarmonyCustomView::HarmonyCustomView() {
  RequestCustomMeasure();
  RequestCustomLayout();
  RequestCustomDraw();
}
void HarmonyCustomView::OnMeasure(ArkUI_LayoutConstraint* constraint) {
  if (drawable_ == nullptr) {
    return;
  }
  auto max_width = OH_ArkUI_LayoutConstraint_GetMaxWidth(constraint);
  auto max_height = OH_ArkUI_LayoutConstraint_GetMaxHeight(constraint);
  MeasureSpec spec{.width_ = static_cast<float>(max_width),
                   .width_mode_ = TEXTRA_LAYOUT_MODE_AT_MOST,
                   .height_ = static_cast<float>(max_height)};
  auto size = MeasureDrawable(spec);
  if (size.width_ > MaxLayoutSize || size.height_ > MaxLayoutSize ||
      size.width_ == 0 || size.height_ == 0) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, 100, "NativeServalMarkdown",
                 "custom view measure error, size:(%{public}f, %{public}f), "
                 "constraint:(%{public}d,%{public}d)",
                 size.width_, size.height_, max_width, max_height);
  }
  SetMeasuredSize(static_cast<int32_t>(
                      std::ceil(std::clamp(size.width_, 1.f, MaxLayoutSize))),
                  static_cast<int32_t>(
                      std::ceil(std::clamp(size.height_, 1.f, MaxLayoutSize))));
}
void HarmonyCustomView::OnLayout(int32_t offset_x, int32_t offset_y) {
  SetLayoutPosition(offset_x, offset_y);
}
void HarmonyCustomView::OnDraw(ArkUI_DrawContext* context) {
  if (drawable_ == nullptr) {
    return;
  }
  auto draw_canvas = reinterpret_cast<OH_Drawing_Canvas*>(
      OH_ArkUI_DrawContext_GetCanvas(context));
  HarmonyMarkdownCanvas canvas(draw_canvas);
  auto size = GetMeasuredIntSize();
  canvas.ClipRect(0, 0, static_cast<float>(size.width),
                  static_cast<float>(size.height), true);
  drawable_->Draw(&canvas, 0, 0);
}
}  // namespace serval::markdown
