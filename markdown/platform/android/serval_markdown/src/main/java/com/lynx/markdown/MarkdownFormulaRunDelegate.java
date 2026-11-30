// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
package com.lynx.markdown;

import android.graphics.Canvas;
import android.graphics.Rect;

/** A formula measured in physical pixels and drawn on the rendering thread. */
public abstract class MarkdownFormulaRunDelegate {
  public abstract float getAscent();
  public abstract float getDescent();
  public abstract float getAdvance();
  public abstract void draw(Canvas canvas, Rect rect);
}
