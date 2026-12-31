// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_ELEMENT_SRSVGANIMATION_H_
#define SVG_INCLUDE_ELEMENT_SRSVGANIMATION_H_

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "element/SrSVGNode.h"

namespace serval {
namespace svg {
namespace element {

struct SrSVGMotionPathCache {
  std::string source_key;
  const SrPathData* source_path{nullptr};
  uint32_t n_ops{0};
  uint32_t n_args{0};
  uint64_t hash{0};
  struct Point {
    double x{0.0};
    double y{0.0};
  };
  std::vector<Point> points;
  std::vector<double> cumulative_lengths;
  double total_length{0.0};
};

struct SrSVGPathPairCache {
  std::string from;
  std::string to;
  SrPathData* from_path{nullptr};
  SrPathData* to_path{nullptr};
  bool compatible{false};
};

// The interval that contributes to one frame, including a frozen interval.
// Repetitions advance the simple time without changing the interval's begin.
struct SrSVGAnimationSample {
  const SrSVGAnimation* track{nullptr};
  double begin{0};
  double time{0};
  double progress{0};
  uint64_t repeat_index{0};
  bool frozen{false};
  int pass{0};

  bool ReachedKey(double key) const;
};

// Extra inputs for a single sample. None of these pointers are retained.
struct SrSVGAnimationContext {
  const SrPathData* path{nullptr};
  const std::string* current_color{nullptr};
  const std::string* inherited{nullptr};
  const SrSVGAnimationSample* timing{nullptr};
  const SrSVGRenderContext* lengths{nullptr};
  SrSVGLengthType axis{SR_SVG_LENGTH_TYPE_NUMERIC};
  float percentage_origin{0};

  const std::string& ResolveEndpoint(const std::string& value) const;
};

// Only authored parameters are copied when staging an edit. Node identity,
// document links and the owning path caches always stay with the live track.
class SrSVGAnimationDeclarations {
 protected:
  enum class BeginType {
    kStatic,
    kSyncBegin,
    kSyncEnd,
  };
  enum class Restart {
    kAlways,
    kWhenNotActive,
    kNever,
  };
  struct BeginSpec {
    BeginType type{BeginType::kStatic};
    std::string sync_id;
    double offset{0.0};
  };

  std::string attribute_name_;
  AnimationValueType value_type_{AnimationValueType::kDiscrete};
  bool has_href_{false};
  bool has_xlink_href_{false};
  std::string xlink_href_;
  std::string target_href_;
  std::string from_;
  std::string to_;
  std::string by_;
  std::vector<std::string> values_;
  std::vector<double> key_times_;
  std::vector<double> key_points_;
  std::vector<double> key_splines_;
  bool invalid_values_{false};
  bool invalid_key_times_{false};
  bool invalid_key_points_{false};
  bool invalid_key_splines_{false};
  std::string transform_type_;
  std::string path_href_;
  std::string path_;
  std::string rotate_;
  std::string calc_mode_;
  // Omitted and explicit indefinite durations both hold progress at zero.
  double dur_{std::numeric_limits<double>::infinity()};
  std::optional<double> repeat_dur_;
  std::optional<double> repeat_count_;
  double min_{0.0};
  double max_{0.0};
  std::vector<BeginSpec> begin_specs_;
  bool has_begin_{false};
  bool has_min_{false};
  bool has_max_{false};
  bool freeze_{false};
  bool additive_sum_{false};
  bool accumulate_sum_{false};
  Restart restart_{Restart::kAlways};
  std::vector<BeginSpec> end_specs_;
};

class SrSVGAnimation final : public SrSVGNodeBase,
                             private SrSVGAnimationDeclarations {
  friend class parser::SrSVGDOM;
  friend class SrSVGNode;
  friend class SrSVGStop;
  friend struct SrSVGAnimationSample;

 public:
  struct Effect {
    std::string attribute;
    std::string value;
    const SrPathData* path_data{nullptr};
    bool additive{false};
    bool color{false};
    bool transform{false};
    bool motion{false};

    // Graphics and gradient stops share the same additive composition.
    void Compose(const std::string& underlying,
                 const SrSVGAnimationContext& context = {});
  };

  static SrSVGAnimation* MakeAnimate() {
    return new SrSVGAnimation(SrSVGTag::kAnimate);
  }
  static SrSVGAnimation* MakeAnimateColor() {
    return new SrSVGAnimation(SrSVGTag::kAnimateColor);
  }
  static SrSVGAnimation* MakeAnimateMotion() {
    return new SrSVGAnimation(SrSVGTag::kAnimateMotion);
  }
  static SrSVGAnimation* MakeAnimateTransform() {
    return new SrSVGAnimation(SrSVGTag::kAnimateTransform);
  }
  static SrSVGAnimation* MakeSet() {
    return new SrSVGAnimation(SrSVGTag::kSet);
  }
  static SrSVGAnimation* MakeMPath() {
    return new SrSVGAnimation(SrSVGTag::kMPath);
  }

  ~SrSVGAnimation() override;
  bool ParseAndSetAttribute(const char* name, const char* value) override;
  void AppendChild(SrSVGNodeBase* child) override;
  // Failure clears effect. path_data is borrowed until the next evaluation or
  // attribute update, or until this animation is destroyed.
  bool Evaluate(double seconds, const IDMapper* id_mapper,
                const std::string& underlying, Effect* effect) const {
    return Evaluate(seconds, id_mapper, underlying, effect, {});
  }
  double LastChangeSeconds(const IDMapper* id_mapper) const;
  bool HasTargetHref() const { return has_href_ || has_xlink_href_; }
  const std::string& TargetHref() const { return target_href_; }
  std::string TargetAttributeName() const {
    if (Tag() == SrSVGTag::kAnimateMotion) {
      return "transform";
    }
    if (Tag() == SrSVGTag::kAnimateTransform) {
      return attribute_name_.empty() ? "transform" : attribute_name_;
    }
    return attribute_name_;
  }

 private:
  explicit SrSVGAnimation(SrSVGTag tag) : SrSVGNodeBase(tag) {}

  enum class Source {
    kNone,
    kValues,
    kFromTo,
    kTo,
    kFromBy,
    kBy,
    kFrom,
    kPath,
    kMotionReference
  };
  // An absent result rejects the edit. kNone is a valid, incomplete track.
  std::optional<Source> ResolveSource(
      SrSVGParseError* error, std::vector<uint32_t>& path_vertices) const;
  struct PreparedSource {
    Source mode;
    bool valid;
    bool additive{false};
    bool needs_inherited{false};
    bool needs_color{false};
    bool instance_dependent{false};

    bool UsesFrom() const {
      return mode == Source::kFrom || mode == Source::kFromBy ||
             mode == Source::kFromTo;
    }
    bool UsesTo() const {
      return mode == Source::kTo || mode == Source::kFromTo;
    }
    bool UsesBy() const {
      return mode == Source::kBy || mode == Source::kFromBy;
    }
  };
  PreparedSource PrepareSource() const;
  Source ValueSource() const { return PrepareSource().mode; }
  bool CanAdd(const std::string& from, const std::string& by) const;
  std::string TransformType() const;
  std::string_view EffectiveCalcMode() const;
  bool HasValidKeys() const;
  static uint32_t MotionVertexCount(const SrPathData* path);
  bool IsToOnlyPath() const;
  // Zero is the underlying key of a to-only morph, never a valid endpoint.
  uint32_t PathKeyVertices(size_t key) const;
  uint32_t PathKeyAt(const SrSVGAnimationSample& state) const;
  double NextPathKey(const SrSVGAnimationSample& state) const;
  bool VisibleMotionKeys(const std::vector<SrSVGAnimation*>& tracks,
                         const IDMapper* ids, uint32_t base, double begin,
                         double end) const;
  bool RequiresMotionVertices() const;
  bool MatchesMotionKeys(size_t vertices) const;
  // Missing geometry is editable. Zero means no matching position can play.
  std::optional<double> MotionPathEnd(const IDMapper* ids) const;
  void BindTarget(const SrSVGNodeBase* target);
  std::optional<SrSVGTag> target_tag_;
  struct SourceCache {
    PreparedSource prepared;
    // Only d tracks populate this list. Keep it out of per-frame copies.
    std::vector<uint32_t> path_vertices;
  };
  mutable std::optional<SourceCache> source_;

  bool Evaluate(double seconds, const IDMapper* id_mapper,
                const std::string& underlying, Effect* effect,
                const SrSVGAnimationContext& context) const;
  bool EvaluateValue(double seconds, const IDMapper* id_mapper,
                     const std::string& underlying, Effect* effect,
                     const SrSVGAnimationContext& context) const;
  std::vector<std::string> Keyframes(
      const std::string& underlying,
      const SrSVGAnimationContext& context) const;
  std::string MakeValue(const SrSVGAnimationSample& state, double repeats,
                        const std::string& underlying,
                        const SrSVGAnimationContext& context) const;
  const SrPathData* MakePathDataValue(const SrSVGAnimationSample& state,
                                      const std::string& underlying,
                                      std::string* fallback_value,
                                      const SrPathData* sampled_path) const;
  bool ActiveStateAt(double seconds, const IDMapper* id_mapper,
                     SrSVGAnimationSample* state) const;
  static void OrderSamples(std::vector<SrSVGAnimationSample>& samples,
                           const IDMapper* ids);
  static void OrderSimultaneous(SrSVGAnimationSample* group, size_t count,
                                const IDMapper& ids);

  // Select the properties for this phase before resolving syncbases. Keep
  // timing and value evaluation separate so a to/by track sees lower layers.
  template <typename Select, typename Apply>
  static void ForEachSample(const std::vector<SrSVGAnimation*>& tracks,
                            double seconds, const IDMapper* ids, Select select,
                            Apply apply) {
    std::vector<SrSVGAnimationSample> samples;
    for (const auto* track : tracks) {
      SrSVGAnimationSample sample;
      sample.pass = select(track);
      if (sample.pass < 0 || track->ValueSource() == Source::kNone ||
          !track->ActiveStateAt(seconds, ids, &sample))
        continue;
      if (tracks.size() == 1)
        return apply(sample);
      if (samples.empty())
        samples.reserve(tracks.size());
      samples.push_back(sample);
    }
    OrderSamples(samples, ids);
    for (const auto& sample : samples)
      apply(sample);
  }
  void ResetCaches() const;
  void ResetMotionPathCache() const;
  void ResetPathDataCaches() const;
  bool BuildMotionPathCache(SrSVGMotionPathCache cache,
                            const SrPathData* path_data) const;
  bool EnsureMotionPathCacheForPathString(const std::string& path) const;
  bool EnsureMotionPathCacheForPathData(const std::string& source_key,
                                        const SrPathData* path_data) const;
  const SrSVGPathPairCache* EnsurePathPairCache(const std::string& from,
                                                const std::string& to) const;
  const SrPathData* InterpolateCachedPathData(
      const std::string& from, const std::string& to, double progress,
      const SrPathData* sampled_path = nullptr) const;
  enum class ParseMode { kXml, kBatch };
  bool ParseAttribute(const char* name, const char* value, ParseMode mode);
  using Changes = std::unordered_map<std::string, std::optional<std::string>>;
  bool Stage(const SrSVGAnimation& track, const Changes& changes);
  bool ValidUpdate(const Changes& changes, bool valid_target,
                   const IDMapper* ids) const;
  void Commit(SrSVGAnimation&& candidate);
  bool ValidEndpoint(const std::string& value, bool delta = false,
                     SrSVGParseError* error = nullptr) const;
  static bool ParseTimeSpecList(const char* value,
                                std::vector<BeginSpec>& specs);
  enum class TimeList { kBegin, kEnd };
  struct Syncbase {
    const BeginSpec& spec;
    std::vector<double>& times;
    const Syncbase* parent;
    const SrSVGAnimation* resolving_end;
  };
  std::vector<double> ResolvedTimeSpecSeconds(TimeList list,
                                              const IDMapper* id_mapper,
                                              const Syncbase* parent) const;
  double RepeatingDuration() const;
  struct Intervals {
    double begin = 0;
    double play_duration = 0;
    double play_end = 0;
    double last_change = 0;
    double available_until = 0;
  };
  Intervals ResolveIntervals(const IDMapper* id_mapper, double until,
                             const Syncbase* sync = nullptr,
                             std::vector<double>* boundaries = nullptr) const;

  void SetHref(const char* name, const char* value);
  mutable SrSVGMotionPathCache motion_path_cache_;
  mutable std::vector<SrSVGPathPairCache> path_pair_caches_;
  mutable SrPathData* interpolated_path_cache_{nullptr};
};

}  // namespace element
}  // namespace svg
}  // namespace serval

#endif  // SVG_INCLUDE_ELEMENT_SRSVGANIMATION_H_
