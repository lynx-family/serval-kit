// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
package com.lynx.serval.svg;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.os.Build;
import android.text.Layout;
import android.text.SpannableStringBuilder;
import android.text.StaticLayout;
import android.text.TextPaint;
import org.junit.Test;

public class TextOutlineTest {
  @Test
  public void legacySinglePaintKeepsVisibleInk() {
    SVGTextCanvas.Outline outline = new SVGTextCanvas.Outline(Color.RED, 3);
    TextPaint paint = new TextPaint();
    paint.setColor(Color.GREEN);
    outline.applySinglePaint(paint);
    assertEquals(Color.GREEN, paint.getColor());
    assertEquals(android.graphics.Paint.Style.FILL, paint.getStyle());
    paint.setColor(Color.RED);
    outline.applySinglePaint(paint);
    assertEquals(android.graphics.Paint.Style.FILL_AND_STROKE,
                 paint.getStyle());
    paint.setColor(Color.TRANSPARENT);
    outline.applySinglePaint(paint);
    assertEquals(Color.RED, paint.getColor());
    assertEquals(android.graphics.Paint.Style.STROKE, paint.getStyle());
    assertEquals(3f, paint.getStrokeWidth(), 0f);
  }

  @Test
  public void outlinedAndPlainSpansReachDestination() {
    SpannableStringBuilder text = new SpannableStringBuilder();
    SVGRenderEngine.appendSpan(text, "H", Color.GREEN, 32, 400, false, null, 1,
                               Color.RED);
    SVGRenderEngine.appendSpan(text, "H", Color.BLUE, 32);
    SVGRenderEngine.appendSpan(text, "H", Color.TRANSPARENT, 32, 400, false,
                               null, 2, Color.MAGENTA);
    TextPaint paint = new TextPaint(TextPaint.ANTI_ALIAS_FLAG);
    StaticLayout layout = new StaticLayout(
        text, paint, 200, Layout.Alignment.ALIGN_NORMAL, 1, 0, false);
    Bitmap pixels = Bitmap.createBitmap(200, 80, Bitmap.Config.ARGB_8888);
    SVGTextCanvas.draw(layout, new Canvas(pixels), text);
    boolean green = false, blue = false, magenta = false, red = false;
    for (int y = 0; y < pixels.getHeight(); ++y) {
      for (int x = 0; x < pixels.getWidth(); ++x) {
        int c = pixels.getPixel(x, y);
        if (Color.alpha(c) > 64) {
          green |= Color.green(c) > 128 && Color.red(c) < 64;
          blue |= Color.blue(c) > 128 && Color.red(c) < 64;
          magenta |= Color.blue(c) > 128 && Color.red(c) > 128;
          red |=
              Color.red(c) > 128 && Color.blue(c) < 64 && Color.green(c) < 64;
        }
      }
    }
    pixels.recycle();
    assertTrue("combined fill, adjacent plain text and stroke-only text",
               green && blue && magenta);
    assertTrue("two-color outline on API 23+",
               Build.VERSION.SDK_INT < 23 || red);
  }
}
