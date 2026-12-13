// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

#ifndef MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_BOX_STYLE_H_
#define MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_BOX_STYLE_H_

#include <cstdint>

namespace serval::markdown {

// Resolved lengths in CSS shorthand order.
struct LayoutEdges {
  float top_{0};
  float right_{0};
  float bottom_{0};
  float left_{0};
};

struct LayoutBoxStyle {
  LayoutEdges margin_{};
  LayoutEdges padding_{};

  // Solid borders share one color and radius. An absent side has zero width.
  LayoutEdges border_width_{};
  uint32_t border_color_{0};
  float border_radius_{0};

  float min_width_{0};  // Table minimum width.
  float max_width_{0};  // Non-positive means unconstrained.
};

}  // namespace serval::markdown
#endif  // MARKDOWN_INCLUDE_MARKDOWN_LAYOUT_MARKDOWN_LAYOUT_BOX_STYLE_H_
