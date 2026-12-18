// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "element/SrSVGAnimation.h"

#include <algorithm>
#include <cctype>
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
#include <utility>

#include "element/SrSVGPath.h"
#include "parser/SrSVGMemory.h"
#include "utils/SrSVGNumber.h"

namespace serval {
namespace svg {
namespace element {

namespace {

constexpr double kIndefinite = std::numeric_limits<double>::infinity();
constexpr double kPi = 3.14159265358979323846;

struct MotionPoint {
  double x{0.0};
  double y{0.0};
};

struct MotionSample {
  MotionPoint point;
  double angle{0.0};
};

std::string Trim(const std::string& value) {
  size_t begin = 0;
  while (begin < value.size() &&
         std::isspace(static_cast<unsigned char>(value[begin]))) {
    ++begin;
  }
  size_t end = value.size();
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(value[end - 1]))) {
    --end;
  }
  return value.substr(begin, end - begin);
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

bool IsFractionAttribute(std::string_view name) {
  return name == "fill-opacity" || name == "stroke-opacity" ||
         name == "opacity" || name == "stop-opacity" ||
         name == "flood-opacity" || name == "offset";
}

bool IsLengthAttribute(std::string_view name) {
  return name == "x" || name == "y" || name == "cx" || name == "cy" ||
         name == "x1" || name == "x2" || name == "y1" || name == "y2" ||
         name == "fx" || name == "fy" || name == "r" || name == "rx" ||
         name == "ry" || name == "width" || name == "height" ||
         name == "stroke-width" || name == "stroke-dashoffset" ||
         name == "font-size";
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

std::vector<double> ParseNumberList(const std::string& value);

bool ParseColorValue(const std::string& value, ColorValue* color) {
  const std::string trimmed = Trim(value);
  if (!color || trimmed.empty()) {
    return false;
  }
  std::string lowercase = trimmed;
  std::transform(
      lowercase.begin(), lowercase.end(), lowercase.begin(),
      [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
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
  return lowercase != trimmed && lowercase != "currentcolor" &&
         parse(lowercase, color);
}

std::string FormatColorValue(const ColorValue& color) {
  std::ostringstream stream;
  stream << "rgba(" << ClampByte(color.r) << "," << ClampByte(color.g) << ","
         << ClampByte(color.b) << "," << (ClampByte(color.a) / 255.0) << ")";
  return stream.str();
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

bool ResolveLengthPair(const std::string& from, const std::string& to,
                       const SrSVGAnimationContext& context, float& start,
                       float& end) {
  SrSVGLength a, b;
  return context.lengths && parse_serval_length(from.c_str(), &a) &&
         parse_serval_length(to.c_str(), &b) &&
         resolve_serval_length(&a, context.lengths, context.axis, &start) &&
         resolve_serval_length(&b, context.lengths, context.axis, &end);
}

std::string InterpolateScalar(const std::string& attribute,
                              const std::string& from, const std::string& to,
                              double progress,
                              const SrSVGAnimationContext& context) {
  const std::string color = InterpolateColor(from, to, progress);
  if (!color.empty()) {
    return color;
  }
  double from_number = 0.0;
  double to_number = 0.0;
  const char* from_suffix =
      SrSVGParseNumberWithSuffix(from.c_str(), &from_number, nullptr);
  const char* to_suffix =
      SrSVGParseNumberWithSuffix(to.c_str(), &to_number, nullptr);
  if (!from_suffix || !to_suffix)
    return progress < 1.0 ? from : to;
  // Some underlying lengths are only known after layout, in user units.
  float start, end;
  if (from_suffix != to_suffix &&
      ResolveLengthPair(from, to, context, start, end))
    return FormatNumber(start + (static_cast<double>(end) - start) * progress);
  // Bounding-box gradient coordinates and opacity both accept fractions.
  if (from_suffix != to_suffix && context.fraction) {
    if (*from_suffix == '%' && !*to_suffix) {
      from_number /= 100;
      from_suffix = to_suffix;
    } else if (*to_suffix == '%' && !*from_suffix) {
      to_number /= 100;
      to_suffix = from_suffix;
    }
  }
  // SVG user units and px resolve to the same length.
  if (attribute == "stroke-width" || attribute == "font-size" ||
      attribute == "stroke-dashoffset") {
    if (!*from_suffix && !std::strcmp(to_suffix, "px"))
      from_suffix = to_suffix;
    if (!*to_suffix && !std::strcmp(from_suffix, "px"))
      to_suffix = from_suffix;
  }
  // A unitless zero, including a missing geometry attribute's initial value,
  // can be expressed in the other endpoint's unit without a viewport.
  if (from_number == 0 && !*from_suffix)
    from_suffix = to_suffix;
  if (to_number == 0 && !*to_suffix)
    to_suffix = from_suffix;
  if (from_suffix != to_suffix)
    return progress < 1.0 ? from : to;
  return FormatNumber(from_number + (to_number - from_number) * progress) +
         from_suffix;
}

std::vector<double> ParseNumberList(const std::string& value) {
  std::vector<double> numbers;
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
                         std::vector<double>* to_numbers) {
  if (!from_numbers || !to_numbers) {
    return false;
  }
  *from_numbers = ParseNumberList(from);
  *to_numbers = ParseNumberList(to);
  return !from_numbers->empty() && from_numbers->size() == to_numbers->size();
}

std::string InterpolateNumberList(const std::string& from,
                                  const std::string& to, double progress) {
  std::vector<double> from_numbers;
  std::vector<double> to_numbers;
  if (!SameSizeNumberLists(from, to, &from_numbers, &to_numbers)) {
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

std::string SerializeInterpolatedPath(const SrPathData* from,
                                      const SrPathData* to, double progress) {
  if (!CompatiblePathData(from, to) ||
      !FiniteInterpolatedPath(from, to, progress)) {
    return "";
  }
  std::ostringstream stream;
  uint32_t arg_index = 0;
  auto value_at = [&](uint32_t index) {
    return InterpolatedPathArg(from, to, index, progress);
  };
  for (uint32_t i = 0; i < from->n_ops; ++i) {
    if (i != 0) {
      stream << " ";
    }
    switch (from->ops[i]) {
      case SPO_MOVE_TO:
        stream << "M " << value_at(arg_index) << " " << value_at(arg_index + 1);
        break;
      case SPO_LINE_TO:
        stream << "L " << value_at(arg_index) << " " << value_at(arg_index + 1);
        break;
      case SPO_CUBIC_BEZ:
        stream << "C " << value_at(arg_index) << " " << value_at(arg_index + 1)
               << " " << value_at(arg_index + 2) << " "
               << value_at(arg_index + 3) << " " << value_at(arg_index + 4)
               << " " << value_at(arg_index + 5);
        break;
      case SPO_QUAD_ARC:
        stream << "Q " << value_at(arg_index) << " " << value_at(arg_index + 1)
               << " " << value_at(arg_index + 2) << " "
               << value_at(arg_index + 3);
        break;
      case SPO_ELLIPTICAL_ARC:
        stream << "A " << value_at(arg_index + 2) << " "
               << value_at(arg_index + 3) << " " << value_at(arg_index + 4)
               << " " << static_cast<int>(std::round(from->args[arg_index + 5]))
               << " " << static_cast<int>(std::round(from->args[arg_index + 6]))
               << " " << value_at(arg_index + 7) << " "
               << value_at(arg_index + 8);
        break;
      case SPO_CLOSE:
        stream << "Z";
        break;
      default:
        return "";
    }
    arg_index += PathOpArgCount(from->ops[i]);
  }
  return stream.str();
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

std::string InterpolatePathData(const std::string& from, const std::string& to,
                                double progress,
                                const SrSVGDiagnosticSink* diagnostic_sink) {
  std::unique_ptr<SrPathData, decltype(&release_serval_path)> from_path(
      make_serval_path(from.c_str(), diagnostic_sink), release_serval_path);
  std::unique_ptr<SrPathData, decltype(&release_serval_path)> to_path(
      make_serval_path(to.c_str(), diagnostic_sink), release_serval_path);
  return SerializeInterpolatedPath(from_path.get(), to_path.get(), progress);
}

bool IsNumberListAttribute(const std::string& attribute) {
  return attribute == "points" || attribute == "stroke-dasharray" ||
         attribute == "viewBox";
}

double NumericDistance(const std::string& from, const std::string& to,
                       const SrSVGAnimationContext& context) {
  // Normalize every segment, even two percentages in a mixed list.
  float start, end;
  if (ResolveLengthPair(from, to, context, start, end))
    return std::abs(static_cast<double>(end) - start);
  if (context.fraction) {
    SrSVGLength a, b;
    if (parse_serval_length(from.c_str(), &a) &&
        parse_serval_length(to.c_str(), &b)) {
      auto fraction = [](const SrSVGLength& v) {
        return v.unit == SR_SVG_UNITS_PERCENTAGE ? v.value / 100.0 : v.value;
      };
      return std::abs(fraction(b) - fraction(a));
    }
  }
  std::vector<double> from_numbers;
  std::vector<double> to_numbers;
  if (SameSizeNumberLists(from, to, &from_numbers, &to_numbers)) {
    double total = 0.0;
    for (size_t i = 0; i < from_numbers.size(); ++i) {
      const double delta = to_numbers[i] - from_numbers[i];
      total += delta * delta;
    }
    return std::sqrt(total);
  }
  double from_number = 0.0;
  double to_number = 0.0;
  const char* from_suffix =
      SrSVGParseNumberWithSuffix(from.c_str(), &from_number, nullptr);
  if (from_suffix && from_suffix == SrSVGParseNumberWithSuffix(
                                        to.c_str(), &to_number, nullptr)) {
    return std::abs(to_number - from_number);
  }
  return 1.0;
}

std::vector<double> BuildEvenKeyTimes(size_t count) {
  std::vector<double> times(count, 0.0);
  for (size_t i = 1; i < count; ++i)
    times[i] = static_cast<double>(i) / (count - 1);
  return times;
}

std::vector<double> BuildPacedKeyTimes(const std::vector<std::string>& values,
                                       const SrSVGAnimationContext& context) {
  std::vector<double> times(values.size(), 0.0);
  if (values.size() < 2) {
    return times;
  }
  double total = 0.0;
  for (size_t i = 1; i < values.size(); ++i) {
    total += NumericDistance(values[i - 1], values[i], context);
    times[i] = total;
  }
  if (total <= 0.0) {
    return BuildEvenKeyTimes(values.size());
  }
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

// The final value is held at the endpoint. upper_bound selects the last
// declaration at a repeated time, including any initial zero-length steps.
size_t DiscreteIndex(double progress, size_t count,
                     const std::vector<double>& times) {
  if (count < 2)
    return 0;
  if (progress >= 1.0)
    return count - 1;
  if (times.size() != count)
    return std::min(static_cast<size_t>(Clamp01(progress) * count), count - 1);
  auto end = std::upper_bound(times.begin(), times.end(), progress);
  return end == times.begin() ? 0
                              : static_cast<size_t>(end - times.begin() - 1);
}

struct KeyedSegment {
  size_t from_index{0};
  size_t to_index{0};
  double local_progress{0.0};
};

KeyedSegment ResolveKeyedSegment(double progress, size_t value_count,
                                 std::vector<double> key_times,
                                 const std::vector<double>& key_splines,
                                 std::string_view calc_mode) {
  KeyedSegment segment;
  if (value_count == 0) {
    return segment;
  }
  if (calc_mode == "discrete") {
    segment.from_index = DiscreteIndex(progress, value_count, key_times);
    segment.to_index = segment.from_index;
    return segment;
  }
  if (key_times.size() != value_count)
    key_times = BuildEvenKeyTimes(value_count);

  if (value_count == 1 || progress >= 1.0) {
    segment.from_index = value_count - 1;
    segment.to_index = value_count - 1;
    segment.local_progress = 1.0;
    return segment;
  }
  for (size_t i = 0; i + 1 < value_count; ++i) {
    const double start = key_times[i];
    const double end = key_times[i + 1];
    // Half-open segments skip zero-duration intervals at repeated keyTimes.
    if (progress >= start && progress < end) {
      segment.from_index = i;
      segment.to_index = i + 1;
      segment.local_progress = Clamp01((progress - start) / (end - start));
      if (calc_mode == "spline") {
        segment.local_progress =
            ApplyKeySpline(segment.local_progress, key_splines, i);
      }
      return segment;
    }
  }
  return segment;
}

KeyedSegment ResolveValueSegment(double progress,
                                 const std::vector<std::string>& values,
                                 const std::vector<double>& key_times,
                                 const std::vector<double>& key_splines,
                                 std::string_view calc_mode,
                                 const SrSVGAnimationContext& context = {}) {
  return ResolveKeyedSegment(
      progress, values.size(),
      calc_mode == "paced" ? BuildPacedKeyTimes(values, context) : key_times,
      key_splines, calc_mode);
}

std::string AddNumericValue(const std::string& base,
                            const std::string& addition, double scale,
                            const SrSVGAnimationContext& context = {}) {
  std::vector<double> base_numbers;
  std::vector<double> addition_numbers;
  if (SameSizeNumberLists(base, addition, &base_numbers, &addition_numbers)) {
    std::vector<double> result = base_numbers;
    for (size_t i = 0; i < result.size(); ++i) {
      result[i] += addition_numbers[i] * scale;
    }
    return FormatNumberList(result);
  }
  return context.AddScalars(base, addition, scale);
}

std::string ZeroValueFor(const std::string& reference) {
  ColorValue color;
  if (ParseColorValue(reference, &color)) {
    return "#000000";
  }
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

std::string AddTransformValue(const std::string& base,
                              const std::string& delta) {
  const auto base_numbers = ParseNumberList(base);
  const auto delta_numbers = ParseNumberList(delta);
  if (base_numbers.empty() || delta_numbers.empty()) {
    return "";
  }
  std::vector<double> result = base_numbers;
  for (size_t i = 0; i < result.size(); ++i) {
    if (i < delta_numbers.size()) {
      result[i] += delta_numbers[i];
    }
  }
  return FormatNumberList(result);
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

std::string InterpolateTransformRaw(const std::string& from,
                                    const std::string& to, double progress) {
  const auto from_numbers = ParseNumberList(from);
  const auto to_numbers = ParseNumberList(to);
  if (from_numbers.empty() || from_numbers.size() != to_numbers.size()) {
    return progress < 1.0 ? from : to;
  }
  return InterpolateNumberList(from, to, progress);
}

std::string TransformDelta(const std::string& from, const std::string& to) {
  const auto from_numbers = ParseNumberList(from);
  const auto to_numbers = ParseNumberList(to);
  if (from_numbers.empty() || from_numbers.size() != to_numbers.size()) {
    return "";
  }
  std::vector<double> delta = to_numbers;
  for (size_t i = 0; i < delta.size(); ++i) {
    delta[i] -= from_numbers[i];
  }
  return FormatNumberList(delta);
}

std::string AddTransformRaw(const std::string& base, const std::string& delta,
                            double scale) {
  const auto base_numbers = ParseNumberList(base);
  const auto delta_numbers = ParseNumberList(delta);
  if (base_numbers.empty() || base_numbers.size() != delta_numbers.size()) {
    return "";
  }
  std::vector<double> result = base_numbers;
  for (size_t i = 0; i < result.size(); ++i) {
    result[i] += delta_numbers[i] * scale;
  }
  return FormatNumberList(result);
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

std::vector<MotionPoint> BuildPolyline(const SrPathData* path,
                                       bool vertices_only) {
  std::vector<MotionPoint> points;
  if (!path || !path->ops || !path->args) {
    return points;
  }
  uint32_t arg_index = 0;
  MotionPoint current;
  MotionPoint sub_path_start;
  bool has_current = false;
  for (uint32_t i = 0; i < path->n_ops; ++i) {
    switch (path->ops[i]) {
      case SPO_MOVE_TO:
        if (arg_index + 1 >= path->n_args) {
          return points;
        }
        current = MotionPoint{path->args[arg_index], path->args[arg_index + 1]};
        arg_index += 2;
        sub_path_start = current;
        points.push_back(current);
        has_current = true;
        break;
      case SPO_LINE_TO: {
        if (arg_index + 1 >= path->n_args) {
          return points;
        }
        current = MotionPoint{path->args[arg_index], path->args[arg_index + 1]};
        arg_index += 2;
        points.push_back(current);
        has_current = true;
        break;
      }
      case SPO_CUBIC_BEZ: {
        if (!has_current || arg_index + 5 >= path->n_args) {
          return points;
        }
        MotionPoint p0 = current;
        MotionPoint p1{path->args[arg_index], path->args[arg_index + 1]};
        MotionPoint p2{path->args[arg_index + 2], path->args[arg_index + 3]};
        MotionPoint p3{path->args[arg_index + 4], path->args[arg_index + 5]};
        arg_index += 6;
        for (int step = vertices_only ? 24 : 1; step <= 24; ++step) {
          points.push_back(
              CubicPoint(p0, p1, p2, p3, static_cast<double>(step) / 24.0));
        }
        current = p3;
        break;
      }
      case SPO_QUAD_ARC: {
        if (!has_current || arg_index + 3 >= path->n_args) {
          return points;
        }
        MotionPoint p0 = current;
        MotionPoint p1{path->args[arg_index], path->args[arg_index + 1]};
        MotionPoint p2{path->args[arg_index + 2], path->args[arg_index + 3]};
        arg_index += 4;
        for (int step = vertices_only ? 20 : 1; step <= 20; ++step) {
          points.push_back(
              QuadPoint(p0, p1, p2, static_cast<double>(step) / 20.0));
        }
        current = p2;
        break;
      }
      case SPO_ELLIPTICAL_ARC: {
        if (arg_index + 8 >= path->n_args) {
          return points;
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
        break;
    }
  }
  return points;
}

[[maybe_unused]] bool SamplePolyline(const std::vector<MotionPoint>& points,
                                     double progress, MotionSample* sample) {
  if (!sample || points.empty()) {
    return false;
  }
  if (points.size() == 1) {
    sample->point = points.front();
    sample->angle = 0.0;
    return true;
  }
  double total = 0.0;
  for (size_t i = 1; i < points.size(); ++i) {
    total += Distance(points[i - 1], points[i]);
  }
  if (total <= 0.0) {
    sample->point = points.back();
    sample->angle = 0.0;
    return true;
  }

  const double target = std::max(0.0, std::min(1.0, progress)) * total;
  double walked = 0.0;
  for (size_t i = 1; i < points.size(); ++i) {
    const double segment = Distance(points[i - 1], points[i]);
    if (segment <= 0.0) {
      continue;
    }
    if (walked + segment >= target || i + 1 == points.size()) {
      const double local = (target - walked) / segment;
      sample->point = Lerp(points[i - 1], points[i], local);
      sample->angle = std::atan2(points[i].y - points[i - 1].y,
                                 points[i].x - points[i - 1].x) *
                      180.0 / kPi;
      return true;
    }
    walked += segment;
  }
  sample->point = points.back();
  sample->angle = 0.0;
  return true;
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

std::vector<double> FlattenPolylineCoordinates(
    const std::vector<MotionPoint>& points) {
  std::vector<double> coordinates;
  coordinates.reserve(points.size() * 2);
  for (const auto& point : points) {
    coordinates.push_back(point.x);
    coordinates.push_back(point.y);
  }
  return coordinates;
}

void RebuildMotionPathLengths(SrSVGMotionPathCache* cache) {
  if (!cache) {
    return;
  }
  cache->cumulative_lengths.clear();
  cache->total_length = 0.0;
  const size_t point_count = cache->coordinates.size() / 2;
  cache->cumulative_lengths.resize(point_count, 0.0);
  for (size_t i = 1; i < point_count; ++i) {
    const MotionPoint from{cache->coordinates[(i - 1) * 2],
                           cache->coordinates[(i - 1) * 2 + 1]};
    const MotionPoint to{cache->coordinates[i * 2],
                         cache->coordinates[i * 2 + 1]};
    cache->total_length += Distance(from, to);
    cache->cumulative_lengths[i] = cache->total_length;
  }
}

bool SampleMotionPathCache(const SrSVGMotionPathCache& cache, double progress,
                           MotionSample* sample) {
  if (!sample || cache.coordinates.size() < 2) {
    return false;
  }
  const size_t point_count = cache.coordinates.size() / 2;
  if (point_count == 1) {
    sample->point = MotionPoint{cache.coordinates[0], cache.coordinates[1]};
    sample->angle = 0.0;
    return true;
  }
  if (cache.total_length <= 0.0 ||
      cache.cumulative_lengths.size() != point_count) {
    sample->point = MotionPoint{cache.coordinates[(point_count - 1) * 2],
                                cache.coordinates[(point_count - 1) * 2 + 1]};
    sample->angle = 0.0;
    return true;
  }

  const double target = Clamp01(progress) * cache.total_length;
  auto it = std::lower_bound(cache.cumulative_lengths.begin() + 1,
                             cache.cumulative_lengths.end(), target);
  size_t index =
      static_cast<size_t>(std::distance(cache.cumulative_lengths.begin(), it));
  if (index == 0) {
    index = 1;
  } else if (index >= point_count) {
    index = point_count - 1;
  }
  const double previous_length = cache.cumulative_lengths[index - 1];
  const double segment_length =
      cache.cumulative_lengths[index] - previous_length;
  const double local =
      segment_length > 0.0 ? (target - previous_length) / segment_length : 0.0;
  const MotionPoint from{cache.coordinates[(index - 1) * 2],
                         cache.coordinates[(index - 1) * 2 + 1]};
  const MotionPoint to{cache.coordinates[index * 2],
                       cache.coordinates[index * 2 + 1]};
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
  constexpr double kEpsilon = 1e-9;
  times->erase(std::unique(times->begin(), times->end(),
                           [](double a, double b) {
                             return std::abs(a - b) < kEpsilon ||
                                    (std::isinf(a) && std::isinf(b));
                           }),
               times->end());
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

std::string_view EffectiveCalcMode(SrSVGTag tag, std::string_view calc_mode) {
  if (!calc_mode.empty()) {
    return calc_mode;
  }
  return tag == SrSVGTag::kAnimateMotion ? "paced" : "linear";
}

bool IsAnimationTag(SrSVGTag tag) {
  return tag == SrSVGTag::kAnimate || tag == SrSVGTag::kAnimateColor ||
         tag == SrSVGTag::kAnimateMotion ||
         tag == SrSVGTag::kAnimateTransform || tag == SrSVGTag::kSet;
}

std::vector<std::string> BuildMotionValueCandidates(
    const std::vector<std::string>& values, const std::string& from,
    const std::string& to, const std::string& by) {
  if (!values.empty()) {
    return values;
  }
  if (!from.empty() && !to.empty()) {
    return {from, to};
  }
  if (!from.empty() && !by.empty()) {
    const std::string resolved_to = AddNumericValue(from, by, 1.0);
    return resolved_to.empty() ? std::vector<std::string>{}
                               : std::vector<std::string>{from, resolved_to};
  }
  if (!to.empty()) {
    return {"0 0", to};
  }
  if (!by.empty()) {
    return {"0 0", by};
  }
  return {};
}

bool SampleMotionValues(const std::vector<std::string>& values,
                        const std::vector<double>& key_times,
                        const std::vector<double>& key_splines,
                        std::string_view calc_mode, double progress,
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
      ResolveValueSegment(progress, values, key_times, key_splines, calc_mode);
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

std::string SrSVGAnimationContext::AddScalars(const std::string& base,
                                              const std::string& addition,
                                              double scale) const {
  double x, y;
  const char* suffix = SrSVGParseNumberWithSuffix(base.c_str(), &x, nullptr);
  const char* other = SrSVGParseNumberWithSuffix(addition.c_str(), &y, nullptr);
  if (!suffix || !other)
    return "";
  if (suffix != other) {
    float a, b;
    if (!ResolveLengthPair(base, addition, *this, a, b))
      return "";
    return FormatNumber(a + b * scale);
  }
  auto result = FormatNumber(x + y * scale);
  return result.empty() ? result : result + suffix;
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
    return !motion_path_cache_.coordinates.empty();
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
    return !motion_path_cache_.coordinates.empty();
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
  // Discrete motion steps between authored vertices. Flattening a curve must
  // not add extra steps. Editing the mode or keyPoints resets this cache.
  const bool vertices_only = calc_mode_ == "discrete" && key_points_.empty();
  cache.coordinates =
      FlattenPolylineCoordinates(BuildPolyline(path_data, vertices_only));
  RebuildMotionPathLengths(&cache);
  if (cache.coordinates.empty())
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
  if (values_.empty() && from_.empty() && !to_.empty())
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
    const ActiveState& state, const std::string& underlying,
    std::string* fallback_value, const SrPathData* sampled_path) const {
  if (fallback_value) {
    fallback_value->clear();
  }

  std::vector<std::string> candidates = values_;
  if (candidates.empty()) {
    if (!from_.empty() && !to_.empty()) {
      candidates = {from_, to_};
    } else if (!to_.empty()) {
      candidates = {underlying.empty() ? to_ : underlying, to_};
    } else if (!from_.empty()) {
      if (fallback_value) {
        *fallback_value = from_;
      }
      return InterpolateCachedPathData(from_, from_, 0.0);
    }
  }
  if (candidates.empty()) {
    return nullptr;
  }

  const KeyedSegment segment =
      ResolveValueSegment(state.progress, candidates, key_times_, key_splines_,
                          EffectiveCalcMode(Tag(), calc_mode_));
  const std::string& from = candidates[segment.from_index];
  const std::string& to = candidates[segment.to_index];
  if (sampled_path && values_.empty() && from_.empty() && !to_.empty() &&
      segment.from_index == 0) {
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
  if (!path_data && fallback_value) {
    *fallback_value = segment.local_progress < 1.0
                          ? candidates[segment.from_index]
                          : candidates[segment.to_index];
  }
  return path_data;
}

bool SrSVGAnimation::ParseAndSetAttribute(const char* name, const char* value) {
  return ParseAttribute(name, value, false);
}

bool SrSVGAnimation::ParseAttribute(const char* name, const char* value,
                                    bool live_edit) {
  if (std::strcmp(name, "id") == 0) {
    id_ = value;
  } else if (std::strcmp(name, "attributeName") == 0) {
    // Both XML and live edits must keep identity changes in the DOM's ID map.
    if (!*value || !std::strcmp(value, "id") || !std::strcmp(value, "style"))
      return false;
    attribute_name_ = value;
  } else if (std::strcmp(name, "href") == 0 ||
             std::strcmp(name, "xlink:href") == 0) {
    SetHref(name, value);
  } else if (std::strcmp(name, "from") == 0) {
    from_ = value;
  } else if (std::strcmp(name, "to") == 0) {
    to_ = value;
  } else if (std::strcmp(name, "by") == 0) {
    by_ = value;
  } else if (std::strcmp(name, "values") == 0) {
    auto parsed = ParseValues(value);
    if (live_edit) {
      if (parsed.empty())
        return false;
      const bool fraction = IsFractionAttribute(attribute_name_);
      const bool length = IsLengthAttribute(attribute_name_);
      for (const auto& part : parsed) {
        if (fraction || length) {
          SrSVGLength item;
          if (!parse_serval_length(part.c_str(), &item) ||
              (fraction && item.unit != SR_SVG_UNITS_NUMBER &&
               item.unit != SR_SVG_UNITS_PERCENTAGE))
            return false;
        } else if (!IsValidPaintDeclaration(attribute_name_, part) ||
                   (attribute_name_ == "stroke-dasharray" &&
                    !serval_svg_valid_dash_array(part.c_str())) ||
                   (Tag() == SrSVGTag::kAnimateMotion &&
                    ParseNumberList(part).size() != 2) ||
                   (Tag() == SrSVGTag::kAnimateTransform &&
                    ParseNumberList(part).empty())) {
          return false;
        }
      }
    }
    invalid_values_ = parsed.empty();
    values_ = std::move(parsed);
  } else if (!std::strcmp(name, "keyTimes") ||
             !std::strcmp(name, "keyPoints") ||
             !std::strcmp(name, "keySplines")) {
    const bool times = !std::strcmp(name, "keyTimes");
    const bool splines = !std::strcmp(name, "keySplines");
    auto parsed = ParseKeyList(value, splines ? 4 : 1);
    // XML attribute order is arbitrary. Keep validity with each declaration
    // until sampling, but never replace an existing list on a failed edit.
    const bool invalid =
        parsed.empty() ||
        (times && (parsed.front() != 0 ||
                   !std::is_sorted(parsed.begin(), parsed.end())));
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
    path_ = value;
  } else if (!std::strcmp(name, "begin") || !std::strcmp(name, "end")) {
    std::vector<BeginSpec> specs;
    if (!ParseTimeSpecList(value, specs) && live_edit)
      return false;
    if (!std::strcmp(name, "begin")) {
      has_begin_ = true;
      begin_specs_ = std::move(specs);
    } else {
      has_end_ = true;
      end_specs_ = std::move(specs);
    }
  } else if (!std::strcmp(name, "dur") || !std::strcmp(name, "repeatDur") ||
             !std::strcmp(name, "min") || !std::strcmp(name, "max")) {
    const bool indefinite = Trim(value) == "indefinite";
    const double parsed = indefinite ? 0.0 : ParsePlainClockValue(value);
    if (!std::isfinite(parsed) || parsed < 0.0)
      return false;
    if (!std::strcmp(name, "dur")) {
      if (!indefinite && parsed == 0)
        return false;
      dur_indefinite_ = indefinite;
      dur_ = parsed;
    } else if (!std::strcmp(name, "repeatDur")) {
      repeat_dur_ = indefinite ? kIndefinite : parsed;
    } else if (!std::strcmp(name, "min")) {
      if (indefinite)
        return false;
      min_ = parsed;
      has_min_ = true;
    } else {
      has_max_ = !indefinite;
      max_ = parsed;
    }
  } else if (std::strcmp(name, "repeatCount") == 0) {
    const bool indefinite = Trim(value) == "indefinite";
    double count = 0.0;
    if (!indefinite) {
      const char* cursor = value;
      SrSVGSkipSpaces(&cursor);
      if (!SrSVGParseNumber(&cursor, &count) || !std::isfinite(count) ||
          count <= 0.0)
        return false;
      SrSVGSkipSpaces(&cursor);
      if (*cursor)
        return false;
    }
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
    if (part == "indefinite")
      continue;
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

bool SrSVGAnimation::HasValidKeys() const {
  // keyPoints always needs a matching time for each point. In particular,
  // a malformed list must not be mistaken for an absent one in paced mode.
  const bool has_points = !key_points_.empty();
  if (invalid_key_points_ ||
      (has_points &&
       (key_points_.size() < 2 || key_points_.size() != key_times_.size())))
    return false;
  if (Tag() == SrSVGTag::kSet)
    return !invalid_values_;
  const auto mode = EffectiveCalcMode(Tag(), calc_mode_);
  const bool motion_path = Tag() == SrSVGTag::kAnimateMotion &&
                           (!path_.empty() || !path_href_.empty());
  if (!motion_path && invalid_values_)
    return false;
  // Paced values derive times from distances. Linear paths without
  // keyPoints sample progress directly, without a keyTimes lookup.
  if (!has_points && (mode == "paced" || (motion_path && mode == "linear")))
    return true;
  if (invalid_key_times_ ||
      (!key_times_.empty() && mode != "discrete" && key_times_.back() != 1))
    return false;
  if (motion_path && !has_points && mode == "discrete")
    return true;  // The path itself supplies the vertices at sample time.
  // Without explicit keyPoints the path runs from fraction 0 to 1.
  const size_t count = motion_path ? (has_points ? key_points_.size() : 2)
                                   : (values_.empty() ? 2 : values_.size());
  if (!key_times_.empty() && key_times_.size() != count)
    return false;
  return mode != "spline" || (!invalid_key_splines_ && !key_splines_.empty() &&
                              key_splines_.size() / 4 == count - 1);
}

bool SrSVGAnimation::EvaluateValue(double seconds, const IDMapper* id_mapper,
                                   const std::string& underlying,
                                   Effect* effect,
                                   const SrSVGAnimationContext& context) const {
  if (!effect || !std::isfinite(seconds) || Tag() == SrSVGTag::kMPath ||
      !HasValidKeys()) {
    return false;
  }
  ActiveState state;
  if (!ActiveStateAt(seconds, id_mapper, &state)) {
    return false;
  }

  if (Tag() == SrSVGTag::kAnimateMotion) {
    MotionSample sample;
    bool has_cached_path = false;
    const bool has_mpath = !path_href_.empty();
    const bool has_path = !path_.empty();
    if (has_mpath) {
      if (auto* path = MotionPathTarget(id_mapper, path_href_)) {
        has_cached_path = EnsureMotionPathCacheForPathData(
            NormalizeHref(path_href_), path->path_data());
      }
    } else if (has_path) {
      has_cached_path = EnsureMotionPathCacheForPathString(path_);
    }
    if (has_cached_path) {
      double path_progress = state.progress;
      const auto mode = EffectiveCalcMode(Tag(), calc_mode_);
      if (key_points_.size() > 1) {
        const KeyedSegment segment = ResolveKeyedSegment(
            state.progress, key_points_.size(), key_times_, key_splines_, mode);
        const double from = key_points_[segment.from_index];
        const double to = key_points_[segment.to_index];
        path_progress = from + (to - from) * segment.local_progress;
      } else if (mode == "discrete") {
        const auto& cache = motion_path_cache_;
        const size_t index = DiscreteIndex(
            state.progress, cache.cumulative_lengths.size(), key_times_);
        path_progress =
            cache.total_length > 0
                ? cache.cumulative_lengths[index] / cache.total_length
                : 0.0;
      } else if (mode == "spline") {
        path_progress = ApplyKeySpline(state.progress, key_splines_, 0);
      }
      if (!SampleMotionPathCache(motion_path_cache_, path_progress, &sample)) {
        return false;
      }
    } else if (has_mpath || has_path) {
      return false;
    } else {
      const auto motion_values =
          BuildMotionValueCandidates(values_, from_, to_, by_);
      if (!SampleMotionValues(motion_values, key_times_, key_splines_,
                              EffectiveCalcMode(Tag(), calc_mode_),
                              state.progress, &sample)) {
        return false;
      }
    }
    effect->attribute = "transform";
    effect->value = MotionTransform(sample, rotate_);
    effect->additive = true;
    effect->transform = true;
    effect->motion = true;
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
    auto sample = context;
    sample.fraction |= IsFractionAttribute(effect->attribute);
    effect->value = MakeValue(state, underlying, sample);
  }
  effect->additive = additive_sum_ || (UsesBy() && from_.empty());
  effect->transform = Tag() == SrSVGTag::kAnimateTransform;
  effect->motion = false;
  if (effect->attribute == "d" && !effect->path_data &&
      !effect->value.empty()) {
    std::unique_ptr<SrPathData, decltype(&release_serval_path)> path(
        make_serval_path(effect->value.c_str(), diagnostic_sink_),
        release_serval_path);
    if (!path)
      return false;
  }
  if (effect->transform) {
    float transform[6];
    if (!SrSVGNode::TryParseTransform(effect->value.c_str(), transform))
      return false;
  } else if (effect->attribute == "stroke-dasharray") {
    if (!serval_svg_valid_dash_array(effect->value.c_str()))
      return false;
  } else if (effect->attribute == "stroke-dashoffset") {
    SrSVGLength offset;
    if (!parse_serval_length(effect->value.c_str(), &offset))
      return false;
  } else if (IsNumberListAttribute(effect->attribute)) {
    if (ParseNumberList(effect->value).empty())
      return false;
    if (effect->attribute == "viewBox") {
      SrSVGBox box;
      if (!parse_serval_view_box(effect->value.c_str(), &box))
        return false;
    }
  }
  return effect->path_data || !effect->value.empty();
}

std::string SrSVGAnimation::MakeValue(
    const ActiveState& state, const std::string& underlying,
    const SrSVGAnimationContext& context) const {
  if (Tag() == SrSVGTag::kSet) {
    if (!to_.empty()) {
      return to_;
    }
    if (!values_.empty()) {
      return values_.back();
    }
    return "";
  }

  const auto calc_mode = EffectiveCalcMode(Tag(), calc_mode_);
  if (Tag() == SrSVGTag::kAnimateTransform) {
    const std::string type =
        transform_type_.empty() ? "translate" : transform_type_;
    std::vector<std::string> candidates = values_;
    if (candidates.empty()) {
      if (!from_.empty() && !to_.empty()) {
        candidates = {from_, to_};
      } else if (!from_.empty() && !by_.empty()) {
        const std::string to = AddTransformValue(from_, by_);
        if (!to.empty()) {
          candidates = {from_, to};
        }
      } else if (!to_.empty()) {
        std::string from = ResolveUnderlyingTransformValue(type, underlying);
        if (from.empty()) {
          from = DefaultTransformFromValue(type, ParseNumberList(to_));
        }
        if (!from.empty()) {
          candidates = {from, to_};
        }
      } else if (!by_.empty()) {
        const std::string from =
            DefaultTransformFromValue(type, ParseNumberList(by_));
        const std::string to = AddTransformValue(from, by_);
        if (!from.empty() && !to.empty()) {
          candidates = {from, to};
        }
      } else if (!from_.empty()) {
        return WrapTransform(type, from_);
      }
    }
    if (candidates.empty()) {
      return "";
    }
    const KeyedSegment segment = ResolveValueSegment(
        state.progress, candidates, key_times_, key_splines_, calc_mode);
    std::string raw = candidates[segment.from_index];
    if (segment.from_index != segment.to_index) {
      raw = InterpolateTransformRaw(candidates[segment.from_index],
                                    candidates[segment.to_index],
                                    segment.local_progress);
    }
    if (accumulate_sum_ && state.repeat_index > 0 && candidates.size() > 1) {
      const std::string delta =
          TransformDelta(candidates.front(), candidates.back());
      const std::string accumulated =
          AddTransformRaw(raw, delta, static_cast<double>(state.repeat_index));
      if (!accumulated.empty()) {
        raw = accumulated;
      }
    }
    return WrapTransform(type, raw);
  }

  std::vector<std::string> candidates = values_;
  if (candidates.empty()) {
    if (!from_.empty() && !to_.empty()) {
      candidates = {from_, to_};
    } else if (!from_.empty() && !by_.empty()) {
      const std::string to = AddNumericValue(from_, by_, 1.0, context);
      if (!to.empty()) {
        candidates = {from_, to};
      }
    } else if (!to_.empty()) {
      candidates = {underlying.empty() ? to_ : underlying, to_};
    } else if (!by_.empty()) {
      const std::string zero = ZeroValueFor(by_);
      if (!zero.empty()) {
        candidates = {zero, by_};
      }
    } else if (!from_.empty()) {
      return from_;
    }
  }
  if (candidates.empty()) {
    return "";
  }
  const KeyedSegment segment = ResolveValueSegment(
      state.progress, candidates, key_times_, key_splines_, calc_mode, context);
  std::string value = candidates[segment.from_index];
  if (segment.from_index != segment.to_index) {
    if (attribute_name_ == "d") {
      value = InterpolatePathData(candidates[segment.from_index],
                                  candidates[segment.to_index],
                                  segment.local_progress, diagnostic_sink_);
      if (value.empty()) {
        value = segment.local_progress < 1.0 ? candidates[segment.from_index]
                                             : candidates[segment.to_index];
      }
    } else if (IsNumberListAttribute(attribute_name_)) {
      value = InterpolateNumberList(candidates[segment.from_index],
                                    candidates[segment.to_index],
                                    segment.local_progress);
      if (value.empty()) {
        value = segment.local_progress < 1.0 ? candidates[segment.from_index]
                                             : candidates[segment.to_index];
      }
    } else {
      value = InterpolateScalar(attribute_name_, candidates[segment.from_index],
                                candidates[segment.to_index],
                                segment.local_progress, context);
    }
  }
  if (attribute_name_ != "d" && accumulate_sum_ && state.repeat_index > 0 &&
      candidates.size() > 1) {
    std::string delta =
        AddNumericValue(candidates.back(), candidates.front(), -1.0, context);
    if (delta.empty() && UsesBy()) {
      delta = by_;
    }
    const std::string accumulated = AddNumericValue(
        value, delta, static_cast<double>(state.repeat_index), context);
    if (!accumulated.empty()) {
      value = accumulated;
    }
  }
  return value;
}

std::vector<double> SrSVGAnimation::ResolvedTimeSpecSeconds(
    const std::vector<BeginSpec>& specs, const IDMapper* id_mapper,
    int depth) const {
  std::vector<double> resolved;
  if (depth > 8) {
    return resolved;
  }
  for (const auto& spec : specs) {
    if (spec.type == BeginType::kStatic) {
      resolved.push_back(spec.offset);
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
    const auto sync_begins =
        sync_animation->ResolvedBeginSecondsList(id_mapper, depth + 1);
    for (const double sync_begin : sync_begins) {
      if (std::isinf(sync_begin)) {
        continue;
      }
      double sync_time = sync_begin;
      if (spec.type == BeginType::kSyncEnd) {
        const double sync_duration =
            sync_animation->ResolvedActiveDurationForBegin(
                sync_begin, id_mapper, depth + 1);
        if (std::isinf(sync_duration)) {
          continue;
        }
        sync_time += sync_duration;
      }
      resolved.push_back(sync_time + spec.offset);
    }
  }
  SortAndUniqueTimes(&resolved);
  return resolved;
}

std::vector<double> SrSVGAnimation::ResolvedBeginSecondsList(
    const IDMapper* id_mapper, int depth) const {
  if (depth > 8) {
    return {};
  }
  if (begin_specs_.empty()) {
    return has_begin_ ? std::vector<double>{} : std::vector<double>{0.0};
  }
  return ResolvedTimeSpecSeconds(begin_specs_, id_mapper, depth);
}

std::vector<double> SrSVGAnimation::ResolvedEndSecondsList(
    const IDMapper* id_mapper, int depth) const {
  if (!has_end_ || depth > 8 || end_specs_.empty()) {
    return {};
  }
  return ResolvedTimeSpecSeconds(end_specs_, id_mapper, depth);
}

double SrSVGAnimation::ResolvedBeginSeconds(const IDMapper* id_mapper,
                                            int depth) const {
  const auto begins = ResolvedBeginSecondsList(id_mapper, depth);
  return begins.empty() ? std::numeric_limits<double>::infinity()
                        : begins.front();
}

double SrSVGAnimation::RepeatDuration() const {
  // An omitted count permits repeatDur to extend the simple duration.
  // An explicit count, including 1, is an independent upper bound.
  const double simple =
      dur_indefinite_ || (Tag() == SrSVGTag::kSet && dur_ == 0) ? kIndefinite
                                                                : dur_;
  if (!repeat_count_)
    return repeat_dur_.value_or(simple);
  return std::min(simple * *repeat_count_, repeat_dur_.value_or(kIndefinite));
}

double SrSVGAnimation::ResolvedActiveDurationForBegin(double begin,
                                                      const IDMapper* id_mapper,
                                                      int depth) const {
  if (dur_ <= 0 && !dur_indefinite_ && Tag() != SrSVGTag::kSet)
    return 0;
  double active_duration = RepeatDuration();
  if (has_end_) {
    const auto ends = ResolvedEndSecondsList(id_mapper, depth + 1);
    constexpr double kEpsilon = 1e-9;
    for (const double end : ends) {
      if (end > begin + kEpsilon) {
        active_duration = std::min(active_duration, end - begin);
        break;
      }
    }
  }
  if (has_min_) {
    active_duration = std::max(active_duration, min_);
  }
  if (has_max_) {
    active_duration = std::min(active_duration, max_);
  }
  return active_duration;
}

double SrSVGAnimation::ResolvedActiveDuration(const IDMapper* id_mapper,
                                              int depth) const {
  const double begin = ResolvedBeginSeconds(id_mapper, depth + 1);
  if (std::isinf(begin)) {
    return std::numeric_limits<double>::infinity();
  }
  return ResolvedActiveDurationForBegin(begin, id_mapper, depth);
}

double SrSVGAnimation::LastChangeSeconds(const IDMapper* id_mapper) const {
  if (TargetAttributeName().empty() || !HasValidKeys())
    return 0.0;
  if (Tag() == SrSVGTag::kAnimateMotion) {
    if (!path_href_.empty()) {
      auto* path = MotionPathTarget(id_mapper, path_href_);
      // A d animation may supply geometry after the current frame.
      if (!path || (!path->path_data() && !path->HasAnimations()))
        return 0;
    } else if (path_.empty() && values_.empty() && from_.empty() &&
               to_.empty() && by_.empty()) {
      return 0;
    }
  }
  return ResolvedLastChangeSeconds(id_mapper, 0);
}

double SrSVGAnimation::ResolvedLastChangeSeconds(const IDMapper* id_mapper,
                                                 int depth) const {
  if (Tag() == SrSVGTag::kMPath || depth > 8) {
    return 0.0;
  }
  auto begins = ResolvedBeginSecondsList(id_mapper, depth + 1);
  if (begins.empty()) {
    return 0.0;
  }
  SortAndUniqueTimes(&begins);

  bool accepted_once = false;
  double accepted_end = -std::numeric_limits<double>::infinity();
  double last_change = 0.0;
  constexpr double kEpsilon = 1e-9;
  for (const double candidate_begin : begins) {
    if (std::isinf(candidate_begin)) {
      continue;
    }
    if (restart_ == Restart::kNever && accepted_once) {
      break;
    }
    if (restart_ == Restart::kWhenNotActive && accepted_once &&
        candidate_begin < accepted_end - kEpsilon) {
      continue;
    }

    const double duration =
        ResolvedActiveDurationForBegin(candidate_begin, id_mapper, depth + 1);
    if (duration <= 0)
      continue;
    accepted_once = true;
    accepted_end = candidate_begin + duration;
    // An open-ended set changes only once, even though its active interval
    // remains open for restart and syncbase resolution.
    const bool constant = Tag() == SrSVGTag::kSet && std::isinf(duration);
    last_change =
        std::max(last_change, constant ? candidate_begin : accepted_end);
  }
  return last_change > 0.0 ? last_change : 0.0;
}

bool SrSVGAnimation::ActiveStateAt(double seconds, const IDMapper* id_mapper,
                                   ActiveState* state) const {
  if (!state) {
    return false;
  }
  auto begins = ResolvedBeginSecondsList(id_mapper, 0);
  if (begins.empty()) {
    return false;
  }
  SortAndUniqueTimes(&begins);
  if (Tag() != SrSVGTag::kSet && dur_ <= 0)
    return false;

  bool has_interval = false;
  double selected_begin = 0.0;
  double selected_duration = 0.0;
  double accepted_end = -std::numeric_limits<double>::infinity();
  bool accepted_once = false;
  constexpr double kEpsilon = 1e-9;
  for (const double candidate_begin : begins) {
    if (candidate_begin > seconds + kEpsilon) {
      break;
    }
    const double candidate_duration =
        ResolvedActiveDurationForBegin(candidate_begin, id_mapper, 0);
    if (candidate_duration <= 0.0) {
      continue;
    }
    if (restart_ == Restart::kNever && accepted_once) {
      break;
    }
    if (restart_ == Restart::kWhenNotActive && accepted_once &&
        candidate_begin < accepted_end - kEpsilon) {
      continue;
    }
    accepted_once = true;
    accepted_end = std::isinf(candidate_duration)
                       ? std::numeric_limits<double>::infinity()
                       : candidate_begin + candidate_duration;
    selected_begin = candidate_begin;
    selected_duration = candidate_duration;
    has_interval = true;
    if (restart_ == Restart::kNever) {
      break;
    }
  }
  if (!has_interval || seconds < selected_begin) {
    return false;
  }

  const double elapsed = seconds - selected_begin;
  if (!std::isfinite(elapsed))
    return false;
  // min can extend the interval for synchronization without adding repeats.
  const double active_duration =
      has_min_ ? std::min(selected_duration, RepeatDuration())
               : selected_duration;
  if (Tag() == SrSVGTag::kSet) {
    state->progress = 1.0;
    state->frozen = elapsed >= active_duration;
    return !state->frozen || freeze_;
  }
  if (elapsed >= active_duration) {
    if (!freeze_) {
      return false;
    }
    const double frozen_elapsed = std::max(0.0, active_duration);
    const double repeats =
        std::max(0.0, std::ceil(frozen_elapsed / dur_) - 1.0);
    if (!std::isfinite(repeats) || repeats >= std::ldexp(1.0, 64))
      return false;
    state->repeat_index = static_cast<uint64_t>(repeats);
    const double iteration_time = std::fmod(frozen_elapsed, dur_);
    state->progress =
        iteration_time == 0.0 ? 1.0 : Clamp01(iteration_time / dur_);
    state->frozen = true;
    return true;
  }
  const double iteration_time = std::fmod(elapsed, dur_);
  const double repeats = std::max(0.0, std::floor(elapsed / dur_));
  if (!std::isfinite(repeats) || repeats >= std::ldexp(1.0, 64))
    return false;
  state->repeat_index = static_cast<uint64_t>(repeats);
  state->progress = Clamp01(iteration_time / dur_);
  state->frozen = false;
  return true;
}

}  // namespace element
}  // namespace svg
}  // namespace serval
