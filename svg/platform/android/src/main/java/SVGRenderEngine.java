// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

package com.lynx.serval.svg;

import android.graphics.Bitmap;
import android.graphics.DashPathEffect;
import android.graphics.Matrix;
import android.graphics.Path;
import android.graphics.Typeface;
import android.os.Build;
import android.text.BoringLayout;
import android.text.Layout;
import android.text.Spannable;
import android.text.SpannableString;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.SpannedString;
import android.text.TextPaint;
import android.text.TextUtils;
import android.text.style.AbsoluteSizeSpan;
import android.text.style.ForegroundColorSpan;
import android.text.style.MetricAffectingSpan;
import android.util.Log;
import androidx.annotation.Nullable;
import com.lynx.serval.svg.model.FillPaintModel;
import com.lynx.serval.svg.model.LinearGradientModel;
import com.lynx.serval.svg.model.RadialGradientModel;
import com.lynx.serval.svg.model.StopModel;
import com.lynx.serval.svg.model.StrokePaintModel;
import com.lynx.serval.svg.utils.PathUtils;

public class SVGRenderEngine {
  public static final String TAG = "SrSVGRenderEngine";
  public static final String SVG = "svg";
  public static final String RECT = "rect";
  public static final String LINE = "line";
  public static final String CIRCLE = "circle";
  public static final String PATH = "path";
  public static final String POLYGON = "polygon";
  public static final String POLYLINE = "polyline";
  public static final String ELLIPSE = "ellipse";
  public static final String IMAGE = "image";
  public static final String LINEAR_GRADIENT = "linearGradient";
  public static final String RADIAL_GRADIENT = "radialGradient";
  public static final String TRANSLATE = "translate";
  public static final String CLIP_PATH = "clipPath";
  public static final String SAVE = "save";
  public static final String RESTORE = "restore";
  public static final String DRAW = "draw";
  private static final String LYNX_SVG_THREAD = "lynx_svg_thread";
  private static final String LIB_SERVAL_SVG = "serval_svg";
  private static final int PATH_OP_DIFFERENCE = 0;
  private static final int PATH_OP_INTERSECT = 1;
  private static final int PATH_OP_UNION = 2;
  private static final int PATH_OP_XOR = 3;
  private static final int PATH_OP_REVERSE_DIFFERENCE = 4;
  public static final int JNI_OK = 0;
  private static volatile boolean sIsNativeLibraryLoaded = false;
  @Nullable private static volatile String sNativeLibraryLoadError = null;
  private static volatile SVGRenderEngine mInstance;

  @Nullable
  public static SVGRenderEngine getInstance() {
    if (mInstance == null) {
      synchronized (SVGRenderEngine.class) {
        if (mInstance == null) {
          SVGRenderEngine instance = new SVGRenderEngine();
          if (!instance.isNativeReady()) {
            return null;
          }
          mInstance = instance;
        }
      }
    }
    return mInstance;
  }

  private SVGRenderEngine() { loadNativeLibrary(); }

  public static boolean isNativeLibraryLoaded() {
    return sIsNativeLibraryLoaded;
  }

  @Nullable
  static String getNativeLibraryLoadError() {
    return sNativeLibraryLoadError;
  }

  private boolean isNativeReady() { return sIsNativeLibraryLoaded; }

  private void loadNativeLibrary() {
    if (sIsNativeLibraryLoaded) {
      return;
    }
    try {
      System.loadLibrary(LIB_SERVAL_SVG);
    } catch (UnsatisfiedLinkError error) {
      sNativeLibraryLoadError = error.getMessage();
      Log.e(TAG, "Loading native library fail: " + sNativeLibraryLoadError);
      return;
    }
    Log.i(TAG, "Loading native library successfully");
    sNativeLibraryLoadError = null;
    sIsNativeLibraryLoaded = true;
  }

  native SVGRender.SVGDiagnostic[] renderWithDiagnostics(
      SVGRender svgRender, String content, float left, float top, float width,
      float height, @Nullable String color);

  native SVGRender.SVGDiagnostic[] renderAtTimeWithDiagnostics(
      SVGRender svgRender, String content, float left, float top, float width,
      float height, @Nullable String color, double seconds);

  native long createSession(String content);

  native void destroySession(long handle);

  native boolean sessionHasAnimations(long handle);

  native double sessionAnimationTimelineEndSeconds(long handle);

  native void sessionStartAnimation(long handle);

  native void sessionStartAnimationAtFrameTimeNanos(long handle,
                                                    long frameTimeNanos);

  native void sessionStopAnimation(long handle);

  native void sessionResetAnimationClock(long handle);

  native boolean sessionIsAnimationRunning(long handle);

  native boolean sessionNeedsAnimationFrame(long handle);

  native boolean sessionOnFrameTimeNanos(long handle, long frameTimeNanos);

  native double sessionCurrentAnimationSeconds(long handle);

  native SVGRender.SVGDiagnostic[] renderSessionAtTimeWithDiagnostics(
      SVGRender svgRender, long handle, float left, float top, float width,
      float height, @Nullable String color, double seconds);

  native void renderSessionAtTime(SVGRender svgRender, long handle, float left,
                                  float top, float width, float height,
                                  @Nullable String color, double seconds);

  native void renderSessionCurrentFrame(SVGRender svgRender, long handle,
                                        float left, float top, float width,
                                        float height, @Nullable String color);

  native float[] calculateViewBoxTransform(float vpLeft, float vpTop,
                                           float vpWidth, float vpHeight,
                                           float vbLeft, float vbTop,
                                           float vbWidth, float vbHeight,
                                           int alignX, int alignY, int scale);

  public static FillPaintModel makeFillPaintModel(int type, String iri,
                                                  long color, int rule,
                                                  float opacity) {
    return new FillPaintModel(type, iri, color, opacity, rule);
  }

  public static StrokePaintModel makeStrokePaintModel(
      int type, String iri, long color, float width, float opacity,
      int strokeLineCap, int strokeLineJoin, float strokeMiterLimit,
      float strokeDashOffset, float[] strokeDashArray, int vectorEffect) {
    StrokePaintModel strokePaintModel = new StrokePaintModel(
        type, iri, color, width, opacity, strokeLineCap, strokeLineJoin,
        strokeMiterLimit, strokeDashOffset, strokeDashArray, vectorEffect);
    return strokePaintModel;
  }

  public static SpannableStringBuilder makeStringBuilder() {
    return new SpannableStringBuilder();
  }

  public static void appendSpan(SpannableStringBuilder builder, String str,
                                int color, float textSize) {
    appendSpan(builder, str, color, textSize, 400, false, null, 0, 0);
  }

  // Older callers supplied a single paint, used as the outline when width > 0.
  public static void appendSpan(SpannableStringBuilder builder, String str,
                                int color, float textSize, int weight,
                                boolean italic, @Nullable String[] families,
                                float outlineWidth) {
    appendSpan(builder, str, outlineWidth > 0 ? 0 : color, textSize, weight,
               italic, families, outlineWidth, color);
  }

  private static Typeface resolveTextFamily(String[] families) {
    // Compare like with like: an unknown name uses the fallback of the
    // String overload, which need not equal Typeface.DEFAULT on OEM devices.
    final Typeface fallback = Typeface.create((String)null, Typeface.NORMAL);
    for (String name : families) {
      if (name == null || name.isEmpty())
        continue;
      switch (name) {
        case "system-ui":
          return Typeface.DEFAULT;
        case "sans-serif":
        case "serif":
        case "monospace":
          return Typeface.create(name, Typeface.NORMAL);
        default:
          Typeface face = Typeface.create(name, Typeface.NORMAL);
          if (!fallback.equals(face))
            return face;
      }
    }
    return Typeface.DEFAULT;
  }

  public static void appendSpan(SpannableStringBuilder builder, String str,
                                int color, float textSize, int weight,
                                boolean italic, @Nullable String[] families,
                                float outlineWidth, int outlineColor) {
    if (TextUtils.isEmpty(str)) {
      return;
    }
    int len = str.length();

    SpannableString spannableString = new SpannableString(str);
    // set color
    spannableString.setSpan(new ForegroundColorSpan(color), 0, len,
                            Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
    if (families != null || weight != 400 || italic) {
      Typeface base =
          families == null ? Typeface.DEFAULT : resolveTextFamily(families);
      final Typeface face =
          Build.VERSION.SDK_INT >= 28
              ? Typeface.create(base, weight, italic)
              : Typeface.create(
                    base, (weight >= 600 ? Typeface.BOLD : Typeface.NORMAL) |
                              (italic ? Typeface.ITALIC : Typeface.NORMAL));
      spannableString.setSpan(new MetricAffectingSpan() {
        @Override
        public void updateMeasureState(TextPaint paint) {
          paint.setTypeface(face);
        }
        @Override
        public void updateDrawState(TextPaint paint) {
          updateMeasureState(paint);
        }
      }, 0, len, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
    }
    if (outlineWidth > 0) {
      spannableString.setSpan(
          new SVGTextCanvas.Outline(outlineColor, outlineWidth), 0, len,
          Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
    }
    //set size
    spannableString.setSpan(new AbsoluteSizeSpan((int)textSize, true), 0, len,
                            Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);

    builder.append(spannableString);
  }

  public static Path makeMutablePath() { return new Path(); }

  public static Path makeRectPath(float x, float y, float rx, float ry,
                                  float width, float height) {
    return PathUtils.makeRectPath(x, y, rx, ry, width, height, x + width,
                                  y + height);
  }

  public static Path makeCirclePath(float cx, float cy, float r) {
    return PathUtils.makeCirclePath(cx, cy, r);
  }

  public static Path makeLinePath(float startX, float startY, float endX,
                                  float endY) {
    return PathUtils.makeLinePath(startX, startY, endX, endY);
  }

  public static Path makeEllipsePath(float centerX, float centerY,
                                     float radiusX, float radiusY) {
    return PathUtils.makeEllipsePath(centerX, centerY, radiusX, radiusY);
  }

  public static Path makePolygonPath(float[] points) {
    return PathUtils.makePolygonPath(points, true);
  }

  public static Path makePath(byte[] ops, float[] values) {
    return PathUtils.makePath(ops, values);
  }

  public static Path makePolyLinePath(float[] points) {
    return PathUtils.makePolygonPath(points, false);
  }

  public static Path makeStrokePath(Path src, float width, int cap, int join,
                                    float miter, float dashOffset,
                                    float[] dashArray) {
    if (src == null)
      return null;
    android.graphics.Paint paint = new android.graphics.Paint();
    paint.setStyle(android.graphics.Paint.Style.STROKE);
    paint.setStrokeWidth(width);

    if (cap == 0)
      paint.setStrokeCap(android.graphics.Paint.Cap.BUTT);
    else if (cap == 1)
      paint.setStrokeCap(android.graphics.Paint.Cap.ROUND);
    else
      paint.setStrokeCap(android.graphics.Paint.Cap.SQUARE);

    if (join == 0)
      paint.setStrokeJoin(android.graphics.Paint.Join.MITER);
    else if (join == 1)
      paint.setStrokeJoin(android.graphics.Paint.Join.ROUND);
    else
      paint.setStrokeJoin(android.graphics.Paint.Join.BEVEL);

    paint.setStrokeMiter(miter);
    if (dashArray != null && dashArray.length > 0) {
      paint.setPathEffect(new DashPathEffect(dashArray, dashOffset));
    }

    Path dst = new Path();
    paint.getFillPath(src, dst);
    return dst;
  }

  public static Path makeTransformedStrokePath(Path src, float[] form,
                                               float width, int cap, int join,
                                               float miter, float dashOffset,
                                               float[] dashArray) {
    if (src == null || form == null || form.length != 6)
      return null;
    float[] formValue = new float[] {
        form[0], form[2], form[4], form[1], form[3], form[5], 0.f, 0.f, 1.f};
    Matrix matrix = new Matrix();
    matrix.setValues(formValue);
    Path transformedPath = new Path();
    src.transform(matrix, transformedPath);
    return makeStrokePath(transformedPath, width, cap, join, miter, dashOffset,
                          dashArray);
  }

  public static void setFillType(Path path, int rule) {
    if (path != null) {
      path.setFillType(rule == 1 ? Path.FillType.EVEN_ODD
                                 : Path.FillType.WINDING);
    }
  }

  public static void op(Path path1, Path path2, int type) {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.KITKAT) {
      Path.Op op = Path.Op.UNION;
      switch (type) {
        case PATH_OP_DIFFERENCE:
          op = Path.Op.DIFFERENCE;
          break;
        case PATH_OP_INTERSECT:
          op = Path.Op.INTERSECT;
          break;
        case PATH_OP_UNION:
          op = Path.Op.UNION;
          break;
        case PATH_OP_XOR:
          op = Path.Op.XOR;
          break;
        case PATH_OP_REVERSE_DIFFERENCE:
          op = Path.Op.REVERSE_DIFFERENCE;
          break;
        default:
          break;
      }
      path1.op(path2, op);
    }
  }

  public static StopModel makeStopModel(float offset, long color,
                                        float opacity) {
    return new StopModel(offset, color, opacity);
  }

  public static void makeLinearGradient(SVGRender render, String id,
                                        float[] transform, int spreadModel,
                                        float x1, float x2, float y1, float y2,
                                        int gradientType, StopModel[] models) {
    if (render != null) {
      LinearGradientModel linearGradientModel = new LinearGradientModel();
      linearGradientModel.mType = gradientType;
      linearGradientModel.mTransform = transform;
      linearGradientModel.mStopModels = models;
      linearGradientModel.mX1 = x1;
      linearGradientModel.mX2 = x2;
      linearGradientModel.mY1 = y1;
      linearGradientModel.mY2 = y2;
      linearGradientModel.mSpreadMode = spreadModel;
      render.addGradientModel(id, LINEAR_GRADIENT, linearGradientModel);
    }
  }

  public static void makeRadialGradient(SVGRender render, String id,
                                        float[] transForm, int spreadModel,
                                        float cx, float cy, float fr, float fx,
                                        float fy, int gradientType,
                                        StopModel[] models) {
    if (render != null) {
      RadialGradientModel gradientModel = new RadialGradientModel();
      gradientModel.mType = gradientType;
      gradientModel.mTransform = transForm;
      gradientModel.mStopModels = models;
      gradientModel.mSpreadMode = spreadModel;
      gradientModel.mCx = cx;
      gradientModel.mCy = cy;
      gradientModel.mFr = fr;
      gradientModel.mFx = fx;
      gradientModel.mFy = fy;
      render.addGradientModel(id, RADIAL_GRADIENT, gradientModel);
    }
  }

  public static void layout(float max_width) {}
}
