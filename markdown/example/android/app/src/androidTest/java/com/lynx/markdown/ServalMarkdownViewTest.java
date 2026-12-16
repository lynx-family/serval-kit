// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
package com.lynx.markdown;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertTrue;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import androidx.test.annotation.UiThreadTest;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;
import org.junit.Test;
import org.junit.runner.RunWith;

@RunWith(AndroidJUnit4.class)
public class ServalMarkdownViewTest {
  @Test
  @UiThreadTest
  public void imageLoaderReceivesSupplementaryCharacters() {
    ServalMarkdownView view = new ServalMarkdownView(getContext());
    try {
      String url = "https://example.org/😀.png";
      AtomicReference<String> loaded = new AtomicReference<>();
      view.setResourceLoader(new IResourceLoader() {
        @Override
        public Drawable loadImage(String source) {
          loaded.set(source);
          return new ColorDrawable();
        }

        @Override
        public Typeface loadFont(String family, int weight, int style) {
          return null;
        }

        @Override
        public IMarkdownViewHandle loadInlineView(String id) {
          return null;
        }
      });
      view.setContent("![image](" + url + ")");
      view.getMarkdownMeasurer().measure(
          View.MeasureSpec.makeMeasureSpec(600, View.MeasureSpec.EXACTLY), 0);
      assertEquals(url, loaded.get());
    } finally {
      view.destroy();
    }
  }

  @Test
  @UiThreadTest
  public void sourceRangesUseUtf16AcrossTheAndroidBridge() {
    ServalMarkdownView view = new ServalMarkdownView(getContext());
    try {
      String block = "```\ncode😀\n```";
      String source = "😀abc😀z\0\uD800x\uDC00y\n\n" + block + "\0\n\ntail";
      view.setContent(source);
      MarkdownMeasurer measurer = view.getMarkdownMeasurer();
      int width =
          View.MeasureSpec.makeMeasureSpec(600, View.MeasureSpec.EXACTLY);
      measurer.measure(width, 0);
      measurer.align(0, 0);
      long now = System.nanoTime();
      measurer.onLayoutFrame(now);
      view.onRendererFrame(now);
      long[] ranges = view.getSyntaxSourceRanges("codeBlock");
      assertEquals(1, ranges.length);
      int start = MarkdownValuePack.unpackPairFirst(ranges[0]);
      int end = MarkdownValuePack.unpackPairSecond(ranges[0]);
      assertEquals(block + "\0", source.substring(start, end));
      String content = view.getContent();
      assertEquals("😀abc😀z  x y\n\n" + block + " \n\ntail", content);
      assertEquals(block + " ", content.substring(start, end));
      assertEquals("abc😀", view.getContent(2, 7, Constants.INDEX_TYPE_SOURCE));
      assertEquals("abc😀", view.getContent(1, 5, Constants.INDEX_TYPE_CHAR));
    } finally {
      view.destroy();
    }
  }

  @Test
  public void pendingFormulaRemeasuresAndDrawsWithOriginalSource()
      throws InterruptedException {
    class Formula
        extends MarkdownFormulaRunDelegate implements IResourceLoader {
      boolean ready;
      int draws;
      @Override
      public float getAdvance() {
        return 36;
      }
      @Override
      public float getAscent() {
        return -12;
      }
      @Override
      public float getDescent() {
        return 4;
      }
      @Override
      public void draw(Canvas canvas, Rect rect) {
        assertEquals(36, rect.width());
        assertEquals(16, rect.height());
        ++draws;
      }
      @Override
      public MarkdownFormulaRunDelegate loadFormula(String text, float size,
                                                    int color, float width,
                                                    boolean display) {
        assertEquals("𝑥_1", text);
        assertTrue(size > 0 && width > 0 && !display);
        return ready ? this : null;
      }
      @Override
      public Drawable loadImage(String src) {
        return null;
      }
      @Override
      public Typeface loadFont(String name, int weight, int style) {
        return null;
      }
      @Override
      public IMarkdownViewHandle loadInlineView(String id) {
        return null;
      }
    }
    Formula formula = new Formula();
    AtomicReference<ServalMarkdownView> owner = new AtomicReference<>();
    AtomicReference<Handler> layoutHandler = new AtomicReference<>();
    CountDownLatch requested = new CountDownLatch(1);
    Runnable layout = () -> {
      ServalMarkdownView view = owner.get();
      int width =
          View.MeasureSpec.makeMeasureSpec(240, View.MeasureSpec.EXACTLY);
      view.getMarkdownMeasurer().measure(width, 0);
      view.getMarkdownMeasurer().align(0, 0);
      long now = System.nanoTime();
      view.getMarkdownMeasurer().onLayoutFrame(now);
      view.onRendererFrame(now);
      view.layout(0, 0, 240, 80);
    };
    InstrumentationRegistry.getInstrumentation().runOnMainSync(() -> {
      ServalMarkdownView view = new ServalMarkdownView(getContext());
      owner.set(view);
      layoutHandler.set(new Handler(Looper.myLooper()));
      view.disableInternalVSync(true);
      view.setExternalRenderRegion(true);
      view.setRenderRegion(new RectF(0, 0, 240, 80));
      view.setResourceLoader(formula);
      view.setContent("a$𝑥_1$b");
      layout.run();
      assertEquals("$", view.getContent(1, 2, Constants.INDEX_TYPE_CHAR));
      view.getMarkdownMeasurer().setRequestMeasureCallback(
          requested::countDown);
    });
    layoutHandler.get().post(() -> {
      formula.ready = true;
      owner.get().getMarkdownMeasurer().markDirty();
    });
    assertTrue(requested.await(5, TimeUnit.SECONDS));
    InstrumentationRegistry.getInstrumentation().runOnMainSync(() -> {
      ServalMarkdownView view = owner.get();
      layout.run();
      assertEquals("$𝑥_1$", view.getContent(1, 2, Constants.INDEX_TYPE_CHAR));
      view.draw(
          new Canvas(Bitmap.createBitmap(240, 80, Bitmap.Config.ARGB_8888)));
      assertTrue(formula.draws > 0);
      MarkdownResourceManager resources =
          view.getMarkdownMeasurer().getResourceManager();
      Drawable image = new ColorDrawable();
      int imageId = resources.add(image);
      int formulaId = resources.addFormula(formula);
      assertNotEquals(imageId >>> 24, formulaId >>> 24);
      assertEquals(image, resources.getRunDelegate(imageId));
      assertEquals(formula, resources.getFormula(formulaId));
      resources.releaseFormula(formulaId);
      assertEquals(imageId, resources.add(image));
      view.destroy();
    });
  }

  private static final class ThreadCheckingMarkdownView
      extends ServalMarkdownView {
    int requestLayoutCount;

    ThreadCheckingMarkdownView(Context context) { super(context); }

    @Override
    protected CustomDrawView createCustomView() {
      assertEquals(Looper.getMainLooper(), Looper.myLooper());
      return super.createCustomView();
    }

    @Override
    protected CustomDrawView createRegionView() {
      assertEquals(Looper.getMainLooper(), Looper.myLooper());
      return super.createRegionView();
    }

    @Override
    protected void removeSubView(View view) {
      assertEquals(Looper.getMainLooper(), Looper.myLooper());
      super.removeSubView(view);
    }

    @Override
    public void requestLayout() {
      assertEquals(Looper.getMainLooper(), Looper.myLooper());
      ++requestLayoutCount;
      super.requestLayout();
    }
  }

  private Context getContext() {
    return InstrumentationRegistry.getInstrumentation().getTargetContext();
  }

  private void runOnLayoutThread(Runnable action) throws InterruptedException {
    AtomicReference<Throwable> error = new AtomicReference<>();
    Thread thread = new Thread(() -> {
      try {
        action.run();
      } catch (Throwable exception) {
        error.set(exception);
      }
    }, "Lynx_Layout0");
    thread.start();
    thread.join();
    if (error.get() != null) {
      throw new AssertionError(error.get());
    }
  }

  @Test
  @UiThreadTest
  public void updatesRegionViewsOnUIThread() throws InterruptedException {
    ThreadCheckingMarkdownView view =
        new ThreadCheckingMarkdownView(getContext());
    view.disableInternalVSync(true);
    MarkdownMeasurer measurer = view.getMarkdownMeasurer();
    measurer.setRequestMeasureCallback(() -> {});
    runOnLayoutThread(() -> {
      measurer.setContent("first\n\nsecond");
      measurer.measure(
          View.MeasureSpec.makeMeasureSpec(300, View.MeasureSpec.EXACTLY), 0);
    });

    assertEquals(0, view.getChildCount());
    view.setEnableRegionView(true);
    view.setExternalRenderRegion(true);
    view.setRenderRegion(new RectF(0, 0, 300, 200));
    view.onRendererFrame(0);
    assertTrue(view.getChildCount() > 0);
    view.setEnableRegionView(false);
    assertEquals(0, view.getChildCount());
    view.destroy();
  }

  @Test
  public void postsLayoutRequestsFromLayoutThread()
      throws InterruptedException {
    AtomicReference<ThreadCheckingMarkdownView> reference =
        new AtomicReference<>();
    InstrumentationRegistry.getInstrumentation().runOnMainSync(() -> {
      ThreadCheckingMarkdownView view =
          new ThreadCheckingMarkdownView(getContext());
      view.disableInternalVSync(true);
      view.requestLayoutCount = 0;
      reference.set(view);
    });
    ThreadCheckingMarkdownView view = reference.get();
    runOnLayoutThread(() -> view.getMarkdownMeasurer().markDirty());
    InstrumentationRegistry.getInstrumentation().waitForIdleSync();
    InstrumentationRegistry.getInstrumentation().runOnMainSync(() -> {
      assertTrue(view.requestLayoutCount > 0);
      view.destroy();
    });
  }

  @Test
  @UiThreadTest
  public void destroysInternallyCreatedMeasurer() {
    ServalMarkdownView view = new ServalMarkdownView(getContext());
    MarkdownMeasurer measurer = view.getMarkdownMeasurer();
    assertNotEquals(0, measurer.getNativeInstance());

    view.destroy();
    view.destroy();

    assertEquals(0, measurer.getNativeInstance());
  }

  @Test
  @UiThreadTest
  public void preservesExternallyCreatedMeasurer() {
    MarkdownMeasurer measurer = new MarkdownMeasurer(getContext());
    ServalMarkdownView view = new ServalMarkdownView(getContext(), false);
    view.setMarkdownMeasurer(measurer);
    long instance = measurer.getNativeInstance();

    view.destroy();

    assertEquals(instance, measurer.getNativeInstance());
    measurer.setContent("measured after view destruction");
    int widthSpec =
        View.MeasureSpec.makeMeasureSpec(300, View.MeasureSpec.EXACTLY);
    long result = measurer.measure(widthSpec, 0);
    assertTrue(MarkdownValuePack.unpackMeasureResultHeight(result) > 0);
    measurer.destroy();
  }

  @Test
  @UiThreadTest
  public void allowsExternalMeasurerToBeDestroyedBeforeView() {
    MarkdownMeasurer measurer = new MarkdownMeasurer(getContext());
    ServalMarkdownView view = new ServalMarkdownView(getContext(), false);
    view.setMarkdownMeasurer(measurer);

    measurer.destroy();
    view.destroy();
    view.destroy();

    assertEquals(0, measurer.getNativeInstance());
  }

  @Test
  @UiThreadTest
  public void rebindsExternalMeasurerAfterViewDestruction() {
    MarkdownMeasurer measurer = new MarkdownMeasurer(getContext());
    measurer.setContent("rebound markdown");
    ServalMarkdownView first = new ServalMarkdownView(getContext(), false);
    first.setMarkdownMeasurer(measurer);
    first.destroy();

    ServalMarkdownView second = new ServalMarkdownView(getContext(), false);
    second.setMarkdownMeasurer(measurer);
    int widthSpec =
        View.MeasureSpec.makeMeasureSpec(300, View.MeasureSpec.EXACTLY);
    second.measure(widthSpec, 0);

    assertTrue(second.getMeasuredHeight() > 0);
    second.destroy();
    measurer.destroy();
  }

  @Test
  @UiThreadTest
  public void destroysExternalMeasurerAndViewOnDifferentThreads()
      throws InterruptedException {
    for (int i = 0; i < 100; ++i) {
      MarkdownMeasurer measurer = new MarkdownMeasurer(getContext());
      ServalMarkdownView view = new ServalMarkdownView(getContext(), false);
      view.setMarkdownMeasurer(measurer);
      CountDownLatch start = new CountDownLatch(1);
      Thread layoutThread = new Thread(() -> {
        try {
          start.await();
        } catch (InterruptedException exception) {
          throw new AssertionError(exception);
        }
        measurer.destroy();
      });
      layoutThread.start();

      start.countDown();
      view.destroy();
      layoutThread.join();

      assertEquals(0, measurer.getNativeInstance());
    }
  }
}
