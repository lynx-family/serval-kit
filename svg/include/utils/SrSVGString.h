// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef SVG_INCLUDE_UTILS_SRSVGSTRING_H_
#define SVG_INCLUDE_UTILS_SRSVGSTRING_H_

#include <string>
#include <string_view>

namespace serval::svg {

// Each grammar defines its own whitespace (e.g. XML vs CSS vs SMIL).
inline std::string_view TrimAscii(std::string_view s,
                                  std::string_view whitespace) {
  const auto first = s.find_first_not_of(whitespace);
  return first == s.npos
             ? std::string_view{}
             : s.substr(first, s.find_last_not_of(whitespace) - first + 1);
}

inline std::string LowerAscii(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'A' && c <= 'Z')
      c += 'a' - 'A';
  return out;
}

}  // namespace serval::svg
#endif  // SVG_INCLUDE_UTILS_SRSVGSTRING_H_
