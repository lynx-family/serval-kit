// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

package com.lynx.serval.svg;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.os.Build;
import android.text.Layout;
import android.text.Spanned;
import android.text.TextPaint;
import android.text.style.CharacterStyle;

/**
 * Paint an SVG text-only Layout. Android emits positioned glyph runs using a single Paint.
 * Replay each emitted run with its stroke before advancing to the next. Unlike a
 * ReplacementSpan this preserves bidi context, shaping and fractional advances.
 */
final class SVGTextCanvas {
  private SVGTextCanvas() {}

  static final class Outline extends CharacterStyle {
    final int color;
    final float width;

    Outline(int color, float width) {
      this.color = color;
      this.width = width;
    }

    @Override
    public void updateDrawState(TextPaint p) {
      if (Build.VERSION.SDK_INT < 23) {
        applySinglePaint(p);
        return;
      }
      // SVG has no URLSpan or other consumer of linkColor. Carry the second
      // color in the TextPaint that Layout copies for this character style.
      p.linkColor = color;
      p.setStrokeWidth(width);
    }

    // Layout uses private drawTextRun overloads on older releases. Draw
    // directly on the destination using the one paint available per run.
    void applySinglePaint(TextPaint p) {
      if (p.getAlpha() == 0) {
        p.setColor(color);
        p.setStyle(Paint.Style.STROKE);
      } else if (p.getColor() == color) {
        p.setStyle(Paint.Style.FILL_AND_STROKE);
      }
      p.setStrokeWidth(width);
    }
  }

  static void draw(Layout layout, Canvas target, Spanned text) {
    if (Build.VERSION.SDK_INT >= 23 &&
        text.nextSpanTransition(-1, text.length(), Outline.class) <
            text.length()) {
      layout.draw(new RunCanvas(target));
    } else {
      layout.draw(target);
    }
  }

  @android.annotation.TargetApi(23)
  private static final class RunCanvas extends Canvas {
    private final Canvas target;
    private final Paint stroke = new Paint();
    private RunCanvas(Canvas target) { this.target = target; }

    // The caller already translated the real canvas to the anchored baseline.
    @Override
    public boolean getClipBounds(Rect bounds) {
      return target.getClipBounds(bounds);
    }
    @Override
    public void translate(float dx, float dy) {
      target.translate(dx, dy);
    }

    private boolean hasOutline(Paint p) {
      if (!(p instanceof TextPaint) || p.getStrokeWidth() <= 0)
        return false;
      int color = ((TextPaint)p).linkColor;
      if ((color >>> 24) == 0)
        return false;
      stroke.set(p);
      stroke.setStyle(Paint.Style.STROKE);
      stroke.setColor(color);
      return true;
    }

    @Override
    public void drawTextRun(CharSequence s, int start, int end, int cs, int ce,
                            float x, float y, boolean rtl, Paint p) {
      if (p.getAlpha() != 0)
        target.drawTextRun(s, start, end, cs, ce, x, y, rtl, p);
      if (hasOutline(p))
        target.drawTextRun(s, start, end, cs, ce, x, y, rtl, stroke);
    }
    @Override
    public void drawTextRun(char[] s, int index, int count, int ci, int cc,
                            float x, float y, boolean rtl, Paint p) {
      if (p.getAlpha() != 0)
        target.drawTextRun(s, index, count, ci, cc, x, y, rtl, p);
      if (hasOutline(p))
        target.drawTextRun(s, index, count, ci, cc, x, y, rtl, stroke);
    }
    @Override
    public void drawText(CharSequence s, int start, int end, float x, float y,
                         Paint p) {
      if (p.getAlpha() != 0)
        target.drawText(s, start, end, x, y, p);
      if (hasOutline(p))
        target.drawText(s, start, end, x, y, stroke);
    }
    @Override
    public void drawText(String s, int start, int end, float x, float y,
                         Paint p) {
      if (p.getAlpha() != 0)
        target.drawText(s, start, end, x, y, p);
      if (hasOutline(p))
        target.drawText(s, start, end, x, y, stroke);
    }
    @Override
    public void drawText(String s, float x, float y, Paint p) {
      drawText(s, 0, s.length(), x, y, p);
    }
    @Override
    public void drawText(char[] s, int index, int count, float x, float y,
                         Paint p) {
      if (p.getAlpha() != 0)
        target.drawText(s, index, count, x, y, p);
      if (hasOutline(p))
        target.drawText(s, index, count, x, y, stroke);
    }
  }
}
