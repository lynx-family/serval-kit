// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#include "markdown/utils/markdown_string_utils.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>

namespace serval::markdown {

namespace {

std::u32string U8StringToU32(std::string_view u8_string) {
  const size_t length = u8_string.length();
  std::u32string u32;
  uint32_t i = 0;
  while (i < length) {
    uint32_t utf32 = static_cast<unsigned char>(u8_string[i]);
    int additional_bytes = 0;
    if ((utf32 & 0x80u) == 0) {
      additional_bytes = 0;
    } else if ((utf32 & 0xE0u) == 0xC0) {
      utf32 &= 0x1Fu;
      additional_bytes = 1;
    } else if ((utf32 & 0xF0u) == 0xE0) {
      utf32 &= 0x0Fu;
      additional_bytes = 2;
    } else if ((utf32 & 0xF8u) == 0xF0) {
      utf32 &= 0x07u;
      additional_bytes = 3;
    } else {
      return U"";
    }

    for (int j = 0; j < additional_bytes; ++j) {
      if (++i >= length) {
        return U"";
      }
      const auto byte = static_cast<unsigned char>(u8_string[i]);
      if ((byte & 0xC0u) != 0x80) {
        return U"";
      }
      utf32 = (utf32 << 6u) | (byte & 0x3Fu);
    }

    u32.push_back(utf32);
    ++i;
  }
  return u32;
}

std::u16string U32StringToU16(std::u32string_view u32_string) {
  std::u16string u16;
  u16.reserve(u32_string.size());
  for (uint32_t utf32 : u32_string) {
    if (utf32 <= 0xFFFF) {
      u16.push_back(static_cast<char16_t>(utf32));
    } else if (utf32 >= 0x10000 && utf32 <= 0x10FFFF) {
      utf32 -= 0x10000;
      u16.push_back(static_cast<char16_t>(0xD800 | ((utf32 >> 10) & 0x3FF)));
      u16.push_back(static_cast<char16_t>(0xDC00 | (utf32 & 0x3FF)));
    } else {
      return u"";
    }
  }
  return u16;
}

void AppendUtf8(std::string& utf8, uint32_t codepoint) {
  if (codepoint <= 0x7F) {
    utf8.push_back(static_cast<char>(codepoint));
  } else if (codepoint <= 0x7FF) {
    utf8.push_back(static_cast<char>(0xC0 | (codepoint >> 6)));
    utf8.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
  } else if (codepoint <= 0xFFFF) {
    utf8.push_back(static_cast<char>(0xE0 | (codepoint >> 12)));
    utf8.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
    utf8.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
  } else {
    utf8.push_back(static_cast<char>(0xF0 | (codepoint >> 18)));
    utf8.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
    utf8.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
    utf8.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
  }
}

}  // namespace

bool StringToFloat(const std::string& input, float& output,
                   bool error_on_nan_or_inf) {
  const int old_error = errno;
  errno = 0;
  char* endptr = nullptr;
  const float parsed = strtof(input.c_str(), &endptr);
  bool valid = (errno == 0 && !input.empty() &&
                input.c_str() + input.length() == endptr &&
                !std::isspace(static_cast<unsigned char>(input[0])));
  if (errno == 0) {
    errno = old_error;
  }
  if (valid) {
    output = parsed;
  }
  if (error_on_nan_or_inf && (std::isnan(parsed) || std::isinf(parsed))) {
    valid = false;
  }
  return valid;
}

bool StringToFloat(std::string_view input, float& output,
                   bool error_on_nan_or_inf) {
  return StringToFloat(std::string(input), output, error_on_nan_or_inf);
}

bool StringToInt(const std::string& input, int64_t& output, uint8_t base) {
  const int old_error = errno;
  errno = 0;
  char* endptr = nullptr;
  const int64_t parsed = strtoll(input.c_str(), &endptr, base);
  const bool valid = (errno == 0 && !input.empty() &&
                      input.c_str() + input.length() == endptr &&
                      !std::isspace(static_cast<unsigned char>(input[0])));
  if (errno == 0) {
    errno = old_error;
  }
  if (valid) {
    output = parsed;
  }
  return valid;
}

bool StringToInt(const std::string& input, int* output, uint8_t base) {
  int64_t parsed = 0;
  if (!StringToInt(input, parsed, base)) {
    return false;
  }
  *output = static_cast<int>(parsed);
  return true;
}

std::string_view Trim(std::string_view value) {
  size_t begin = 0;
  while (begin < value.size() &&
         (value[begin] == ' ' || value[begin] == '\t' || value[begin] == '\n' ||
          value[begin] == '\r' || value[begin] == '\f')) {
    begin++;
  }
  size_t end = value.size();
  while (end > begin && (value[end - 1] == ' ' || value[end - 1] == '\t' ||
                         value[end - 1] == '\n' || value[end - 1] == '\r' ||
                         value[end - 1] == '\f')) {
    end--;
  }
  return value.substr(begin, end - begin);
}

std::string ToLower(std::string_view value) {
  std::string result(value);
  std::transform(
      result.begin(), result.end(), result.begin(),
      [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return result;
}

size_t FindMatchingParenthesis(std::string_view value, size_t open_index) {
  int depth = 0;
  for (size_t i = open_index; i < value.size(); i++) {
    if (value[i] == '(') {
      depth++;
    } else if (value[i] == ')') {
      depth--;
      if (depth == 0) {
        return i;
      }
    }
  }
  return std::string_view::npos;
}

std::vector<std::string_view> SplitTopLevel(std::string_view value,
                                            char split) {
  std::vector<std::string_view> result;
  size_t start = 0;
  int depth = 0;
  for (size_t i = 0; i < value.size(); i++) {
    if (value[i] == '(') {
      depth++;
    } else if (value[i] == ')') {
      depth--;
    }
    if (value[i] == split && depth == 0) {
      const auto part = Trim(value.substr(start, i - start));
      if (part.empty()) {
        return {};
      }
      result.emplace_back(part);
      start = i + 1;
    }
  }
  const auto tail = Trim(value.substr(start));
  if (tail.empty()) {
    return {};
  }
  result.emplace_back(tail);
  return result;
}

std::u16string U8StringToU16(std::string_view u8_string) {
  return U32StringToU16(U8StringToU32(u8_string));
}

int32_t Utf16SourceOffsets::ToCodePoint(int32_t offset) const {
  const auto it = std::lower_bound(
      skipped_.begin(), skipped_.end(), offset,
      [](const auto& entry, int32_t value) { return entry.first < value; });
  return offset - static_cast<int32_t>(it - skipped_.begin());
}

int32_t Utf16SourceOffsets::ToUtf16(int32_t offset) const {
  const auto it = std::upper_bound(
      skipped_.begin(), skipped_.end(), offset,
      [](int32_t value, const auto& entry) { return value < entry.second; });
  return offset + static_cast<int32_t>(it - skipped_.begin());
}

std::string U16StringToU8(std::u16string_view u16_string) {
  return U16StringToU8(u16_string, nullptr);
}

std::string U16StringToU8(std::u16string_view u16_string,
                          Utf16SourceOffsets* offsets) {
  if (offsets)
    offsets->skipped_.clear();
  std::string utf8;
  utf8.reserve(u16_string.size());
  for (size_t i = 0; i < u16_string.size(); ++i) {
    uint32_t codepoint = u16_string[i];
    if (codepoint >= 0xD800 && codepoint <= 0xDBFF &&
        i + 1 < u16_string.size()) {
      const uint32_t low = u16_string[i + 1];
      if (low >= 0xDC00 && low <= 0xDFFF) {
        codepoint = ((codepoint - 0xD800) << 10) + (low - 0xDC00) + 0x10000;
        ++i;
      }
    }
    const bool omitted =
        codepoint == 0 || (codepoint >= 0xD800 && codepoint <= 0xDFFF);
    if (offsets && (omitted || codepoint > 0xffff)) {
      offsets->skipped_.emplace_back(i, i - offsets->skipped_.size());
    }
    if (omitted) {
      continue;
    }
    AppendUtf8(utf8, codepoint);
  }
  return utf8;
}

std::string U32StringToU8(std::u32string_view u32_string) {
  std::string utf8;
  utf8.reserve(u32_string.size());
  for (uint32_t utf32 : u32_string) {
    if (utf32 > 0x10FFFF) {
      return "";
    }
    AppendUtf8(utf8, utf32);
  }
  return utf8;
}

}  // namespace serval::markdown
