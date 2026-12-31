// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGAnimation.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <sstream>
#include <string_view>
#include <unordered_set>
#include <utility>

#include "element/SrSVGPath.h"
#include "parser/SrSVGMemory.h"
#include "parser/SrSVGParse.h"
#include "utils/SrSVGNumber.h"
#include "utils/SrSVGString.h"

namespace serval {
namespace svg {
namespace element {

namespace {

constexpr double kIndefinite = std::numeric_limits<double>::infinity();
constexpr int kMaxSyncDepth = 8;
// Allow for rounding when converting clock units, repeating and adding begin.
constexpr double kClockRoundoff = 4 * std::numeric_limits<double>::epsilon();
constexpr double kPi = 3.14159265358979323846;

using MotionPoint = SrSVGMotionPathCache::Point;

struct MotionSample {
  MotionPoint point;
  double angle{0.0};
};

std::string Trim(const std::string& value) {
  return std::string(TrimAscii(value, " \t\r\n\f\v"));
}

// A trailing separator is permitted. Interior gaps must not silently remove
// a keyframe and shift every subsequent value.
std::vector<std::string> ParseValues(const char* input) {
  std::vector<std::string> parts;
  std::istringstream stream(Trim(input));
  std::string current;
  while (std::getline(stream, current, ';')) {
    current = Trim(current);
    if (current.empty())
      return {};
    parts.push_back(std::move(current));
  }
  return parts;
}

// Semicolons separate keys. Each spline key contains exactly four numbers
// separated by whitespace or commas, while times and points are scalars.
std::vector<double> ParseKeyList(const char* cursor, size_t group_size) {
  std::vector<double> numbers;
  SrSVGSkipSpaces(&cursor);
  for (;;) {
    for (size_t i = 0; i < group_size; ++i) {
      double parsed;
      if (!SrSVGParseNumber(&cursor, &parsed) || parsed < 0 || parsed > 1)
        return {};
      numbers.push_back(parsed);
      const char* end = cursor;
      SrSVGSkipSpaces(&cursor);
      if (i + 1 < group_size) {
        if (*cursor == ',') {
          ++cursor;
          SrSVGSkipSpaces(&cursor);
        } else if (cursor == end) {
          return {};
        }
      }
    }
    if (!*cursor)
      return numbers;
    if (*cursor != ';')
      return {};
    ++cursor;
    SrSVGSkipSpaces(&cursor);
    // SVG permits one trailing semicolon after the last complete key.
    if (!*cursor)
      return numbers;
  }
}

double ParsePlainClockValue(const std::string& value) {
  constexpr double invalid = std::numeric_limits<double>::quiet_NaN();
  const std::string trimmed = Trim(value);
  const char* cursor = trimmed.c_str();
  if (*cursor == '+' || *cursor == '-')
    return invalid;
  const auto colon = trimmed.find(':');
  if (colon != std::string::npos) {
    // [hours:]MM:SS[.fraction]. Never skip empty fields or normalize an
    // out-of-range field into a different clock value.
    auto digits = [](std::string_view field) {
      return !field.empty() &&
             field.find_first_not_of("0123456789") == std::string_view::npos;
    };
    std::string_view clock(trimmed);
    double hours = 0;
    if (trimmed.find(':', colon + 1) != std::string::npos) {
      if (!digits(clock.substr(0, colon)) || !SrSVGParseNumber(&cursor, &hours))
        return invalid;
      clock.remove_prefix(colon + 1);
    }
    if (clock.size() < 5 || clock[2] != ':' || !digits(clock.substr(0, 2)) ||
        !digits(clock.substr(3, 2)) || clock[0] > '5' || clock[3] > '5')
      return invalid;
    if (clock.size() > 5 && (clock[5] != '.' || !digits(clock.substr(6))))
      return invalid;
    const int minutes = (clock[0] - '0') * 10 + (clock[1] - '0');
    cursor = clock.data() + 3;
    double seconds;
    if (!SrSVGParseNumber(&cursor, &seconds) || *cursor)
      return invalid;
    const double total = hours * 3600 + minutes * 60 + seconds;
    return std::isfinite(total) ? total : invalid;
  }

  double number;
  if (!SrSVGParseNumber(&cursor, &number))
    return invalid;
  const std::string_view suffix(cursor);
  if (suffix.empty() || suffix == "s") {
    return number;
  }
  if (suffix == "ms") {
    return number / 1000.0;
  }
  if (suffix == "min")
    return std::isfinite(number * 60.0) ? number * 60.0 : invalid;
  if (suffix == "h")
    return std::isfinite(number * 3600.0) ? number * 3600.0 : invalid;
  return invalid;
}

double ParseClockOffset(const std::string& value) {
  if (value.empty() || (value.front() != '+' && value.front() != '-'))
    return ParsePlainClockValue(value);
  const double offset = ParsePlainClockValue(value.substr(1));
  return value.front() == '-' ? -offset : offset;
}

std::string FormatNumber(double value) {
  if (!std::isfinite(value) || fabs(value) > FLT_MAX)
    return "";
  std::ostringstream stream;
  stream << value;
  return stream.str();
}

double Clamp01(double value) {
  return std::max(0.0, std::min(1.0, value));
}

int ClampByte(double value) {
  return static_cast<int>(std::max(0.0, std::min(255.0, std::round(value))));
}

struct ColorValue {
  double r{0.0};
  double g{0.0};
  double b{0.0};
  double a{255.0};
};

bool ParseColorValue(const std::string& value, ColorValue* color) {
  const std::string trimmed = Trim(value);
  if (!color || trimmed.empty()) {
    return false;
  }
  // Keep animated color syntax aligned with normal SVG paint parsing.
  auto parse = [](const std::string& color_text, ColorValue* out) -> bool {
    uint32_t rgba = 0;
    if (!parse_svg_color(color_text.c_str(), &rgba)) {
      return false;
    }
    out->r = static_cast<double>((rgba >> 16) & 0xff);
    out->g = static_cast<double>((rgba >> 8) & 0xff);
    out->b = static_cast<double>(rgba & 0xff);
    out->a = static_cast<double>((rgba >> 24) & 0xff);
    return true;
  };
  if (parse(trimmed, color)) {
    return true;
  }
  const auto lowercase = LowerAscii(trimmed);
  return lowercase != trimmed && lowercase != "currentcolor" &&
         parse(lowercase, color);
}

std::string FormatColorValue(const ColorValue& color) {
  std::ostringstream stream;
  stream << "rgba(" << ClampByte(color.r) << "," << ClampByte(color.g) << ","
         << ClampByte(color.b) << "," << (ClampByte(color.a) / 255.0) << ")";
  return stream.str();
}

// Add RGB components without changing the opacity of the base paint.
std::string AddColor(const std::string& base, const std::string& delta,
                     double scale) {
  ColorValue a, b;
  if (!ParseColorValue(base, &a) || !ParseColorValue(delta, &b))
    return "";
  return FormatColorValue(
      {a.r + b.r * scale, a.g + b.g * scale, a.b + b.b * scale, a.a});
}

std::string InterpolateColor(const std::string& from, const std::string& to,
                             double progress) {
  ColorValue from_color;
  ColorValue to_color;
  if (!ParseColorValue(from, &from_color) || !ParseColorValue(to, &to_color)) {
    return "";
  }
  return FormatColorValue(
      ColorValue{from_color.r + (to_color.r - from_color.r) * progress,
                 from_color.g + (to_color.g - from_color.g) * progress,
                 from_color.b + (to_color.b - from_color.b) * progress,
                 from_color.a + (to_color.a - from_color.a) * progress});
}

enum class ScalarOperation { kInterpolate, kAdd, kDistance };

// Preserve matching units, including percentages. For mixed lengths use the
// same coordinate system as rendering. Paced distances across the whole
// list must share one scale, even when a pair has matching units.
const char* ParseScalarPair(const std::string& from, const std::string& to,
                            double* first, double* second,
                            const SrSVGAnimationContext& context,
                            ScalarOperation operation) {
  const char* a = SrSVGParseNumberWithSuffix(from.c_str(), first, nullptr);
  const char* b = SrSVGParseNumberWithSuffix(to.c_str(), second, nullptr);
  if (!a || !b)
    return nullptr;
  auto unit = [](std::string_view suffix) {
    return suffix == "px" ? std::string_view{} : suffix;
  };
  if (unit(a) == unit(b) && (operation != ScalarOperation::kDistance || !*a))
    return a;
  const SrSVGRenderContext numeric{};
  const auto* lengths = context.lengths ? context.lengths : &numeric;
  const SrSVGLength left{static_cast<float>(*first),
                         make_serval_length_unit(a)};
  const SrSVGLength right{static_cast<float>(*second),
                          make_serval_length_unit(b)};
  float x, y;
  if (!resolve_serval_length(&left, lengths, context.axis, &x) ||
      !resolve_serval_length(&right, lengths, context.axis, &y))
    return nullptr;
  *first = x;
  *second = y;
  // Marker reference percentages include the local viewBox origin. An
  // additive delta is a distance and never includes that origin.
  if (left.unit == SR_SVG_UNITS_PERCENTAGE)
    *first += context.percentage_origin;
  if (right.unit == SR_SVG_UNITS_PERCENTAGE &&
      operation != ScalarOperation::kAdd)
    *second += context.percentage_origin;
  return "";
}

std::string InterpolateScalar(const std::string& from, const std::string& to,
                              double progress,
                              const SrSVGAnimationContext& context) {
  double from_number = 0.0;
  double to_number = 0.0;
  const char* from_suffix =
      ParseScalarPair(from, to, &from_number, &to_number, context,
                      ScalarOperation::kInterpolate);
  if (!from_suffix) {
    return progress < 1.0 ? from : to;
  }
  return FormatNumber(from_number + (to_number - from_number) * progress) +
         from_suffix;
}

size_t TransformArity(std::string_view type) {
  if (type == "rotate")
    return 3;
  if (type == "skewX" || type == "skewY")
    return 1;
  return 2;  // translate (the default) and scale
}

std::vector<double> ParseNumberList(const std::string& value,
                                    std::string_view transform = {}) {
  std::vector<double> numbers;
  const auto arity = transform.empty() ? 0 : TransformArity(transform);
  if (arity)
    numbers.reserve(arity);
  const char* cursor = value.c_str();
  SrSVGSkipSpaces(&cursor);
  while (*cursor) {
    double number;
    if (!SrSVGParseNumber(&cursor, &number) || fabs(number) > FLT_MAX)
      return {};
    numbers.push_back(number);
    const char* end = cursor;
    SrSVGSkipSpaces(&cursor);
    if (*cursor == ',' || *cursor == ';') {
      ++cursor;
      SrSVGSkipSpaces(&cursor);
      if (!*cursor)
        return {};
    } else if (*cursor && cursor == end && *cursor != '+' && *cursor != '-') {
      return {};
    }
  }
  // Normalize only sampled components. A later type edit must still see the
  // authored argument list. translate and rotate default to zero, scale to sx.
  if (arity && numbers.size() == 1)
    numbers.resize(arity, transform == "scale" ? numbers.front() : 0.0);
  return numbers;
}

std::string FormatNumberList(const std::vector<double>& numbers) {
  std::ostringstream stream;
  for (size_t i = 0; i < numbers.size(); ++i) {
    if (i != 0) {
      stream << " ";
    }
    if (!std::isfinite(numbers[i]) || fabs(numbers[i]) > FLT_MAX)
      return "";
    stream << numbers[i];
  }
  return stream.str();
}

bool SameSizeNumberLists(const std::string& from, const std::string& to,
                         std::vector<double>* from_numbers,
                         std::vector<double>* to_numbers,
                         std::string_view transform) {
  if (!from_numbers || !to_numbers) {
    return false;
  }
  *from_numbers = ParseNumberList(from, transform);
  *to_numbers = ParseNumberList(to, transform);
  return !from_numbers->empty() && from_numbers->size() == to_numbers->size();
}

std::string InterpolateNumberList(const std::string& from,
                                  const std::string& to, double progress,
                                  std::string_view transform) {
  std::vector<double> from_numbers;
  std::vector<double> to_numbers;
  if (!SameSizeNumberLists(from, to, &from_numbers, &to_numbers, transform)) {
    return "";
  }
  std::vector<double> result = from_numbers;
  for (size_t i = 0; i < result.size(); ++i) {
    result[i] = from_numbers[i] + (to_numbers[i] - from_numbers[i]) * progress;
  }
  return FormatNumberList(result);
}

uint32_t PathOpArgCount(uint8_t op) {
  switch (op) {
    case SPO_MOVE_TO:
    case SPO_LINE_TO:
      return 2;
    case SPO_CUBIC_BEZ:
      return 6;
    case SPO_QUAD_ARC:
      return 4;
    case SPO_ELLIPTICAL_ARC:
      return 9;
    case SPO_CLOSE:
    default:
      return 0;
  }
}

bool CompatiblePathData(const SrPathData* from, const SrPathData* to) {
  if (!from || !to || from->n_ops != to->n_ops || from->n_args != to->n_args) {
    return false;
  }
  uint32_t arg_index = 0;
  for (uint32_t i = 0; i < from->n_ops; ++i) {
    if (from->ops[i] != to->ops[i]) {
      return false;
    }
    const uint32_t count = PathOpArgCount(from->ops[i]);
    if (arg_index + count > from->n_args || arg_index + count > to->n_args) {
      return false;
    }
    if (from->ops[i] == SPO_ELLIPTICAL_ARC &&
        (std::round(from->args[arg_index + 5]) !=
             std::round(to->args[arg_index + 5]) ||
         std::round(from->args[arg_index + 6]) !=
             std::round(to->args[arg_index + 6]))) {
      return false;
    }
    arg_index += count;
  }
  return arg_index == from->n_args && arg_index == to->n_args;
}

double InterpolatedPathArg(const SrPathData* from, const SrPathData* to,
                           uint32_t index, double progress) {
  const double start = from->args[index];
  return start + (static_cast<double>(to->args[index]) - start) * progress;
}

bool FiniteInterpolatedPath(const SrPathData* from, const SrPathData* to,
                            double progress) {
  if (!std::isfinite(progress))
    return false;
  for (uint32_t i = 0; i < from->n_args; ++i) {
    const double value = InterpolatedPathArg(from, to, i, progress);
    if (!std::isfinite(value) || fabs(value) > FLT_MAX)
      return false;
  }
  return true;
}

bool EnsurePathDataStorage(SrPathData* path, uint32_t n_ops, uint32_t n_args) {
  if (!path) {
    return false;
  }
  if (path->c_ops < n_ops) {
    auto* ops =
        static_cast<uint8_t*>(SrSVGRealloc(path->ops, n_ops * sizeof(uint8_t)));
    if (!ops && n_ops > 0) {
      return false;
    }
    path->ops = ops;
    path->c_ops = n_ops;
  }
  if (path->c_args < n_args) {
    auto* args =
        static_cast<float*>(SrSVGRealloc(path->args, n_args * sizeof(float)));
    if (!args && n_args > 0) {
      return false;
    }
    path->args = args;
    path->c_args = n_args;
  }
  return true;
}

bool WriteInterpolatedPathData(const SrPathData* from, const SrPathData* to,
                               double progress, SrPathData* out) {
  if (!CompatiblePathData(from, to) ||
      !FiniteInterpolatedPath(from, to, progress) ||
      !EnsurePathDataStorage(out, from->n_ops, from->n_args)) {
    return false;
  }
  out->n_ops = from->n_ops;
  out->n_args = from->n_args;
  if (from->n_ops > 0) {
    std::memcpy(out->ops, from->ops, from->n_ops * sizeof(uint8_t));
  }
  uint32_t arg_index = 0;
  for (uint32_t i = 0; i < from->n_ops; ++i) {
    const uint32_t count = PathOpArgCount(from->ops[i]);
    for (uint32_t j = 0; j < count; ++j) {
      const uint32_t index = arg_index + j;
      const bool arc_flag =
          from->ops[i] == SPO_ELLIPTICAL_ARC && (j == 5 || j == 6);
      out->args[index] = arc_flag ? from->args[index]
                                  : static_cast<float>(InterpolatedPathArg(
                                        from, to, index, progress));
    }
    arg_index += count;
  }
  return true;
}

double NumericDistance(const std::string& from, const std::string& to,
                       std::string_view transform,
                       const SrSVGAnimationContext& context) {
  std::vector<double> from_numbers;
  std::vector<double> to_numbers;
  if (SameSizeNumberLists(from, to, &from_numbers, &to_numbers, transform)) {
    double total = 0.0;
    for (size_t i = 0; i < from_numbers.size(); ++i) {
      const double delta = to_numbers[i] - from_numbers[i];
      total += delta * delta;
    }
    return std::sqrt(total);
  }
  double from_number = 0.0;
  double to_number = 0.0;
  if (ParseScalarPair(from, to, &from_number, &to_number, context,
                      ScalarOperation::kDistance)) {
    return std::abs(to_number - from_number);
  }
  return 1.0;
}

std::vector<double> BuildPacedKeyTimes(const std::vector<std::string>& values,
                                       std::string_view transform,
                                       const SrSVGAnimationContext& context) {
  std::vector<double> times(values.size(), 0.0);
  if (values.size() < 2) {
    return times;
  }
  double total = 0.0;
  for (size_t i = 1; i < values.size(); ++i) {
    total += NumericDistance(values[i - 1], values[i], transform, context);
    times[i] = total;
  }
  if (total <= 0.0)
    return {};  // Fall back to evenly spaced keys.
  for (double& time : times) {
    time /= total;
  }
  times.back() = 1.0;
  return times;
}

double CubicBezierCoordinate(double p1, double p2, double t) {
  const double inv = 1.0 - t;
  return 3.0 * inv * inv * t * p1 + 3.0 * inv * t * t * p2 + t * t * t;
}

double CubicBezierDerivative(double p1, double p2, double t) {
  const double inv = 1.0 - t;
  return 3.0 * inv * inv * p1 + 6.0 * inv * t * (p2 - p1) +
         3.0 * t * t * (1.0 - p2);
}

double ApplyKeySpline(double local_progress,
                      const std::vector<double>& key_splines,
                      size_t segment_index) {
  const size_t offset = segment_index * 4;
  if (offset + 3 >= key_splines.size()) {
    return local_progress;
  }
  const double x1 = key_splines[offset];
  const double y1 = key_splines[offset + 1];
  const double x2 = key_splines[offset + 2];
  const double y2 = key_splines[offset + 3];
  double t = Clamp01(local_progress);
  for (int i = 0; i < 8; ++i) {
    const double x = CubicBezierCoordinate(x1, x2, t) - local_progress;
    const double dx = CubicBezierDerivative(x1, x2, t);
    if (std::abs(x) < 1e-6 || std::abs(dx) < 1e-6) {
      break;
    }
    t = Clamp01(t - x / dx);
  }
  return Clamp01(CubicBezierCoordinate(y1, y2, t));
}

struct KeyedSegment {
  size_t from_index{0};
  size_t to_index{0};
  double local_progress{0.0};

  // Compatible paths have identical commands. Otherwise the starting
  // commands remain in effect until the segment reaches its endpoint.
  size_t PathIndex() const {
    return local_progress < 1 ? from_index : to_index;
  }
};

// An empty list describes evenly spaced keys. Compute them on demand so a
// discrete path does not allocate a time array for every frame.
struct KeyTimes {
  const std::vector<double>& times;
  size_t count;
  bool discrete;

  double At(size_t index) const {
    if (times.size() == count)
      return times[index];
    return static_cast<double>(index) / (discrete ? count : count - 1);
  }

  size_t IndexAt(const SrSVGAnimationSample& state) const {
    // All changes at the same instant take effect together. Use the absolute
    // clock so a delayed start cannot move a sample across a boundary.
    size_t first = 0, last = count;
    while (first + 1 < last) {
      const size_t mid = first + (last - first) / 2;
      if (state.ReachedKey(At(mid)))
        first = mid;
      else
        last = mid;
    }
    return first;
  }
};

KeyedSegment ResolveKeyedSegment(const SrSVGAnimationSample& state,
                                 size_t value_count,
                                 const std::vector<double>& key_times,
                                 const std::vector<double>& key_splines,
                                 std::string_view calc_mode) {
  if (value_count < 2)
    return {};
  const KeyTimes keys{key_times, value_count, calc_mode == "discrete"};
  const size_t first = keys.IndexAt(state);
  if (keys.discrete || first + 1 == value_count)
    return {first, first, keys.discrete ? 0.0 : 1.0};
  const double start = keys.At(first);
  const double end = keys.At(first + 1);
  double local =
      end > start ? Clamp01((state.progress - start) / (end - start)) : 0;
  if (calc_mode == "spline")
    local = ApplyKeySpline(local, key_splines, first);
  return {first, first + 1, local};
}

KeyedSegment ResolvePathSegment(const SrSVGAnimationSample& state, size_t count,
                                const std::vector<double>& key_times,
                                const std::vector<double>& key_splines,
                                std::string_view mode) {
  // Paths have no numeric distance metric, so paced keys are equidistant.
  if (mode == "paced")
    return ResolveKeyedSegment(state, count, {}, {}, mode);
  return ResolveKeyedSegment(state, count, key_times, key_splines, mode);
}

KeyedSegment ResolveValueSegment(const SrSVGAnimationSample& state,
                                 const std::vector<std::string>& values,
                                 const std::vector<double>& key_times,
                                 const std::vector<double>& key_splines,
                                 std::string_view calc_mode,
                                 std::string_view transform = {},
                                 const SrSVGAnimationContext& context = {}) {
  if (calc_mode == "paced")
    return ResolveKeyedSegment(state, values.size(),
                               BuildPacedKeyTimes(values, transform, context),
                               key_splines, calc_mode);
  return ResolveKeyedSegment(state, values.size(), key_times, key_splines,
                             calc_mode);
}

std::string AddNumericValue(const std::string& base,
                            const std::string& addition, double scale,
                            const SrSVGAnimationContext& context,
                            std::string_view transform = {}) {
  std::vector<double> base_numbers;
  std::vector<double> addition_numbers;
  if (SameSizeNumberLists(base, addition, &base_numbers, &addition_numbers,
                          transform)) {
    std::vector<double> result = base_numbers;
    for (size_t i = 0; i < result.size(); ++i) {
      result[i] += addition_numbers[i] * scale;
    }
    return FormatNumberList(result);
  }
  double base_number = 0.0;
  double addition_number = 0.0;
  if (const char* base_suffix =
          ParseScalarPair(base, addition, &base_number, &addition_number,
                          context, ScalarOperation::kAdd)) {
    return FormatNumber(base_number + addition_number * scale) + base_suffix;
  }
  return "";
}

std::string ZeroValueFor(const std::string& reference) {
  const auto numbers = ParseNumberList(reference);
  if (numbers.size() > 1) {
    return FormatNumberList(std::vector<double>(numbers.size(), 0.0));
  }
  double number = 0.0;
  if (const char* suffix =
          SrSVGParseNumberWithSuffix(reference.c_str(), &number, nullptr)) {
    return std::string("0") + suffix;
  }
  return "";
}

std::string DefaultTransformFromValue(const std::string& type,
                                      const std::vector<double>& reference) {
  if (reference.empty()) {
    return "";
  }
  std::vector<double> numbers(reference.size(), 0.0);
  if (type == "rotate" && reference.size() >= 3) {
    numbers[1] = reference[1];
    numbers[2] = reference[2];
  }
  return FormatNumberList(numbers);
}

std::string ResolveUnderlyingTransformValue(const std::string& type,
                                            const std::string& underlying) {
  const std::string prefix = type + "(";
  const size_t start = underlying.find(prefix);
  if (start == std::string::npos) {
    return "";
  }
  const size_t args_start = start + prefix.size();
  const size_t end = underlying.find(')', args_start);
  if (end == std::string::npos) {
    return "";
  }
  return underlying.substr(args_start, end - args_start);
}

std::string WrapTransform(const std::string& type, const std::string& value) {
  return value.empty() ? "" : type + "(" + value + ")";
}

double Distance(const MotionPoint& a, const MotionPoint& b) {
  const double dx = b.x - a.x;
  const double dy = b.y - a.y;
  return std::sqrt(dx * dx + dy * dy);
}

MotionPoint Lerp(const MotionPoint& a, const MotionPoint& b, double t) {
  return MotionPoint{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

MotionPoint QuadPoint(const MotionPoint& p0, const MotionPoint& p1,
                      const MotionPoint& p2, double t) {
  const double mt = 1.0 - t;
  return MotionPoint{mt * mt * p0.x + 2.0 * mt * t * p1.x + t * t * p2.x,
                     mt * mt * p0.y + 2.0 * mt * t * p1.y + t * t * p2.y};
}

MotionPoint CubicPoint(const MotionPoint& p0, const MotionPoint& p1,
                       const MotionPoint& p2, const MotionPoint& p3, double t) {
  const double mt = 1.0 - t;
  const double mt2 = mt * mt;
  const double t2 = t * t;
  return MotionPoint{mt2 * mt * p0.x + 3.0 * mt2 * t * p1.x +
                         3.0 * mt * t2 * p2.x + t2 * t * p3.x,
                     mt2 * mt * p0.y + 3.0 * mt2 * t * p1.y +
                         3.0 * mt * t2 * p2.y + t2 * t * p3.y};
}

double VectorAngle(double ux, double uy, double vx, double vy) {
  const double dot = ux * vx + uy * vy;
  const double len = std::sqrt((ux * ux + uy * uy) * (vx * vx + vy * vy));
  if (len <= 0.0) {
    return 0.0;
  }
  const double clamped = std::max(-1.0, std::min(1.0, dot / len));
  const double sign = (ux * vy - uy * vx) < 0.0 ? -1.0 : 1.0;
  return sign * std::acos(clamped);
}

void AddArcPolyline(std::vector<MotionPoint>* points, MotionPoint p0, double rx,
                    double ry, double x_axis_rotation, bool large_arc,
                    bool sweep, MotionPoint p1) {
  if (!points) {
    return;
  }
  if (rx == 0.0 || ry == 0.0 || Distance(p0, p1) <= 0.0) {
    points->push_back(p1);
    return;
  }

  rx = std::abs(rx);
  ry = std::abs(ry);
  const double phi = x_axis_rotation * kPi / 180.0;
  const double cos_phi = std::cos(phi);
  const double sin_phi = std::sin(phi);
  const double dx = (p0.x - p1.x) / 2.0;
  const double dy = (p0.y - p1.y) / 2.0;
  const double x1p = cos_phi * dx + sin_phi * dy;
  const double y1p = -sin_phi * dx + cos_phi * dy;

  const double lambda = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry);
  if (lambda > 1.0) {
    const double scale = std::sqrt(lambda);
    rx *= scale;
    ry *= scale;
  }

  const double rx2 = rx * rx;
  const double ry2 = ry * ry;
  const double x1p2 = x1p * x1p;
  const double y1p2 = y1p * y1p;
  const double denom = rx2 * y1p2 + ry2 * x1p2;
  if (denom <= 0.0) {
    points->push_back(p1);
    return;
  }
  double coef =
      std::sqrt(std::max(0.0, (rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2) / denom));
  if (large_arc == sweep) {
    coef = -coef;
  }
  const double cxp = coef * (rx * y1p / ry);
  const double cyp = coef * (-ry * x1p / rx);
  const double cx = cos_phi * cxp - sin_phi * cyp + (p0.x + p1.x) / 2.0;
  const double cy = sin_phi * cxp + cos_phi * cyp + (p0.y + p1.y) / 2.0;

  const double theta1 =
      VectorAngle(1.0, 0.0, (x1p - cxp) / rx, (y1p - cyp) / ry);
  double delta = VectorAngle((x1p - cxp) / rx, (y1p - cyp) / ry,
                             (-x1p - cxp) / rx, (-y1p - cyp) / ry);
  if (!sweep && delta > 0.0) {
    delta -= 2.0 * kPi;
  } else if (sweep && delta < 0.0) {
    delta += 2.0 * kPi;
  }

  const int segments =
      std::max(12, static_cast<int>(std::ceil(std::abs(delta) / (kPi / 24.0))));
  for (int i = 1; i <= segments; ++i) {
    const double t =
        theta1 + delta * static_cast<double>(i) / static_cast<double>(segments);
    const double x =
        cx + rx * std::cos(t) * cos_phi - ry * std::sin(t) * sin_phi;
    const double y =
        cy + rx * std::cos(t) * sin_phi + ry * std::sin(t) * cos_phi;
    points->push_back(MotionPoint{x, y});
  }
}

// The initial position and the end of each drawing command take a time
// key. Later moves only change the start of the next segment.
bool IsMotionVertex(const SrPathData& path, uint32_t index) {
  return index == 0 || path.ops[index] != SPO_MOVE_TO;
}

bool BuildPolyline(const SrPathData* path, bool vertices_only,
                   SrSVGMotionPathCache& cache) {
  if (!path || !path->ops || !path->args)
    return false;
  auto& points = cache.points;
  points.reserve(path->n_ops);
  if (!vertices_only)
    cache.cumulative_lengths.reserve(path->n_ops);
  uint32_t arg_index = 0;
  MotionPoint current;
  MotionPoint sub_path_start;
  bool has_current = false;
  for (uint32_t i = 0; i < path->n_ops; ++i) {
    const auto first = points.size();
    switch (path->ops[i]) {
      case SPO_MOVE_TO:
        if (arg_index + 1 >= path->n_args) {
          return false;
        }
        current = MotionPoint{path->args[arg_index], path->args[arg_index + 1]};
        arg_index += 2;
        sub_path_start = current;
        // A run of initial moves establishes a single starting position.
        if (first == 1)
          points.front() = current;
        else if (!vertices_only || IsMotionVertex(*path, i))
          points.push_back(current);
        has_current = true;
        break;
      case SPO_LINE_TO: {
        if (arg_index + 1 >= path->n_args) {
          return false;
        }
        current = MotionPoint{path->args[arg_index], path->args[arg_index + 1]};
        arg_index += 2;
        points.push_back(current);
        has_current = true;
        break;
      }
      case SPO_CUBIC_BEZ: {
        if (!has_current || arg_index + 5 >= path->n_args) {
          return false;
        }
        MotionPoint p0 = current;
        MotionPoint p1{path->args[arg_index], path->args[arg_index + 1]};
        MotionPoint p2{path->args[arg_index + 2], path->args[arg_index + 3]};
        MotionPoint p3{path->args[arg_index + 4], path->args[arg_index + 5]};
        arg_index += 6;
        const int steps = vertices_only ? 1 : 24;
        for (int step = 1; step <= steps; ++step) {
          points.push_back(
              CubicPoint(p0, p1, p2, p3, static_cast<double>(step) / steps));
        }
        current = p3;
        break;
      }
      case SPO_QUAD_ARC: {
        if (!has_current || arg_index + 3 >= path->n_args) {
          return false;
        }
        MotionPoint p0 = current;
        MotionPoint p1{path->args[arg_index], path->args[arg_index + 1]};
        MotionPoint p2{path->args[arg_index + 2], path->args[arg_index + 3]};
        arg_index += 4;
        const int steps = vertices_only ? 1 : 20;
        for (int step = 1; step <= steps; ++step) {
          points.push_back(
              QuadPoint(p0, p1, p2, static_cast<double>(step) / steps));
        }
        current = p2;
        break;
      }
      case SPO_ELLIPTICAL_ARC: {
        if (arg_index + 8 >= path->n_args) {
          return false;
        }
        MotionPoint p0{path->args[arg_index], path->args[arg_index + 1]};
        const double rx = path->args[arg_index + 2];
        const double ry = path->args[arg_index + 3];
        const double x_axis_rotation = path->args[arg_index + 4];
        const bool large_arc = path->args[arg_index + 5] != 0.0f;
        const bool sweep = path->args[arg_index + 6] != 0.0f;
        MotionPoint p1{path->args[arg_index + 7], path->args[arg_index + 8]};
        arg_index += 9;
        if (vertices_only)
          points.push_back(p1);
        else
          AddArcPolyline(&points, p0, rx, ry, x_axis_rotation, large_arc, sweep,
                         p1);
        current = p1;
        has_current = true;
        break;
      }
      case SPO_CLOSE:
        if (has_current) {
          current = sub_path_start;
          points.push_back(current);
        }
        break;
      default:
        return false;
    }
    if (vertices_only)
      continue;
    // Keep both sides of a discontinuity at the same distance. lower_bound
    // selects the previous endpoint exactly at the break and the new
    // subpath's tangent immediately afterwards.
    for (size_t j = first; j < points.size(); ++j) {
      if (j && path->ops[i] != SPO_MOVE_TO)
        cache.total_length += Distance(points[j - 1], points[j]);
      cache.cumulative_lengths.push_back(cache.total_length);
    }
  }
  return !points.empty();
}

uint64_t HashBytes(uint64_t seed, const void* data, size_t size) {
  const auto* bytes = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < size; ++i) {
    seed ^= static_cast<uint64_t>(bytes[i]);
    seed *= 1099511628211ull;
  }
  return seed;
}

uint64_t HashPathData(const SrPathData* path) {
  uint64_t hash = 1469598103934665603ull;
  if (!path) {
    return hash;
  }
  hash = HashBytes(hash, &path->n_ops, sizeof(path->n_ops));
  hash = HashBytes(hash, &path->n_args, sizeof(path->n_args));
  if (path->ops && path->n_ops > 0) {
    hash = HashBytes(hash, path->ops, path->n_ops * sizeof(uint8_t));
  }
  if (path->args && path->n_args > 0) {
    hash = HashBytes(hash, path->args, path->n_args * sizeof(float));
  }
  return hash;
}

bool SampleMotionPathCache(const SrSVGMotionPathCache& cache, double progress,
                           MotionSample* sample) {
  const auto& points = cache.points;
  if (!sample || points.empty())
    return false;
  if (cache.total_length <= 0.0) {
    sample->point = points.back();
    sample->angle = 0.0;
    return true;
  }

  const double target = Clamp01(progress) * cache.total_length;
  auto it = std::lower_bound(cache.cumulative_lengths.begin() + 1,
                             cache.cumulative_lengths.end(), target);
  const size_t index =
      static_cast<size_t>(it - cache.cumulative_lengths.begin());
  const double previous_length = cache.cumulative_lengths[index - 1];
  const double segment_length =
      cache.cumulative_lengths[index] - previous_length;
  const double local =
      segment_length > 0.0 ? (target - previous_length) / segment_length : 0.0;
  const auto& from = points[index - 1];
  const auto& to = points[index];
  sample->point = Lerp(from, to, local);
  sample->angle = std::atan2(to.y - from.y, to.x - from.x) * 180.0 / kPi;
  return true;
}

std::string NormalizeHref(const std::string& href) {
  if (href.empty()) {
    return href;
  }
  if (href[0] == '#') {
    return href.substr(1);
  }
  return href;
}

void SortAndUniqueTimes(std::vector<double>* times) {
  if (!times) {
    return;
  }
  times->erase(std::remove_if(times->begin(), times->end(),
                              [](double value) { return std::isnan(value); }),
               times->end());
  std::sort(times->begin(), times->end());
  times->erase(std::unique(times->begin(), times->end()), times->end());
}

// Use the same absolute boundary for syncbases, the frame clock and sampling.
// Remove roundoff such as .1 + .2 only at a representable frame timestamp.
double ClockSum(double begin, double offset) {
  const double end = begin + offset;
  constexpr double kNanosPerSecond = 1e9;
  // Beyond 2^53 nanoseconds a double cannot distinguish adjacent ticks.
  if (std::abs(end) >= 0x1p53 / kNanosPerSecond)
    return end;
  const double frame = std::round(end * kNanosPerSecond) / kNanosPerSecond;
  const double tolerance =
      kClockRoundoff * std::max(std::abs(begin), std::abs(offset));
  return std::abs(frame - end) <= tolerance ? frame : end;
}

std::string MotionTransform(const MotionSample& sample,
                            const std::string& rotate) {
  std::ostringstream stream;
  stream << "translate(" << sample.point.x << " " << sample.point.y << ")";
  if (rotate == "auto" || rotate == "auto-reverse") {
    stream << " rotate("
           << sample.angle + (rotate == "auto-reverse" ? 180.0 : 0.0) << ")";
  } else if (!rotate.empty()) {
    char* end = nullptr;
    const double degrees = std::strtod(rotate.c_str(), &end);
    if (end != rotate.c_str() && !*end && std::isfinite(degrees)) {
      stream << " rotate(" << degrees << ")";
    }
  }
  return stream.str();
}

const SrSVGPath* MotionPathTarget(const IDMapper* ids,
                                  const std::string& href) {
  if (!ids || href.empty())
    return nullptr;
  auto it = ids->find(NormalizeHref(href));
  if (it == ids->end() || !it->second || it->second->Tag() != SrSVGTag::kPath)
    return nullptr;
  return static_cast<const SrSVGPath*>(it->second);
}

bool IsAnimationTag(SrSVGTag tag) {
  return tag == SrSVGTag::kAnimate || tag == SrSVGTag::kAnimateColor ||
         tag == SrSVGTag::kAnimateMotion ||
         tag == SrSVGTag::kAnimateTransform || tag == SrSVGTag::kSet;
}

bool SampleMotionValues(const std::vector<std::string>& values,
                        const std::vector<double>& key_times,
                        const std::vector<double>& key_splines,
                        std::string_view calc_mode,
                        const SrSVGAnimationSample& state,
                        MotionSample* sample) {
  if (!sample || values.empty()) {
    return false;
  }
  if (values.size() == 1) {
    const auto point = ParseNumberList(values.front());
    if (point.size() < 2) {
      return false;
    }
    sample->point = MotionPoint{point[0], point[1]};
    sample->angle = 0.0;
    return true;
  }
  const KeyedSegment segment =
      ResolveValueSegment(state, values, key_times, key_splines, calc_mode);
  const auto from = ParseNumberList(values[segment.from_index]);
  const auto to = ParseNumberList(values[segment.to_index]);
  if (from.size() < 2 || to.size() < 2) {
    return false;
  }
  sample->point =
      MotionPoint{from[0] + (to[0] - from[0]) * segment.local_progress,
                  from[1] + (to[1] - from[1]) * segment.local_progress};
  sample->angle = std::atan2(to[1] - from[1], to[0] - from[0]) * 180.0 / kPi;
  return true;
}

}  // namespace

bool SrSVGAnimationSample::ReachedKey(double key) const {
  // A completed simple duration contributes its final value. A partial
  // freeze keeps the key just inside the half-open play interval.
  if (progress == 1)
    return true;
  if (std::isinf(track->dur_))
    return key == 0;
  const double boundary = ClockSum(begin, (repeat_index + key) * track->dur_);
  return frozen ? time > boundary : time >= boundary;
}

const std::string& SrSVGAnimationContext::ResolveEndpoint(
    const std::string& value) const {
  if (current_color && value == "currentColor")
    return *current_color;
  if (inherited && value == "inherit")
    return *inherited;
  return value;
}

void SrSVGAnimation::Effect::Compose(const std::string& underlying,
                                     const SrSVGAnimationContext& context) {
  if (!additive || underlying.empty())
    return;
  if (transform) {
    value = underlying + " " + value;
    return;
  }
  auto result = color ? AddColor(underlying, value, 1)
                      : AddNumericValue(underlying, value, 1, context);
  if (!result.empty())
    value = std::move(result);
}

SrSVGAnimation::~SrSVGAnimation() {
  ResetCaches();
}

void SrSVGAnimation::ResetMotionPathCache() const {
  motion_path_cache_ = SrSVGMotionPathCache{};
}

void SrSVGAnimation::ResetPathDataCaches() const {
  for (auto& cache : path_pair_caches_) {
    release_serval_path(cache.from_path);
    release_serval_path(cache.to_path);
    cache.from_path = nullptr;
    cache.to_path = nullptr;
  }
  path_pair_caches_.clear();
  release_serval_path(interpolated_path_cache_);
  interpolated_path_cache_ = nullptr;
}

void SrSVGAnimation::ResetCaches() const {
  source_.reset();
  ResetMotionPathCache();
  ResetPathDataCaches();
}

bool SrSVGAnimation::EnsureMotionPathCacheForPathString(
    const std::string& path) const {
  if (path.empty()) {
    return false;
  }
  if (motion_path_cache_.source_path == nullptr &&
      motion_path_cache_.source_key == path) {
    return !motion_path_cache_.points.empty();
  }

  SrSVGMotionPathCache cache;
  cache.source_key = path;
  std::unique_ptr<SrPathData, decltype(&release_serval_path)> path_data(
      make_serval_path(path.c_str(), diagnostic_sink_), release_serval_path);
  if (!path_data)
    return false;
  return BuildMotionPathCache(std::move(cache), path_data.get());
}

bool SrSVGAnimation::EnsureMotionPathCacheForPathData(
    const std::string& source_key, const SrPathData* path_data) const {
  if (!path_data) {
    return false;
  }
  const uint64_t hash = HashPathData(path_data);
  if (motion_path_cache_.source_key == source_key &&
      motion_path_cache_.source_path == path_data &&
      motion_path_cache_.n_ops == path_data->n_ops &&
      motion_path_cache_.n_args == path_data->n_args &&
      motion_path_cache_.hash == hash) {
    return !motion_path_cache_.points.empty();
  }

  SrSVGMotionPathCache cache;
  cache.source_key = source_key;
  cache.source_path = path_data;
  cache.n_ops = path_data->n_ops;
  cache.n_args = path_data->n_args;
  cache.hash = hash;
  return BuildMotionPathCache(std::move(cache), path_data);
}

bool SrSVGAnimation::BuildMotionPathCache(SrSVGMotionPathCache cache,
                                          const SrPathData* path_data) const {
  // Discrete motion visits authored vertices. Flattening curves would
  // create extra stops whose timing depended on the tessellation density.
  const bool vertices_only =
      key_points_.empty() && EffectiveCalcMode() == "discrete";
  if (!BuildPolyline(path_data, vertices_only, cache))
    return false;
  motion_path_cache_ = std::move(cache);
  return true;
}

const SrSVGPathPairCache* SrSVGAnimation::EnsurePathPairCache(
    const std::string& from, const std::string& to) const {
  for (const auto& cache : path_pair_caches_) {
    if (cache.from == from && cache.to == to) {
      return &cache;
    }
  }

  // A to-only morph takes its start from the editable path. Keep only
  // the current pair on a cache miss. Explicit keyframes stay reusable.
  if (ValueSource() == Source::kTo)
    ResetPathDataCaches();

  SrSVGPathPairCache cache;
  cache.from = from;
  cache.to = to;
  std::unique_ptr<SrPathData, decltype(&release_serval_path)> from_path(
      make_serval_path(from.c_str(), diagnostic_sink_), release_serval_path);
  std::unique_ptr<SrPathData, decltype(&release_serval_path)> to_path(
      make_serval_path(to.c_str(), diagnostic_sink_), release_serval_path);
  if (!from_path || !to_path)
    return nullptr;
  cache.from_path = from_path.get();
  cache.to_path = to_path.get();
  cache.compatible = CompatiblePathData(cache.from_path, cache.to_path);
  path_pair_caches_.push_back(std::move(cache));
  from_path.release();
  to_path.release();
  return &path_pair_caches_.back();
}

const SrPathData* SrSVGAnimation::InterpolateCachedPathData(
    const std::string& from, const std::string& to, double progress,
    const SrPathData* sampled_path) const {
  // Keep the static endpoint cached. A preceding track supplies geometry
  // directly, without serializing and reparsing its changing coordinates.
  const auto* cache = EnsurePathPairCache(sampled_path ? to : from, to);
  if (!cache || !cache->compatible) {
    return nullptr;
  }
  if (!interpolated_path_cache_) {
    interpolated_path_cache_ =
        static_cast<SrPathData*>(SrSVGCalloc(1, sizeof(SrPathData)));
    if (!interpolated_path_cache_) {
      return nullptr;
    }
  }
  if (!WriteInterpolatedPathData(sampled_path ? sampled_path : cache->from_path,
                                 cache->to_path, progress,
                                 interpolated_path_cache_)) {
    return nullptr;
  }
  return interpolated_path_cache_;
}

const SrPathData* SrSVGAnimation::MakePathDataValue(
    const SrSVGAnimationSample& state, const std::string& underlying,
    std::string* fallback_value, const SrPathData* sampled_path) const {
  if (fallback_value) {
    fallback_value->clear();
  }

  const auto candidates = Keyframes(underlying, {});
  if (candidates.empty()) {
    return nullptr;
  }

  const KeyedSegment segment = ResolvePathSegment(
      state, candidates.size(), key_times_, key_splines_, EffectiveCalcMode());
  const std::string& from = candidates[segment.from_index];
  const std::string& to = candidates[segment.to_index];
  if (sampled_path && ValueSource() == Source::kTo && segment.from_index == 0) {
    if (segment.to_index == 0)
      return sampled_path;
    if (auto* path = InterpolateCachedPathData(from, to, segment.local_progress,
                                               sampled_path))
      return path;
    // Incompatible paths stay at the lower track until the endpoint.
    if (segment.local_progress < 1.0)
      return sampled_path;
  }
  const SrPathData* path_data =
      InterpolateCachedPathData(from, to, segment.local_progress);
  if (!path_data && fallback_value)
    *fallback_value = candidates[segment.PathIndex()];
  return path_data;
}

bool SrSVGAnimation::ParseAndSetAttribute(const char* name, const char* value) {
  return ParseAttribute(name, value, ParseMode::kXml);
}

bool SrSVGAnimation::ValidEndpoint(const std::string& value, bool delta,
                                   SrSVGParseError* error) const {
  if (Tag() == SrSVGTag::kAnimateTransform ||
      Tag() == SrSVGTag::kAnimateMotion) {
    const size_t count = ParseNumberList(value).size();
    if (Tag() == SrSVGTag::kAnimateMotion)
      return count == 2;
    return count == 1 || count == TransformArity(transform_type_);
  }
  if (delta && !attribute_name_.empty() && !CanAdd({}, value))
    return false;
  if (value_type_ == AnimationValueType::kColor) {
    ColorValue color;
    if (ParseColorValue(value, &color))
      return true;
  }
  return SrSVGNode::ValidAnimationValue(attribute_name_, value.c_str(), delta,
                                        error);
}

// An individually valid endpoint may have no zero or addition operation.
// Validate the effective pair before a batch can replace a working track.
bool SrSVGAnimation::CanAdd(const std::string& from,
                            const std::string& by) const {
  if (Tag() == SrSVGTag::kAnimateTransform || Tag() == SrSVGTag::kAnimateMotion)
    return true;  // ValidEndpoint checks the component counts.
  switch (value_type_) {
    case AnimationValueType::kDiscrete:
    case AnimationValueType::kPath:
      return false;
    case AnimationValueType::kFilterParameters:
    case AnimationValueType::kNumberList: {
      const auto count = ParseNumberList(by).size();
      return count > 0 &&
             (from.empty() || ParseNumberList(from).size() == count);
    }
    case AnimationValueType::kColor: {
      // ValidEndpoint checks the delta. The start must also resolve to RGB.
      ColorValue color;
      return from.empty() || from == "currentColor" || from == "inherit" ||
             ParseColorValue(from, &color);
    }
    case AnimationValueType::kScalar:
      return !ZeroValueFor(by).empty() &&
             (from.empty() || from == "inherit" || !ZeroValueFor(from).empty());
    case AnimationValueType::kFraction:
      return true;
  }
  return false;
}

void SrSVGAnimation::BindTarget(const SrSVGNodeBase* target) {
  // Property resolution depends on the target type, never its lifetime.
  const std::optional<SrSVGTag> tag =
      target ? std::make_optional(target->Tag()) : std::nullopt;
  if (target_tag_ != tag) {
    target_tag_ = tag;
    source_.reset();
  }
}

bool SrSVGAnimation::Stage(const SrSVGAnimation& track,
                           const Changes& changes) {
  static_cast<SrSVGAnimationDeclarations&>(*this) = track;
  authored_parent_ = track.authored_parent_;
  for (const auto& [key, value] : changes) {
    if (!ParseAttribute(key.c_str(), value ? value->c_str() : nullptr,
                        ParseMode::kBatch))
      return false;
  }
  return true;
}

bool SrSVGAnimation::ValidUpdate(const Changes& changes, bool valid_target,
                                 const IDMapper* ids) const {
  // Deletions must work even on a previously malformed XML track.
  if (std::all_of(changes.begin(), changes.end(),
                  [](const auto& change) { return !change.second; }))
    return true;
  const auto source = PrepareSource();
  if (!valid_target || !source.valid)
    return false;
  // Check the final binding and geometry declarations in this batch.
  // Unresolved references can acquire geometry in a subsequent edit.
  if (source.mode == Source::kMotionReference &&
      (changes.count("keyTimes") || changes.count("calcMode") ||
       changes.count("keyPoints")) &&
      MotionPathEnd(ids) == 0)
    return false;
  if (TargetAttributeName().empty())
    return true;
  // PrepareSource validates the effective values. Check newly assigned
  // fallbacks too, without revalidating stale, masked XML declarations.
  if ((!source.UsesFrom() && changes.count("from") && !from_.empty() &&
       !ValidEndpoint(from_)) ||
      (!source.UsesTo() && changes.count("to") && !to_.empty() &&
       !ValidEndpoint(to_)) ||
      (!source.UsesBy() && changes.count("by") && !by_.empty() &&
       !ValidEndpoint(by_, true)))
    return false;
  if (source.mode != Source::kValues && changes.count("values")) {
    for (const auto& value : values_)
      if (!ValidEndpoint(value))
        return false;
  }
  return true;
}

void SrSVGAnimation::Commit(SrSVGAnimation&& candidate) {
  static_cast<SrSVGAnimationDeclarations&>(*this) = std::move(candidate);
  ResetCaches();
  target_tag_ = candidate.target_tag_;
  source_ = std::move(candidate.source_);
}

bool SrSVGAnimation::ParseAttribute(const char* name, const char* value,
                                    ParseMode mode) {
  // A missing value removes the declaration. Empty strings still go through
  // the ordinary parser and cannot silently clear a working animation.
  const bool remove = value == nullptr;
  const bool live_edit = mode != ParseMode::kXml && !remove;
  if (remove)
    value = "";
  if (std::strcmp(name, "id") == 0) {
    if (remove)
      return false;
    id_ = value;
  } else if (std::strcmp(name, "attributeName") == 0) {
    // Both XML and live edits must keep identity changes in the DOM's ID map.
    if ((!remove && !*value) || !std::strcmp(value, "id") ||
        !std::strcmp(value, "style") ||
        (live_edit && !SrSVGNode::IsKnownAnimationAttribute(value)))
      return false;
    // SVGURIReference has one animated value. Only the base declarations
    // distinguish href from the deprecated xlink:href spelling.
    attribute_name_ = !strcmp(value, "xlink:href") ? "href" : value;
    if (Tag() != SrSVGTag::kAnimateMotion &&
        Tag() != SrSVGTag::kAnimateTransform)
      value_type_ = SrSVGNode::AnimationTypeFor(attribute_name_);
  } else if (std::strcmp(name, "href") == 0 ||
             std::strcmp(name, "xlink:href") == 0) {
    SetHref(name, remove ? nullptr : value);
  } else if (!strcmp(name, "from") || !strcmp(name, "to") ||
             !strcmp(name, "by")) {
    const bool delta = !strcmp(name, "by");
    if (live_edit && !*value)
      return false;
    const bool start = !strcmp(name, "from");
    auto& endpoint = delta ? by_ : start ? from_ : to_;
    endpoint = value;
  } else if (std::strcmp(name, "values") == 0) {
    auto parsed = remove ? std::vector<std::string>{} : ParseValues(value);
    if (live_edit && parsed.empty())
      return false;
    invalid_values_ = !remove && parsed.empty();
    values_ = std::move(parsed);
  } else if (!std::strcmp(name, "keyTimes") ||
             !std::strcmp(name, "keyPoints") ||
             !std::strcmp(name, "keySplines")) {
    const bool times = !std::strcmp(name, "keyTimes");
    const bool splines = !std::strcmp(name, "keySplines");
    auto parsed =
        remove ? std::vector<double>{} : ParseKeyList(value, splines ? 4 : 1);
    // XML attribute order is arbitrary. Keep validity with each declaration
    // until sampling, but never replace an existing list on a failed edit.
    const bool invalid =
        !remove && (parsed.empty() ||
                    (times && (parsed.front() != 0 ||
                               !std::is_sorted(parsed.begin(), parsed.end()))));
    if (invalid && live_edit)
      return false;
    if (times) {
      key_times_ = std::move(parsed);
      invalid_key_times_ = invalid;
    } else if (splines) {
      key_splines_ = std::move(parsed);
      invalid_key_splines_ = invalid;
    } else {
      key_points_ = std::move(parsed);
      invalid_key_points_ = invalid;
    }
  } else if (std::strcmp(name, "calcMode") == 0) {
    const std::string_view mode(value);
    if (live_edit && mode != "discrete" && mode != "linear" &&
        mode != "paced" && mode != "spline")
      return false;
    calc_mode_ = value;
  } else if (std::strcmp(name, "type") == 0) {
    const std::string_view type(value);
    if (live_edit && type != "translate" && type != "scale" &&
        type != "rotate" && type != "skewX" && type != "skewY")
      return false;
    transform_type_ = value;
  } else if (std::strcmp(name, "rotate") == 0) {
    if (live_edit && std::strcmp(value, "auto") &&
        std::strcmp(value, "auto-reverse")) {
      const char* cursor = value;
      float degrees;
      if (!SrSVGParseFloat(&cursor, &degrees) || *cursor)
        return false;
    }
    rotate_ = value;
  } else if (std::strcmp(name, "path") == 0) {
    if (live_edit && *value &&
        !SrSVGNode::ValidAnimationValue("d", value, false))
      return false;
    path_ = value;
  } else if (!std::strcmp(name, "begin") || !std::strcmp(name, "end")) {
    std::vector<BeginSpec> specs;
    if (!remove && !ParseTimeSpecList(value, specs) && live_edit)
      return false;
    if (!std::strcmp(name, "begin")) {
      has_begin_ = !remove;
      begin_specs_ = std::move(specs);
    } else {
      end_specs_ = std::move(specs);
    }
  } else if (!std::strcmp(name, "dur") || !std::strcmp(name, "repeatDur") ||
             !std::strcmp(name, "min") || !std::strcmp(name, "max")) {
    const bool indefinite = Trim(value) == "indefinite";
    const double parsed =
        remove || indefinite ? 0.0 : ParsePlainClockValue(value);
    const bool duration = !std::strcmp(name, "dur");
    if (!std::isfinite(parsed) || parsed < 0.0 ||
        (duration && !remove && !indefinite && parsed == 0)) {
      // A malformed XML duration must not become a valid indefinite one.
      if (duration && mode == ParseMode::kXml)
        dur_ = 0;
      return false;
    }
    if (duration) {
      dur_ = remove || indefinite ? kIndefinite : parsed;
    } else if (!std::strcmp(name, "repeatDur")) {
      if (remove)
        repeat_dur_.reset();
      else
        repeat_dur_ = indefinite ? kIndefinite : parsed;
    } else if (!std::strcmp(name, "min")) {
      if (indefinite)
        return false;
      min_ = parsed;
      has_min_ = !remove;
    } else {
      has_max_ = !remove && !indefinite;
      max_ = parsed;
    }
  } else if (std::strcmp(name, "repeatCount") == 0) {
    const bool indefinite = Trim(value) == "indefinite";
    double count = 0.0;
    if (!remove && !indefinite) {
      const char* cursor = value;
      SrSVGSkipSpaces(&cursor);
      if (!SrSVGParseNumber(&cursor, &count) || !std::isfinite(count) ||
          count <= 0.0)
        return false;
      SrSVGSkipSpaces(&cursor);
      if (*cursor)
        return false;
    }
    if (remove)
      repeat_count_.reset();
    else
      repeat_count_ = indefinite ? kIndefinite : count;
  } else if (std::strcmp(name, "fill") == 0) {
    if (live_edit && std::strcmp(value, "freeze") &&
        std::strcmp(value, "remove"))
      return false;
    freeze_ = std::strcmp(value, "freeze") == 0;
  } else if (std::strcmp(name, "restart") == 0) {
    if (std::strcmp(value, "never") == 0) {
      restart_ = Restart::kNever;
    } else if (std::strcmp(value, "whenNotActive") == 0) {
      restart_ = Restart::kWhenNotActive;
    } else if (!live_edit || !std::strcmp(value, "always")) {
      restart_ = Restart::kAlways;
    } else {
      return false;
    }
  } else if (std::strcmp(name, "additive") == 0) {
    if (live_edit && std::strcmp(value, "sum") && std::strcmp(value, "replace"))
      return false;
    additive_sum_ = std::strcmp(value, "sum") == 0;
  } else if (std::strcmp(name, "accumulate") == 0) {
    if (live_edit && std::strcmp(value, "sum") && std::strcmp(value, "none"))
      return false;
    accumulate_sum_ = std::strcmp(value, "sum") == 0;
  } else {
    return false;
  }
  if (mode != ParseMode::kBatch)
    ResetCaches();
  return true;
}

// Unlike graphics nodes, tracks do not have a presentation attribute map.
// Keep the fallback even when href is explicitly empty. nullptr removes it.
void SrSVGAnimation::SetHref(const char* name, const char* value) {
  if (!std::strcmp(name, "href")) {
    has_href_ = value != nullptr;
  } else {
    has_xlink_href_ = value != nullptr;
    xlink_href_ = value ? value : "";
    if (has_href_)
      return;
  }
  auto& effective = Tag() == SrSVGTag::kMPath ? path_href_ : target_href_;
  effective = has_href_ ? value : xlink_href_;
}

void SrSVGAnimation::AppendChild(SrSVGNodeBase* child) {
  if (!child || Tag() != SrSVGTag::kAnimateMotion ||
      child->Tag() != SrSVGTag::kMPath) {
    return;
  }
  const auto* mpath = static_cast<const SrSVGAnimation*>(child);
  ResetCaches();
  path_href_ = mpath->path_href_;
}

bool SrSVGAnimation::ParseTimeSpecList(const char* value,
                                       std::vector<BeginSpec>& specs) {
  // Keep usable entries when loading XML, but report any malformed item so
  // that a live edit can be rejected as a whole. Indefinite is a valid list.
  std::istringstream stream(value);
  std::string raw_part;
  bool valid = *value && value[std::strlen(value) - 1] != ';';
  while (std::getline(stream, raw_part, ';')) {
    const std::string part = Trim(raw_part);
    if (part == "indefinite") {
      specs.push_back(BeginSpec{BeginType::kStatic, "", kIndefinite});
      continue;
    }
    const double static_time = ParseClockOffset(part);
    if (std::isfinite(static_time)) {
      specs.push_back(BeginSpec{BeginType::kStatic, "", static_time});
      continue;
    }

    BeginType type = BeginType::kStatic;
    size_t marker = part.find(".begin");
    size_t marker_len = 6;
    if (marker != std::string::npos) {
      type = BeginType::kSyncBegin;
    } else {
      marker = part.find(".end");
      marker_len = 4;
      if (marker != std::string::npos) {
        type = BeginType::kSyncEnd;
      }
    }
    if (marker == std::string::npos || marker == 0) {
      valid = false;
      continue;
    }
    BeginSpec spec;
    spec.type = type;
    spec.sync_id = part.substr(0, marker);
    const std::string offset = Trim(part.substr(marker + marker_len));
    if (!offset.empty()) {
      const char sign = offset[0];
      if (sign != '+' && sign != '-') {
        valid = false;
        continue;
      }
      spec.offset = ParseClockOffset(offset);
      if (!std::isfinite(spec.offset)) {
        valid = false;
        continue;
      }
    }
    specs.push_back(std::move(spec));
  }
  return valid;
}

bool SrSVGAnimation::Evaluate(double seconds, const IDMapper* id_mapper,
                              const std::string& underlying, Effect* effect,
                              const SrSVGAnimationContext& context) const {
  if (!effect)
    return false;
  *effect = Effect{};
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
  try {
#endif
    Effect result;
    if (!EvaluateValue(seconds, id_mapper, underlying, &result, context))
      return false;
    *effect = std::move(result);
    return true;
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
  } catch (const std::bad_alloc&) {
    ResetCaches();
    return false;
  }
#endif
}

// Cache only the effective source and its dependencies. The values of
// inherited properties and currentColor are resolved separately per instance.
SrSVGAnimation::PreparedSource SrSVGAnimation::PrepareSource() const {
  if (source_)
    return source_->prepared;
  SrSVGParseError error{};
  std::vector<uint32_t> vertices;
  const auto source = ResolveSource(&error, vertices);
  PreparedSource result{source.value_or(Source::kNone), source.has_value()};
  if (error.code == SR_PARSE_OOM)
    return result;  // Retry transient geometry allocation failures.
  // A host can supply required declarations over several flushes. Validate
  // the available values now, but keep the track dormant until complete.
  if ((!key_points_.empty() && key_times_.empty()) ||
      (Tag() != SrSVGTag::kSet &&
       (dur_ <= 0 ||
        (EffectiveCalcMode() == "spline" && key_splines_.empty()))))
    result.mode = Source::kNone;
  if (target_tag_ && result.mode != Source::kNone)
    result.instance_dependent =
        SrSVGNode::IsInstanceProperty(*target_tag_, TargetAttributeName());
  if (Tag() != SrSVGTag::kSet) {
    // A to-animation already starts from the underlying value.
    result.additive = result.mode == Source::kBy ||
                      (additive_sum_ && result.mode != Source::kTo);
    auto observe = [&](const std::string& value) {
      result.needs_inherited |= value == "inherit";
      result.needs_color |= value == "currentColor";
    };
    if (result.mode == Source::kValues) {
      for (const auto& value : values_)
        observe(value);
    } else {
      if (result.UsesFrom())
        observe(from_);
      if (result.UsesTo())
        observe(to_);
      if (result.UsesBy())
        observe(by_);
    }
  }
  source_ = SourceCache{result, std::move(vertices)};
  return result;
}

std::optional<SrSVGAnimation::Source> SrSVGAnimation::ResolveSource(
    SrSVGParseError* error, std::vector<uint32_t>& path_vertices) const {
  const auto name = TargetAttributeName();
  if (name.empty())
    return Source::kNone;
  if (Tag() == SrSVGTag::kMPath ||
      (target_tag_ &&
       !SrSVGNode::IsKnownAnimationAttribute(name, target_tag_)) ||
      (Tag() == SrSVGTag::kAnimateTransform && name != "transform" &&
       name != "gradientTransform" && name != "patternTransform") ||
      !HasValidKeys())
    return std::nullopt;
  auto path_count = [&](const std::string& value) {
    SrPathData* path = nullptr;
    const auto count = SrSVGParsePath(value.data(), value.size(), &path, error)
                           ? MotionVertexCount(path)
                           : 0u;
    release_serval_path(path);
    return count;
  };
  if (Tag() == SrSVGTag::kAnimateMotion) {
    if (!path_href_.empty())
      return Source::kMotionReference;
    if (!path_.empty()) {
      if (!MatchesMotionKeys(path_count(path_)))
        return std::nullopt;
      return Source::kPath;
    }
  }
  // Only effective endpoints contribute topology. Count them during the
  // existing validation parse, once even when many mpaths share this path.
  auto valid = [&](const std::string& value) {
    if (name != "d")
      return ValidEndpoint(value, false, error);
    path_vertices.push_back(path_count(value));
    return path_vertices.back() != 0;
  };
  if (Tag() == SrSVGTag::kSet) {
    if (to_.empty() && values_.empty())
      return Source::kNone;
    if (!valid(to_.empty() ? values_.back() : to_))
      return std::nullopt;
    return to_.empty() ? Source::kValues : Source::kTo;
  }
  if (!values_.empty()) {
    for (const auto& v : values_) {
      if (!valid(v))
        return std::nullopt;
    }
    return Source::kValues;
  }
  // Select the effective mode once. Superseded declarations remain editable
  // but do not affect validation, composition, timing or interpolation.
  const bool has_from = !from_.empty();
  if (has_from && !valid(from_))
    return std::nullopt;
  if (!to_.empty()) {
    if (!valid(to_))
      return std::nullopt;
    return has_from ? Source::kFromTo : Source::kTo;
  }
  if (!by_.empty()) {
    if (!ValidEndpoint(by_, true, error))
      return std::nullopt;
    if (has_from && !CanAdd(from_, by_))
      return std::nullopt;
    return has_from ? Source::kFromBy : Source::kBy;
  }
  // Preserve the legacy constant from-only animation.
  return has_from && Tag() != SrSVGTag::kAnimateMotion ? Source::kFrom
                                                       : Source::kNone;
}

std::string SrSVGAnimation::TransformType() const {
  if (Tag() != SrSVGTag::kAnimateTransform)
    return {};
  return transform_type_.empty() ? "translate" : transform_type_;
}

std::string_view SrSVGAnimation::EffectiveCalcMode() const {
  // Key validation and sampling must agree on discrete timing. Motion and
  // animateTransform supply their own interpolation for transform values.
  if (value_type_ == AnimationValueType::kDiscrete &&
      Tag() != SrSVGTag::kAnimateMotion && Tag() != SrSVGTag::kAnimateTransform)
    return "discrete";
  if (!calc_mode_.empty())
    return calc_mode_;
  return Tag() == SrSVGTag::kAnimateMotion ? "paced" : "linear";
}

uint32_t SrSVGAnimation::MotionVertexCount(const SrPathData* path) {
  if (!path || !path->ops)
    return 0;
  uint32_t count = 0;
  for (uint32_t i = 0; i < path->n_ops; ++i)
    count += IsMotionVertex(*path, i);
  return count;
}

bool SrSVGAnimation::IsToOnlyPath() const {
  return Tag() != SrSVGTag::kSet && ValueSource() == Source::kTo;
}

uint32_t SrSVGAnimation::PathKeyVertices(size_t key) const {
  if (IsToOnlyPath())
    return key == 0 ? 0 : source_->path_vertices.front();
  return source_->path_vertices[key];
}

uint32_t SrSVGAnimation::PathKeyAt(const SrSVGAnimationSample& state) const {
  const size_t count = IsToOnlyPath() ? 2 : source_->path_vertices.size();
  return PathKeyVertices(ResolvePathSegment(state, count, key_times_,
                                            key_splines_, EffectiveCalcMode())
                             .PathIndex());
}

bool SrSVGAnimation::RequiresMotionVertices() const {
  return EffectiveCalcMode() == "discrete" && key_points_.empty() &&
         !key_times_.empty();
}

// Next change of vertex count *inside* the current play interval. Its end
// (including a frozen final key at 1) is a separate interval boundary.
double SrSVGAnimation::NextPathKey(const SrSVGAnimationSample& state) const {
  const size_t count = IsToOnlyPath() ? 2 : source_->path_vertices.size();
  if (state.frozen || !std::isfinite(dur_) || count < 2)
    return kIndefinite;
  const auto mode = EffectiveCalcMode();
  const std::vector<double> empty;
  const KeyTimes keys{mode == "paced" ? empty : key_times_, count,
                      mode == "discrete"};
  const auto first = keys.IndexAt(state);
  const auto current = PathKeyAt(state);
  size_t i = first;
  double repeat = static_cast<double>(state.repeat_index);
  for (size_t n = 0; n < count; ++n) {
    if (++i == count) {
      i = 0;
      ++repeat;
    }
    const double key = keys.At(i);
    if (key >= 1 || (i + 1 < count && keys.At(i + 1) == key) ||
        PathKeyVertices(i) == current)
      continue;
    const double time = ClockSum(state.begin, (repeat + key) * dur_);
    if (time > state.time)
      return time;
  }
  return kIndefinite;
}

bool SrSVGAnimation::MatchesMotionKeys(size_t vertices) const {
  return vertices &&
         (!RequiresMotionVertices() || key_times_.size() == vertices);
}

bool SrSVGAnimation::HasValidKeys() const {
  // keyPoints always needs a matching time for each point. In particular,
  // a malformed list must not be mistaken for an absent one in paced mode.
  const bool has_points = !key_points_.empty();
  if (invalid_key_points_ ||
      (has_points &&
       (key_points_.size() < 2 ||
        (!key_times_.empty() && key_points_.size() != key_times_.size()))))
    return false;
  if (Tag() == SrSVGTag::kSet)
    return !to_.empty() || !invalid_values_;
  const auto mode = EffectiveCalcMode();
  const bool motion_path = Tag() == SrSVGTag::kAnimateMotion &&
                           (!path_.empty() || !path_href_.empty());
  if (!motion_path && invalid_values_)
    return false;
  // Paced values derive times from distances. Linear paths without
  // keyPoints sample progress directly.
  if (!has_points && (mode == "paced" || (motion_path && mode == "linear")))
    return true;
  if (invalid_key_times_ ||
      (!key_times_.empty() && mode != "discrete" && key_times_.back() != 1))
    return false;
  // Discrete paths validate the count against the actual path geometry.
  if (motion_path && !has_points && mode == "discrete")
    return true;
  // A host may supply timing before the first value list. Check the size
  // once there is a value source to match it against.
  if (!motion_path && values_.empty() && from_.empty() && to_.empty() &&
      by_.empty())
    return true;
  // Without keyPoints the spline intervals select curves on the same path.
  size_t count = values_.empty() ? 2 : values_.size();
  if (motion_path)
    count = has_points ? key_points_.size()
                       : std::max<size_t>(2, key_times_.size());
  if (!key_times_.empty() && key_times_.size() != count)
    return false;
  return mode != "spline" ||
         (!invalid_key_splines_ &&
          (key_splines_.empty() || key_splines_.size() / 4 == count - 1));
}

bool SrSVGAnimation::EvaluateValue(double seconds, const IDMapper* id_mapper,
                                   const std::string& underlying,
                                   Effect* effect,
                                   const SrSVGAnimationContext& context) const {
  const auto prepared = PrepareSource();
  const auto source = prepared.mode;
  if (!effect || !std::isfinite(seconds) || source == Source::kNone) {
    return false;
  }
  SrSVGAnimationSample local;
  if (!context.timing && !ActiveStateAt(seconds, id_mapper, &local)) {
    return false;
  }
  const auto& state = context.timing ? *context.timing : local;

  // A to-only animation already interpolates from the underlying value.
  const double repeats =
      accumulate_sum_ && source != Source::kTo && source != Source::kFrom
          ? static_cast<double>(state.repeat_index)
          : 0;
  if (Tag() == SrSVGTag::kAnimateMotion) {
    bool has_cached_path = false;
    const bool has_mpath = source == Source::kMotionReference;
    const bool has_path = source == Source::kPath;
    if (has_mpath) {
      if (auto* path = MotionPathTarget(id_mapper, path_href_)) {
        has_cached_path = EnsureMotionPathCacheForPathData(
            NormalizeHref(path_href_), path->path_data());
      }
    } else if (has_path) {
      has_cached_path = EnsureMotionPathCacheForPathString(path_);
    }
    if ((has_path || has_mpath) && !has_cached_path)
      return false;
    const auto mode = EffectiveCalcMode();
    const auto motion_values = has_cached_path ? std::vector<std::string>{}
                                               : Keyframes(underlying, context);
    auto sample_at = [&](const SrSVGAnimationSample& position,
                         MotionSample* result) {
      if (!has_cached_path)
        return SampleMotionValues(motion_values, key_times_, key_splines_, mode,
                                  position, result);
      double progress = position.progress;
      if (!key_points_.empty()) {
        const auto segment = ResolveKeyedSegment(
            position, key_points_.size(), key_times_, key_splines_, mode);
        const double from = key_points_[segment.from_index];
        const double to = key_points_[segment.to_index];
        progress = from + (to - from) * segment.local_progress;
      } else if (mode == "discrete") {
        const auto& points = motion_path_cache_.points;
        const KeyTimes keys{key_times_, points.size(), true};
        // A referenced path may have been edited since validation.
        if (!MatchesMotionKeys(keys.count))
          return false;
        result->point = points[keys.IndexAt(position)];
        result->angle = 0;
        return true;
      } else if (mode == "spline" && !key_times_.empty()) {
        // Without keyPoints, Chrome uses keyTimes to select the curve and
        // applies it to progress along the entire path.
        const KeyTimes keys{key_times_, key_times_.size(), false};
        progress =
            ApplyKeySpline(progress, key_splines_, keys.IndexAt(position));
      }
      return SampleMotionPathCache(motion_path_cache_, progress, result);
    };
    MotionSample sample;
    if (!sample_at(state, &sample))
      return false;
    if (repeats > 0) {
      MotionSample end;
      auto endpoint = state;
      endpoint.progress = 1;
      if (!sample_at(endpoint, &end))
        return false;
      sample.point.x += repeats * end.point.x;
      sample.point.y += repeats * end.point.y;
    }
    effect->attribute = "transform";
    effect->value = MotionTransform(sample, rotate_);
    effect->additive = prepared.additive;
    effect->motion = true;
    effect->transform = true;
    return true;
  }

  effect->attribute = TargetAttributeName();
  if (effect->attribute.empty()) {
    return false;
  }
  if (effect->attribute == "d" && Tag() != SrSVGTag::kSet) {
    effect->path_data =
        MakePathDataValue(state, underlying, &effect->value, context.path);
  } else {
    effect->value = MakeValue(state, repeats, underlying, context);
    // Discrete values, set and the frozen endpoint bypass interpolation.
    // SMIL has historically accepted mixed-case color literals even though
    // presentation attributes use the case-sensitive XML paint parser.
    if (value_type_ == AnimationValueType::kColor &&
        !IsValidPaintDeclaration(effect->attribute, effect->value.c_str())) {
      ColorValue color;
      if (ParseColorValue(effect->value, &color))
        effect->value = FormatColorValue(color);
    }
  }
  effect->color = value_type_ == AnimationValueType::kColor;
  effect->additive = prepared.additive;
  effect->transform = Tag() == SrSVGTag::kAnimateTransform;
  if (!effect->path_data &&
      (effect->attribute == "d" || effect->transform ||
       effect->attribute == "stroke-dashoffset" ||
       value_type_ == AnimationValueType::kNumberList) &&
      !SrSVGNode::ValidAnimationValue(effect->attribute, effect->value.c_str(),
                                      effect->additive))
    return false;
  return effect->path_data || !effect->value.empty();
}

// Resolve the underlying value and inherited colors per instance.
std::vector<std::string> SrSVGAnimation::Keyframes(
    const std::string& underlying, const SrSVGAnimationContext& context) const {
  const auto mode = ValueSource();
  const bool motion = Tag() == SrSVGTag::kAnimateMotion;
  const auto type = TransformType();
  auto endpoint = [&](const std::string& value) {
    return context.ResolveEndpoint(value);
  };
  if (mode == Source::kValues) {
    if (!context.current_color && !context.inherited)
      return values_;
    std::vector<std::string> frames;
    frames.reserve(values_.size());
    for (const auto& value : values_)
      frames.push_back(endpoint(value));
    return frames;
  }
  if (mode == Source::kFromTo)
    return {endpoint(from_), endpoint(to_)};
  if (mode == Source::kFrom)
    return {endpoint(from_)};
  if (mode == Source::kTo) {
    if (motion)
      return {"0 0", to_};
    auto to = endpoint(to_);
    if (type.empty())
      return {underlying.empty() ? to : underlying, to};
    auto from = ResolveUnderlyingTransformValue(type, underlying);
    if (from.empty())
      from = DefaultTransformFromValue(type, ParseNumberList(to));
    return {from, to};
  }
  if (mode != Source::kFromBy && mode != Source::kBy)
    return {};
  auto by = endpoint(by_);
  // Interpolate the delta before adding it. Clamping the summed endpoint
  // here would slow down any channel that saturates before the final frame.
  if (value_type_ == AnimationValueType::kColor)
    return {"black", by};
  if (mode == Source::kBy) {
    auto zero = !type.empty()
                    ? DefaultTransformFromValue(type, ParseNumberList(by))
                    : ZeroValueFor(by);
    if (zero.empty())
      return {};
    return {zero, by};
  }
  auto from = endpoint(from_);
  auto to = AddNumericValue(from, by, 1, context, type);
  if (to.empty())
    return {};
  return {from, to};
}

std::string SrSVGAnimation::MakeValue(
    const SrSVGAnimationSample& state, double repeats,
    const std::string& underlying, const SrSVGAnimationContext& context) const {
  if (Tag() == SrSVGTag::kSet)
    return ValueSource() == Source::kTo ? to_ : values_.back();

  auto candidates = Keyframes(underlying, context);
  if (candidates.empty())
    return "";
  const auto calc_mode = EffectiveCalcMode();
  const auto transform = TransformType();
  const bool color = value_type_ == AnimationValueType::kColor;
  const KeyedSegment segment =
      ResolveValueSegment(state, candidates, key_times_, key_splines_,
                          calc_mode, transform, context);
  std::string value = candidates[segment.from_index];
  if (segment.from_index != segment.to_index) {
    if (!transform.empty() || color ||
        value_type_ == AnimationValueType::kNumberList) {
      const auto& from = candidates[segment.from_index];
      const auto& to = candidates[segment.to_index];
      value = color ? InterpolateColor(from, to, segment.local_progress)
                    : InterpolateNumberList(from, to, segment.local_progress,
                                            transform);
      if (value.empty()) {
        value = segment.local_progress < 1.0 ? candidates[segment.from_index]
                                             : candidates[segment.to_index];
      }
    } else {
      value = InterpolateScalar(candidates[segment.from_index],
                                candidates[segment.to_index],
                                segment.local_progress, context);
    }
  }
  if (color && ValueSource() == Source::kFromBy) {
    // Color keyframes interpolate the delta to avoid clamping too early.
    const auto& from = context.ResolveEndpoint(from_);
    value = AddColor(from, value, 1);
    if (repeats > 0)
      candidates.back() = AddColor(from, candidates.back(), 1);
  }
  if (repeats > 0 &&
      (value_type_ != AnimationValueType::kDiscrete || !transform.empty())) {
    // Each completed iteration contributes its final value, including from.
    auto accumulated = color ? AddColor(value, candidates.back(), repeats)
                             : AddNumericValue(value, candidates.back(),
                                               repeats, context, transform);
    if (!accumulated.empty())
      value = std::move(accumulated);
  }
  if (!transform.empty())
    return WrapTransform(transform, value);
  return value;
}

std::vector<double> SrSVGAnimation::ResolvedTimeSpecSeconds(
    TimeList list, const IDMapper* id_mapper, const Syncbase* parent) const {
  if (list == TimeList::kBegin && !has_begin_)
    return {0.0};
  const auto& specs = list == TimeList::kBegin ? begin_specs_ : end_specs_;
  if (specs.empty())
    return {};
  // An end can depend on this track's own begin, directly or via another
  // track. Keep the static constraints while that end is still unresolved.
  const auto* resolving_end = list == TimeList::kEnd ? this : nullptr;
  int depth = 0;
  for (auto* edge = parent; edge; edge = edge->parent) {
    if (++depth >= kMaxSyncDepth ||
        (resolving_end && edge->resolving_end == this)) {
      id_mapper = nullptr;
      break;
    }
  }
  std::vector<double> resolved;
  for (const auto& spec : specs) {
    if (spec.type == BeginType::kStatic) {
      resolved.push_back(ClockSum(0, spec.offset));
      continue;
    }
    if (!id_mapper || spec.sync_id.empty()) {
      continue;
    }
    const auto it = id_mapper->find(spec.sync_id);
    if (it == id_mapper->end() || !it->second ||
        !IsAnimationTag(it->second->Tag())) {
      continue;
    }
    const auto* sync_animation = static_cast<const SrSVGAnimation*>(it->second);
    // A negative offset can depend on an interval ending after this sample.
    const Syncbase sync{spec, resolved, parent, resolving_end};
    sync_animation->ResolveIntervals(id_mapper, kIndefinite, &sync);
  }
  SortAndUniqueTimes(&resolved);
  return resolved;
}

double SrSVGAnimation::RepeatingDuration() const {
  const double simple = dur_ > 0 ? dur_ : kIndefinite;
  if (!repeat_count_ && !repeat_dur_)
    return simple;
  // With either repeat attribute present, each omitted limit is unbounded.
  return std::min(simple * repeat_count_.value_or(kIndefinite),
                  repeat_dur_.value_or(kIndefinite));
}

double SrSVGAnimation::LastChangeSeconds(const IDMapper* id_mapper) const {
  const auto source = ValueSource();
  if (source == Source::kNone)
    return 0;
  const auto intervals = ResolveIntervals(id_mapper, kIndefinite);
  if (source != Source::kMotionReference)
    return intervals.last_change;
  return std::min(intervals.last_change, MotionPathEnd(id_mapper).value_or(0));
}

bool SrSVGAnimation::VisibleMotionKeys(
    const std::vector<SrSVGAnimation*>& tracks, const IDMapper* ids,
    uint32_t base, double begin, double end) const {
  // Between accepted starts/ends only a topology key can change the answer.
  // Reuse frame composition order; a replacing layer discards lower events.
  constexpr size_t kMaxMixedPeriodSteps = 1024;
  double time = begin;
  for (size_t steps = 0; time < end; ++steps) {
    auto vertices = base;
    // A quick inventory for this window, not sufficient to authorize an edit.
    // The active layers don't change, so scan their endpoint lists only once.
    bool possible = steps || MatchesMotionKeys(base);
    double next = kIndefinite, period = 0;
    ForEachSample(
        tracks, time, ids,
        [](const auto* track) {
          return track->TargetAttributeName() == "d" ? 0 : -1;
        },
        [&](const SrSVGAnimationSample& state) {
          const auto* track = state.track;
          const auto key = track->PathKeyAt(state);
          const auto change = track->NextPathKey(state);
          if (!track->IsToOnlyPath() || (key && std::isinf(change))) {
            next = kIndefinite;
            period = 0;
            possible = steps != 0;
          }
          const auto& counts = track->source_->path_vertices;
          if (key || !vertices)
            vertices = key ? key : counts.front();
          possible |= MatchesMotionKeys(vertices);
          if (!std::isfinite(change))
            return;
          if (!possible)
            possible = std::find(counts.begin(), counts.end(),
                                 key_times_.size()) != counts.end();
          if (!period)
            period = track->dur_;
          else if (period != track->dur_)
            period = kIndefinite;
          next = std::min(next, change);
        });
    if (MatchesMotionKeys(vertices))
      return true;
    if (!possible || next >= end)
      return false;
    // With one simple duration, later repeats cannot introduce new topology.
    if (std::isfinite(period) && next >= ClockSum(begin, period))
      return false;
    // Different-period to-only layers may realign arbitrarily far in the
    // future. Don't walk an unbounded timeline or reject a potentially valid
    // edit; frame sampling still checks the actual vertex count.
    if (!std::isfinite(period) && steps >= kMaxMixedPeriodSteps)
      return true;
    time = next;
  }
  return false;
}

std::optional<double> SrSVGAnimation::MotionPathEnd(const IDMapper* ids) const {
  const auto* path = MotionPathTarget(ids, path_href_);
  if (!path)
    return std::nullopt;
  const bool keyed = RequiresMotionVertices();
  if (path->path_data() && !keyed)
    return kIndefinite;
  const auto vertices = MotionVertexCount(path->path_data());
  bool possible = MatchesMotionKeys(vertices);
  double available = 0;
  std::vector<double> boundaries;
  for (const auto* track : path->animations_) {
    if (track->TargetAttributeName() != "d" ||
        track->ValueSource() == Source::kNone)
      continue;
    const auto intervals = track->ResolveIntervals(
        ids, kIndefinite, nullptr, keyed ? &boundaries : nullptr);
    if (intervals.available_until <= 0)
      continue;
    available = std::max(available, intervals.available_until);
    const auto& counts = track->source_->path_vertices;
    possible |= std::any_of(counts.begin(), counts.end(),
                            [&](auto n) { return MatchesMotionKeys(n); });
  }
  if (!available && !path->path_data())
    return std::nullopt;  // Unbound geometry remains editable.
  if (!possible)
    return 0;
  if (!keyed)
    return available;
  if (!available)
    return kIndefinite;
  // Partition at both geometry and motion interval boundaries: matching
  // geometry in a gap between restarts cannot authorize the edit. A frozen
  // motion still samples its referenced path after its play duration.
  ResolveIntervals(ids, kIndefinite, nullptr, &boundaries);
  boundaries.push_back(0);
  SortAndUniqueTimes(&boundaries);
  double end = kIndefinite;
  for (auto it = boundaries.rbegin(); it != boundaries.rend(); ++it) {
    SrSVGAnimationSample motion;
    if (ActiveStateAt(*it, ids, &motion) &&
        VisibleMotionKeys(path->animations_, ids, vertices, *it, end))
      return end;
    end = *it;
  }
  return 0;
}

SrSVGAnimation::Intervals SrSVGAnimation::ResolveIntervals(
    const IDMapper* id_mapper, double until, const Syncbase* sync,
    std::vector<double>* boundaries) const {
  Intervals result;
  const double repeating = RepeatingDuration();
  if (repeating <= 0)
    return result;
  const auto begins =
      ResolvedTimeSpecSeconds(TimeList::kBegin, id_mapper, sync);
  if (begins.empty())
    return result;
  const auto ends = ResolvedTimeSpecSeconds(TimeList::kEnd, id_mapper, sync);
  const bool valid_bounds = !has_min_ || !has_max_ || min_ <= max_;
  double active_end = 0;
  // Accept the next interval before publishing the previous end. A restart
  // can cut a finite or indefinite interval short.
  auto finish = [&](double next_begin) {
    if (result.play_duration <= 0)
      return;
    const double end = std::min(active_end, next_begin);
    if (boundaries) {
      if (result.begin >= 0)
        boundaries->push_back(result.begin);
      const double play_end = std::min(result.play_end, next_begin);
      if (play_end >= 0 && std::isfinite(play_end))
        boundaries->push_back(play_end);
    }
    if (sync) {
      const double time =
          sync->spec.type == BeginType::kSyncBegin ? result.begin : end;
      if (std::isfinite(time))
        sync->times.push_back(ClockSum(time, sync->spec.offset));
    }
    // A constant effect needs a frame at its start and at a finite end.
    // An indefinitely repeated finite duration still advances every frame.
    const bool constant =
        (Tag() == SrSVGTag::kSet || std::isinf(dur_)) && std::isinf(active_end);
    result.last_change =
        std::max(result.last_change, constant ? result.begin : end);
    result.available_until =
        freeze_ ? kIndefinite : std::min(result.play_end, next_begin);
  };
  auto next_end = ends.begin();
  for (double begin : begins) {
    if (!std::isfinite(begin) || begin > until)
      break;
    if (result.play_duration > 0) {
      if (restart_ == Restart::kNever)
        break;
      if (restart_ == Restart::kWhenNotActive && begin < active_end)
        continue;
    }
    double duration = repeating;
    if (!ends.empty()) {
      // Starts are sorted. Skip expired ends and an end already used by
      // the previous interval at this exact restart boundary.
      const bool at_previous_end =
          result.play_duration > 0 && active_end == begin;
      while (next_end != ends.end() &&
             (*next_end < begin || (at_previous_end && *next_end == begin)))
        ++next_end;
      if (next_end == ends.end())
        break;
      duration = std::min(duration, *next_end - begin);
    }
    if (valid_bounds && has_min_)
      duration = std::max(duration, min_);
    if (valid_bounds && has_max_)
      duration = std::min(duration, max_);
    if (duration <= 0)
      continue;
    finish(begin);
    result.begin = begin;
    // min extends the active interval for restart and syncbase timing.
    // After the last repeat, fill determines what remains visible.
    active_end = ClockSum(begin, duration);
    result.play_duration = std::min(duration, repeating);
    result.play_end =
        duration > repeating ? ClockSum(begin, repeating) : active_end;
  }
  finish(kIndefinite);
  return result;
}

bool SrSVGAnimation::ActiveStateAt(double seconds, const IDMapper* id_mapper,
                                   SrSVGAnimationSample* state) const {
  if (!std::isfinite(seconds))
    return false;
  const auto interval = ResolveIntervals(id_mapper, seconds);
  if (interval.play_duration <= 0 || seconds < interval.begin)
    return false;
  const bool finished = seconds >= interval.play_end;
  if (finished && !freeze_)
    return false;
  state->track = this;
  state->begin = interval.begin;
  state->frozen = finished;
  state->time = finished ? interval.play_end : seconds;
  if (Tag() == SrSVGTag::kSet) {
    state->progress = 1;
    return true;
  }
  if (dur_ <= 0)
    return false;
  if (std::isinf(dur_)) {
    state->progress = 0;
    return true;
  }
  const double elapsed =
      finished ? interval.play_duration : seconds - interval.begin;
  const double iterations = elapsed / dur_;
  if (!std::isfinite(iterations) || iterations >= std::ldexp(1.0, 64))
    return false;
  if (finished || interval.play_duration > dur_) {
    // At a repeat boundary, playback starts the next iteration but a frozen
    // animation keeps the preceding iteration's last frame. Compare absolute
    // times because subtracting a delayed begin can lose precision.
    const double whole = std::round(iterations);
    const double tolerance = std::min(1e-9, kClockRoundoff * whole);
    if (whole > 0 &&
        (state->time == ClockSum(interval.begin, whole * dur_) ||
         (finished && std::abs(iterations - whole) <= tolerance))) {
      state->repeat_index = static_cast<uint64_t>(whole) - (finished ? 1 : 0);
      state->progress = finished ? 1 : 0;
      return true;
    }
  }
  state->repeat_index = static_cast<uint64_t>(iterations);
  state->progress = iterations - std::floor(iterations);
  return true;
}

void SrSVGAnimation::OrderSamples(std::vector<SrSVGAnimationSample>& samples,
                                  const IDMapper* ids) {
  // Attribute dependencies come first. Within each pass the most recently
  // begun interval composes last. Binding already provides document order.
  auto before = [](const auto& a, const auto& b) {
    return a.pass != b.pass ? a.pass < b.pass : a.begin < b.begin;
  };
  if (!std::is_sorted(samples.begin(), samples.end(), before))
    std::stable_sort(samples.begin(), samples.end(), before);
  if (!ids)
    return;

  // Equal starts have one exception to document order: a syncbase precedes
  // its dependent. Resolve those edges separately, since a partial order is
  // not a valid comparator for stable_sort.
  for (auto first = samples.begin(); first != samples.end();) {
    auto last = first + 1;
    while (last != samples.end() && !before(*first, *last))
      ++last;
    if (last - first > 1)
      OrderSimultaneous(&*first, last - first, *ids);
    first = last;
  }
}

void SrSVGAnimation::OrderSimultaneous(SrSVGAnimationSample* group,
                                       size_t count, const IDMapper& ids) {
  // A sync chain can cross targets or unbound timing elements. Only order
  // tracks that actually compete for the same attribute on this target.
  std::unordered_map<const SrSVGAnimation*, std::vector<size_t>> dependents;
  for (size_t i = count; i-- > 0;) {
    const auto* dependent = group[i].track;
    if (!dependent->has_begin_)
      continue;
    std::unordered_set<const SrSVGAnimation*> visited;
    auto collect = [&](auto&& self, const SrSVGAnimation* track,
                       int depth) -> void {
      if (depth >= kMaxSyncDepth)
        return;
      for (const auto& spec : track->begin_specs_) {
        if (spec.type != BeginType::kSyncBegin || spec.offset != 0)
          continue;
        auto it = ids.find(spec.sync_id);
        if (it == ids.end() || !it->second ||
            !IsAnimationTag(it->second->Tag()))
          continue;
        const auto* base = static_cast<const SrSVGAnimation*>(it->second);
        if (!visited.insert(base).second)
          continue;
        if (base->TargetAttributeName() == dependent->TargetAttributeName())
          dependents[base].push_back(i);
        self(self, base, depth + 1);
      }
    };
    collect(collect, dependent, 0);
  }
  if (dependents.empty())
    return;
  // Fill from the highest priority down. Visit each interval once, even
  // when multiple begin specs form a diamond or a cycle.
  std::vector<SrSVGAnimationSample> ordered(count);
  size_t out = count;
  auto emit = [&](auto&& self, size_t index, int depth) -> void {
    const auto sample = group[index];
    if (!sample.track)
      return;
    group[index].track = nullptr;
    auto it = dependents.find(sample.track);
    if (depth < kMaxSyncDepth && it != dependents.end())
      for (size_t child : it->second)
        self(self, child, depth + 1);
    ordered[--out] = sample;
  };
  for (size_t i = count; i-- > 0;)
    emit(emit, i, 0);
  std::copy(ordered.begin(), ordered.end(), group);
}

}  // namespace element
}  // namespace svg
}  // namespace serval
