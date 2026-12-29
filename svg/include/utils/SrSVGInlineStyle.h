// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_UTILS_SRSVGINLINESTYLE_H_
#define SVG_INCLUDE_UTILS_SRSVGINLINESTYLE_H_

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "utils/SrSVGString.h"

namespace serval::svg::css {

inline bool Space(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\f' || c == '\r';
}

inline std::string_view Trim(std::string_view s) {
  return TrimAscii(s, " \t\r\n\f");
}

inline bool NameStart(unsigned char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
         c >= 0x80;
}

inline bool Digit(char c) {
  return c >= '0' && c <= '9';
}

inline bool IsGenericFamily(std::string_view word) {
  constexpr std::string_view names[] = {
      "serif",     "sans-serif", "monospace",     "cursive",      "fantasy",
      "system-ui", "ui-serif",   "ui-sans-serif", "ui-monospace", "ui-rounded",
      "emoji",     "math",       "fangsong"};
  return std::find(std::begin(names), std::end(names), word) != std::end(names);
}

// The supported <family-name> subset: a string, or one or more CSS
// identifiers. Do not treat an arbitrary nonempty value as a platform font.
inline bool ParseFontFamilies(std::string_view s,
                              std::vector<std::string>& out) {
  while (true) {
    s = Trim(s);
    if (s.empty())
      return false;
    std::string name;
    if (s.front() == '\'' || s.front() == '"') {
      const char quote = s.front();
      s.remove_prefix(1);
      while (!s.empty() && s.front() != quote) {
        if (s.front() == '\n' || s.front() == '\r' || s.front() == '\f')
          return false;
        if (s.front() == '\\') {
          s.remove_prefix(1);
          if (s.empty())
            return false;
        }
        name += s.front();
        s.remove_prefix(1);
      }
      if (s.empty() || name.empty())
        return false;
      s.remove_prefix(1);
      s = Trim(s);
    } else {
      while (true) {
        size_t n = 0;
        if (s.front() == '-')
          ++n;
        if (n == s.size() || !(NameStart(s[n]) || (n && s[n] == '-')))
          return false;
        for (++n;
             n < s.size() && (NameStart(s[n]) || Digit(s[n]) || s[n] == '-');
             ++n) {}
        auto word = s.substr(0, n);
        const auto lower = LowerAscii(word);
        if (lower == "inherit" || lower == "initial" || lower == "unset" ||
            lower == "revert" || lower == "revert-layer" || lower == "default")
          return false;
        if (!name.empty())
          name += ' ';
        name += word;
        s.remove_prefix(n);
        if (!s.empty() && !Space(s.front()) && s.front() != ',')
          return false;
        s = Trim(s);
        if (s.empty() || s.front() == ',')
          break;
      }
      const auto lower = LowerAscii(name);
      if (IsGenericFamily(lower))
        name = lower;
    }
    out.push_back(std::move(name));
    if (s.empty())
      return true;
    if (s.front() != ',')
      return false;
    s.remove_prefix(1);
  }
}

// Emit applicable declarations in source order. A top-level '!' either marks
// an unsupported priority or an invalid value; in both cases skip that item.
// A semicolon or "!important" inside a string/function is data.
template <typename Emit>
void ForEachDeclaration(std::string_view text, Emit emit) {
  std::string item;
  constexpr auto missing = std::string::npos;
  size_t colon = missing;
  std::string closers;
  char quote = 0;
  bool invalid = false;
  auto finish = [&] {
    if (!invalid && colon != missing) {
      std::string_view part(item);
      auto name = Trim(part.substr(0, colon));
      auto value = Trim(part.substr(colon + 1));
      if (!name.empty() && !value.empty())
        emit(name, value);
    }
    item.clear();
    colon = missing;
    invalid = false;
  };
  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '\\' && i + 1 < text.size()) {
      item += c;
      item += text[++i];
      continue;
    }
    if (quote) {
      if (c == quote)
        quote = 0;
      else if (c == '\n' || c == '\r' || c == '\f') {
        invalid = true;
        quote = 0;
      }
    } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
      const auto end = text.find("*/", i + 2);
      item += ' ';  // Keep tokens on either side distinct.
      if (end == missing)
        break;
      i = end + 1;
      continue;
    } else if (c == '"' || c == '\'') {
      quote = c;
    } else if (c == '(' || c == '[' || c == '{') {
      closers += c == '(' ? ')' : c == '[' ? ']' : '}';
    } else if (c == ')' || c == ']' || c == '}') {
      if (!closers.empty() && c == closers.back())
        closers.pop_back();
      else
        invalid = true;
    } else if (closers.empty()) {
      if (c == ';') {
        finish();
        continue;
      }
      if (c == ':' && colon == missing)
        colon = item.size();
      if (c == '!')
        invalid = true;
    }
    item += c;
  }
  if (!quote && closers.empty())
    finish();
}

}  // namespace serval::svg::css
#endif  // SVG_INCLUDE_UTILS_SRSVGINLINESTYLE_H_
