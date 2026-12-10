// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
package com.lynx.markdown;

import android.graphics.Typeface;
import android.graphics.drawable.Drawable;

public interface IResourceLoader {
  /** Return true to defer an offscreen image. Optional size is [width, height] in pixels. */
  default boolean measureImage(String source, float desireWidth,
                               float desireHeight, float maxWidth,
                               float maxHeight, float[] outSize) {
    return false;
  }

  /**
   * Return true to defer an offscreen view. Optional metrics are [width, height, baseline,
   * verticalAlign, verticalAlignLength]. Dimensions are in pixels. Use Constants.VERTICAL_ALIGN_*
   * for verticalAlign. It defaults to baseline.
   */
  default boolean measureInlineView(String id, int maxWidth, int widthMode,
                                    int maxHeight, int heightMode,
                                    float[] outMetrics) {
    return false;
  }

  /**
   * Return true to defer an offscreen formula. Optional metrics are [advance, ascent, descent]
   * in pixels, with a negative ascent.
   */
  default boolean measureFormula(String formula, float fontSize, float maxWidth,
                                 boolean displayMode, float[] outMetrics) {
    return false;
  }

  Drawable loadImage(String source);
  Typeface loadFont(String family, int weight, int style);
  IMarkdownViewHandle loadInlineView(String id);
  /** Return a ready formula or null to keep its literal source. Sizes are pixels. */
  default MarkdownFormulaRunDelegate loadFormula(String formula, float fontSize,
                                                 int color, float maxWidth,
                                                 boolean displayMode) {
    return null;
  }
}
