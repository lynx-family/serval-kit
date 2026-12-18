// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_RENDERER_SRSVGPLAYBACKSTATE_H_
#define SVG_INCLUDE_RENDERER_SRSVGPLAYBACKSTATE_H_

#include <cmath>
#include <cstdint>
#include <limits>

namespace serval {
namespace svg {
namespace renderer {

class SrSVGPlaybackState {
 public:
  // Replacing a document resets playback. An edit uses UpdateTimeline.
  void ResetTimeline(bool bound = false, double end = 0) {
    SetHasAnimations(bound);
    SetAnimationTimelineEndSeconds(end);
  }

  void SetHasAnimations(bool has_animations) {
    has_animations_ = has_animations;
    playback_ = Playback::kIdle;
    ResetClock();
  }

  void SetAnimationTimelineEndSeconds(double seconds) {
    animation_timeline_end_seconds_ =
        std::isfinite(seconds) && seconds >= 0.0
            ? seconds
            : std::numeric_limits<double>::infinity();
    ClampToTimelineEnd();
    if (!IsRunning())
      has_start_time_ = false;
  }

  // Rebinding within the same document preserves both the playhead and
  // the host's play request while no track can advance.
  void UpdateTimeline(bool bound, double end) {
    has_animations_ = bound;
    animation_timeline_end_seconds_ = bound ? end : 0;
    // A gap breaks the wall-clock anchor, never the play request or playhead.
    if (!IsRunning())
      has_start_time_ = false;
  }

  bool HasAnimations() const { return has_animations_; }
  bool IsRunning() const {
    return playback_ == Playback::kPlaying && has_animations_ &&
           !IsCompleteAt(current_seconds_);
  }
  bool NeedsAnimationFrame() const { return IsRunning(); }
  double AnimationTimelineEndSeconds() const {
    return animation_timeline_end_seconds_;
  }
  double CurrentSeconds() const { return current_seconds_; }

  void Start() {
    // A bound interval may hold a constant value until a live edit.
    // IsRunning decides when this play request actually needs frames.
    playback_ = Playback::kPlaying;
    has_start_time_ = false;
  }

  void StartAtTimeNanos(int64_t frame_time_nanos) {
    Start();
    if (IsRunning()) {
      start_time_nanos_ = frame_time_nanos - SecondsToNanos(current_seconds_);
      has_start_time_ = true;
    }
  }

  void StartAtTimeSeconds(double frame_time_seconds) {
    StartAtTimeNanos(SecondsToNanos(frame_time_seconds));
  }

  void Stop() {
    playback_ = Playback::kStopped;
    has_start_time_ = false;
  }

  void ResetClock() {
    if (playback_ == Playback::kStopped)
      playback_ = Playback::kIdle;
    current_seconds_ = 0.0;
    start_time_nanos_ = 0;
    has_start_time_ = false;
  }

  bool OnFrameTimeNanos(int64_t frame_time_nanos) {
    // Keep the initial implicit start for legacy frame-driven clients.
    // A late callback cannot override an explicit stop.
    if (!has_animations_ || playback_ == Playback::kStopped ||
        IsCompleteAt(current_seconds_))
      return false;
    if (playback_ == Playback::kIdle)
      Start();
    if (!has_start_time_) {
      start_time_nanos_ = frame_time_nanos - SecondsToNanos(current_seconds_);
      has_start_time_ = true;
    }
    const int64_t elapsed_nanos = frame_time_nanos - start_time_nanos_;
    current_seconds_ = elapsed_nanos < 0 ? 0.0
                                         : static_cast<double>(elapsed_nanos) /
                                               kNanosPerSecond;
    ClampToTimelineEnd();
    // Reaching the current end exhausts the work, not the play request.
    // A later edit can extend the timeline. Resume from this playhead
    // using the next frame as the new wall-clock anchor.
    if (IsCompleteAt(current_seconds_)) {
      has_start_time_ = false;
      return false;
    }
    return true;
  }

  bool OnFrameTimeSeconds(double frame_time_seconds) {
    return OnFrameTimeNanos(SecondsToNanos(frame_time_seconds));
  }

  void SetCurrentSeconds(double seconds) {
    current_seconds_ = seconds > 0.0 ? seconds : 0.0;
    ClampToTimelineEnd();
    has_start_time_ = false;
  }

 private:
  static constexpr double kNanosPerSecond = 1000000000.0;

  static int64_t SecondsToNanos(double seconds) {
    if (seconds <= 0.0) {
      return 0;
    }
    return static_cast<int64_t>(seconds * kNanosPerSecond);
  }

  bool IsCompleteAt(double seconds) const {
    return std::isfinite(animation_timeline_end_seconds_) &&
           seconds >= animation_timeline_end_seconds_;
  }

  void ClampToTimelineEnd() {
    if (std::isfinite(animation_timeline_end_seconds_) &&
        current_seconds_ > animation_timeline_end_seconds_) {
      current_seconds_ = animation_timeline_end_seconds_;
    }
  }

  bool has_animations_{false};
  // Only an explicit stop disallows frame-driven startup. Availability
  // belongs to the live timeline and does not change playback intent.
  enum class Playback { kIdle, kPlaying, kStopped };
  Playback playback_{Playback::kIdle};
  bool has_start_time_{false};
  int64_t start_time_nanos_{0};
  double current_seconds_{0.0};
  double animation_timeline_end_seconds_{
      std::numeric_limits<double>::infinity()};
};

}  // namespace renderer
}  // namespace svg
}  // namespace serval

#endif  // SVG_INCLUDE_RENDERER_SRSVGPLAYBACKSTATE_H_
