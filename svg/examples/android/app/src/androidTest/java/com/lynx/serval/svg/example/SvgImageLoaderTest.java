// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
package com.lynx.serval.svg.example;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RenderNode;
import android.graphics.drawable.Drawable;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.util.Base64;
import android.widget.ImageView;
import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.filters.SdkSuppress;
import androidx.test.platform.app.InstrumentationRegistry;
import com.lynx.serval.svg.SVGDrawable;
import com.lynx.serval.svg.SVGRender;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.lang.reflect.Field;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.Executor;
import java.util.concurrent.FutureTask;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.Test;
import org.junit.runner.RunWith;

@RunWith(AndroidJUnit4.class)
public class SvgImageLoaderTest {
  @Test
  public void asyncImage_repaintsDirectAndRepeatedPatternFromOneDownload()
      throws Exception {
    Context context =
        InstrumentationRegistry.getInstrumentation().getTargetContext();
    String image = "<image width='100%' height='100%' "
                   + "href='https://example.com/image.png'/>";
    String[] contents = {
        "<svg viewBox='0 0 200 200'>" + image + "</svg>",
        "<svg viewBox='0 0 200 200'><defs><pattern id='p' "
            + "patternUnits='userSpaceOnUse' width='50' height='50'>" + image +
            "</pattern></defs><circle cx='100' cy='100' r='100' "
            + "fill='url(#p)'/></svg>"};
    Bitmap source = Bitmap.createBitmap(16, 16, Bitmap.Config.ARGB_8888);
    source.eraseColor(Color.RED);
    Paint blue = new Paint();
    blue.setColor(Color.BLUE);
    new Canvas(source).drawRect(8, 0, 16, 16, blue);
    AtomicInteger downloads = new AtomicInteger();
    AtomicBoolean workerThread = new AtomicBoolean();
    CountDownLatch started = new CountDownLatch(1);
    CountDownLatch release = new CountDownLatch(1);
    CountDownLatch ready = new CountDownLatch(2);
    SvgImageLoader loader = new SvgImageLoader(url -> {
      downloads.incrementAndGet();
      workerThread.set(Looper.myLooper() != Looper.getMainLooper());
      started.countDown();
      try {
        if (!release.await(5, TimeUnit.SECONDS)) {
          throw new IOException("Test image was not released.");
        }
      } catch (InterruptedException e) {
        Thread.currentThread().interrupt();
        throw new IOException(e);
      }
      return source;
    });
    SvgPreview[] previews = new SvgPreview[2];
    PreviewImageView[] views = new PreviewImageView[2];
    try {
      onMain(() -> {
        for (int i = 0; i < contents.length; ++i) {
          PreviewImageView view = new PreviewImageView(context);
          views[i] = view;
          previews[i] = new SvgPreview(contents[i], null, view, loader);
          view.onDrawableInvalidated = () -> {
            assertEquals(Looper.getMainLooper(), Looper.myLooper());
            ready.countDown();
          };
          assertEquals(Color.TRANSPARENT,
                       draw(view.getDrawable()).getPixel(100, 100));
        }
      });
      assertTrue(started.await(5, TimeUnit.SECONDS));
      release.countDown();
      assertTrue("both previews should receive one resource notification",
                 ready.await(5, TimeUnit.SECONDS));
      onMain(() -> {
        Bitmap direct = draw(views[0].getDrawable());
        assertEquals(Color.RED, direct.getPixel(50, 100));
        assertEquals(Color.BLUE, direct.getPixel(150, 100));
        Bitmap pattern = draw(views[1].getDrawable());
        assertEquals(Color.RED, pattern.getPixel(60, 100));
        // 100% remains the outer 200px viewport, so each 50px tile clips
        // the red quarter of the image rather than rescaling it to the tile.
        assertEquals(Color.RED, pattern.getPixel(85, 100));
        assertEquals(Color.RED, pattern.getPixel(110, 100));
        assertEquals(Color.TRANSPARENT, pattern.getPixel(10, 10));
        assertEquals(0, ready.getCount());
      });
      assertEquals("previews and pattern tiles should share one download", 1,
                   downloads.get());
      assertTrue("image loading must run off the main thread",
                 workerThread.get());
    } finally {
      release.countDown();
      onMain(() -> {
        loader.close();
        for (SvgPreview preview : previews) {
          if (preview != null) {
            preview.close();
          }
        }
      });
    }
  }

  private static final String ANIMATED_IMAGE =
      "<svg viewBox='0 0 200 200'>"
      + "<image width='200' height='200' href='test.png'/>"
      + "<rect width='200' height='200' fill='black'>"
      + "<animate attributeName='x' from='0' to='200' dur='3s' "
      + "repeatCount='indefinite'/></rect></svg>";

  @Test
  public void imageReady_preservesAnimatedSession() throws Exception {
    Context context =
        InstrumentationRegistry.getInstrumentation().getTargetContext();
    Bitmap image = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    image.eraseColor(Color.RED);
    AtomicBoolean ready = new AtomicBoolean();
    CountDownLatch moved = new CountDownLatch(1);
    AtomicInteger requests = new AtomicInteger();
    SVGDrawable[] drawable = new SVGDrawable[1];
    PreviewImageView[] views = new PreviewImageView[1];
    try {
      onMain(() -> {
        drawable[0] = new SVGDrawable(ANIMATED_IMAGE, null, (url, cb) -> {
          requests.incrementAndGet();
          assertEquals("test.png", url);
          if (ready.get()) {
            cb.onSuccess(image);
          } else {
            // A pause and resume must not keep resetting the clock every frame.
            drawable[0].stop();
            cb.onFailed();
            drawable[0].start();
          }
        });
        PreviewImageView view = new PreviewImageView(context);
        views[0] = view;
        drawable[0].setCallback(view);
        assertEquals(Color.BLACK, draw(drawable[0]).getPixel(10, 100));
        view.onDrawableInvalidated = () -> {
          if (draw(drawable[0]).getPixel(10, 100) == Color.TRANSPARENT) {
            view.onDrawableInvalidated = null;
            moved.countDown();
          }
        };
      });
      assertTrue("cover must move before loading",
                 moved.await(5, TimeUnit.SECONDS));
      onMain(() -> {
        assertEquals(Color.TRANSPARENT, draw(drawable[0]).getPixel(10, 100));
        assertEquals(1, requests.get());
        ready.set(true);
        drawable[0].invalidateResources();
        drawable[0].invalidateResources();
      });
      onMain(() -> {
        // The next main-loop turn has resolved the image. A restart covers x=10.
        assertEquals(2, requests.get());
        assertEquals(Color.RED, draw(drawable[0]).getPixel(10, 100));
        assertTrue(drawable[0].isRunning());
      });
    } finally {
      onMain(() -> {
        if (views[0] != null) {
          views[0].onDrawableInvalidated = null;
        }
        if (drawable[0] != null) {
          drawable[0].close();
        }
      });
    }
  }

  @Test
  public void resourceCallback_canStopRestartAndCloseDrawable() {
    SVGDrawable[] owner = new SVGDrawable[1];
    AtomicInteger requests = new AtomicInteger();
    try {
      onMain(() -> {
        owner[0] = new SVGDrawable(ANIMATED_IMAGE, null, (url, cb) -> {
          int request = requests.incrementAndGet();
          if (request == 1) {
            owner[0].stop();
          } else if (request == 2) {
            owner[0].setVisible(false, false);
            owner[0].setVisible(true, true);
          } else {
            owner[0].close();
          }
          cb.onFailed();
        });
        draw(owner[0]);
        assertEquals(0, requests.get());
      });
      onMain(() -> {
        assertFalse(owner[0].isRunning());
        owner[0].invalidateResources();
      });
      onMain(() -> {
        assertTrue(owner[0].isRunning());
        owner[0].invalidateResources();
      });
      onMain(() -> {
        assertFalse(owner[0].isRunning());
        draw(owner[0]);
        assertEquals(3, requests.get());
      });
    } finally {
      onMain(() -> owner[0].close());
    }
  }

  private static final String STATIC_IMAGE =
      "<svg viewBox='0 0 200 200'><image width='200' height='200' href='test.png'/></svg>";

  @Test
  public void updateData_recordsOnWorkerAndRefreshesPartialImages()
      throws Exception {
    String svg = "<svg viewBox='0 0 200 200'>"
                 + "<image href='a' width='100' height='100'/>"
                 + "<image href='a' x='100' width='100' height='100'/>"
                 + "<image href='b' y='100' width='100' height='100'/></svg>";
    Bitmap red = Bitmap.createBitmap(4, 4, Bitmap.Config.ARGB_8888);
    red.eraseColor(Color.RED);
    CountDownLatch requested = new CountDownLatch(2);
    CountDownLatch partial = new CountDownLatch(1);
    CountDownLatch complete = new CountDownLatch(1);
    CountDownLatch resized = new CountDownLatch(1);
    SVGRender.BitmapRequestCallBack[] callbacks =
        new SVGRender.BitmapRequestCallBack[2];
    AtomicInteger calls = new AtomicInteger();
    SVGDrawable[] owner = new SVGDrawable[1];
    PreviewImageView[] views = new PreviewImageView[1];
    try {
      onMain(() -> {
        PreviewImageView view = new PreviewImageView(
            InstrumentationRegistry.getInstrumentation().getTargetContext());
        views[0] = view;
        SVGDrawable drawable = new SVGDrawable();
        drawable.updateData(svg, 100, 100, null, (url, callback) -> {
          assertEquals(Looper.getMainLooper(), Looper.myLooper());
          callbacks["a".equals(url) ? 0 : 1] = callback;
          calls.incrementAndGet();
          requested.countDown();
        }, null);
        owner[0] = drawable;
        drawable.setCallback(view);
        view.onDrawableInvalidated = () -> {
          if (drawable.getPicture() == null)
            return;
          if (drawable.getPicture().getWidth() == 80) {
            resized.countDown();
          } else {
            Bitmap frame = draw(drawable);
            if (frame.getPixel(50, 150) == Color.RED) {
              complete.countDown();
            } else if (frame.getPixel(150, 50) == Color.RED) {
              partial.countDown();
            }
          }
        };
        // Resize before the worker can publish. The original size is obsolete.
        assertNull(drawable.getPicture());
        assertEquals(Color.TRANSPARENT, draw(drawable).getPixel(50, 50));
        assertNull(drawable.getLastRenderResult());
      });
      assertTrue(requested.await(5, TimeUnit.SECONDS));
      onMain(() -> assertEquals(200, owner[0].getPicture().getWidth()));
      callbacks[0].onSuccess(red);
      assertTrue(partial.await(5, TimeUnit.SECONDS));
      onMain(() -> {
        Bitmap frame = draw(owner[0]);
        assertEquals(Color.RED, frame.getPixel(150, 50));
        assertEquals(Color.TRANSPARENT, frame.getPixel(50, 150));
      });
      callbacks[1].onSuccess(red);
      assertTrue(complete.await(5, TimeUnit.SECONDS));
      onMain(() -> {
        assertEquals(Color.RED, draw(owner[0]).getPixel(50, 150));
        owner[0].setBounds(0, 0, 80, 80);
      });
      assertTrue(resized.await(5, TimeUnit.SECONDS));
      assertEquals(2, calls.get());
    } finally {
      onMain(() -> owner[0].close());
    }
  }

  @Test
  public void updateData_refreshesAnimationWithoutRestartingClock()
      throws Exception {
    CountDownLatch moved = new CountDownLatch(1);
    CountDownLatch loaded = new CountDownLatch(1);
    AtomicInteger calls = new AtomicInteger();
    SVGRender.BitmapRequestCallBack[] callback =
        new SVGRender.BitmapRequestCallBack[1];
    SVGDrawable[] owner = new SVGDrawable[1];
    PreviewImageView[] views = new PreviewImageView[1];
    try {
      onMain(() -> {
        PreviewImageView view = new PreviewImageView(
            InstrumentationRegistry.getInstrumentation().getTargetContext());
        views[0] = view;
        SVGDrawable drawable = new SVGDrawable();
        drawable.updateData(ANIMATED_IMAGE, 200, 200, null, (url, cb) -> {
          callback[0] = cb;
          calls.incrementAndGet();
        }, null);
        owner[0] = drawable;
        drawable.setCallback(view);
        view.onDrawableInvalidated = () -> {
          if (!drawable.hasAnimations())
            return;
          int pixel = draw(drawable).getPixel(10, 100);
          if (pixel == Color.TRANSPARENT && callback[0] != null) {
            drawable.stop();
            moved.countDown();
          } else if (pixel == Color.RED) {
            loaded.countDown();
          }
        };
      });
      assertTrue(moved.await(5, TimeUnit.SECONDS));
      Bitmap red = Bitmap.createBitmap(4, 4, Bitmap.Config.ARGB_8888);
      red.eraseColor(Color.RED);
      callback[0].onSuccess(red);
      assertTrue(loaded.await(5, TimeUnit.SECONDS));
      onMain(() -> {
        assertFalse(owner[0].isRunning());
        assertEquals(Color.RED, draw(owner[0]).getPixel(10, 100));
        assertEquals(1, calls.get());
      });
    } finally {
      onMain(() -> owner[0].close());
    }
  }

  @Test
  public void updateData_ignoresLateCompletionAfterClose() throws Exception {
    SVGDrawable[] owner = new SVGDrawable[1];
    SVGRender.BitmapRequestCallBack[] callback =
        new SVGRender.BitmapRequestCallBack[1];
    CountDownLatch requested = new CountDownLatch(1);
    onMain(() -> {
      owner[0] = new SVGDrawable();
      owner[0].updateData(STATIC_IMAGE, 0, 0, null, (url, cb) -> {
        callback[0] = cb;
        requested.countDown();
      }, null);
      owner[0].setBounds(0, 0, 200, 200);
    });
    assertTrue(requested.await(5, TimeUnit.SECONDS));
    onMain(() -> owner[0].close());
    callback[0].onSuccess(Bitmap.createBitmap(1, 1, Bitmap.Config.ARGB_8888));
    onMain(() -> {
      assertNull(owner[0].getPicture());
      assertNull(owner[0].getLastRenderResult());
    });
  }

  @Test
  public void imageBounds_ignoreBitmapDensityInStaticAndAnimatedDraws() {
    String image =
        "<svg viewBox='0 0 200 200'>"
        + "<image x='20' y='30' width='100' height='100' href='test.png'/>";
    String animation = "<rect x='190' width='10' height='10'>"
                       + "<animate attributeName='y' from='0' to='100' "
                       + "dur='3s' repeatCount='indefinite'/></rect>";
    Bitmap source = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    source.setDensity(160);
    source.eraseColor(Color.RED);
    for (String content :
         new String[] {image + "</svg>", image + animation + "</svg>"}) {
      Bitmap frame = Bitmap.createBitmap(200, 200, Bitmap.Config.ARGB_8888);
      frame.setDensity(320);
      SVGDrawable[] owner = new SVGDrawable[1];
      try {
        onMain(() -> {
          owner[0] =
              new SVGDrawable(content, null, (url, cb) -> cb.onSuccess(source));
          owner[0].setBounds(0, 0, 200, 200);
          owner[0].draw(new Canvas(frame));
        });
        // The first draw queues the lookup. The next one uses the cached bitmap.
        onMain(() -> owner[0].draw(new Canvas(frame)));
        assertEquals(Color.RED, frame.getPixel(115, 125));
        assertEquals(Color.TRANSPARENT, frame.getPixel(125, 80));
        assertEquals(Color.TRANSPARENT, frame.getPixel(70, 135));
      } finally {
        onMain(() -> owner[0].close());
      }
    }
  }

  @Test
  public void imageBounds_preserveAlignmentAndParentTransform() {
    String content =
        "<svg viewBox='0 0 200 200'><g transform='translate(10 20)'>"
        + "<image x='10' y='10' width='120' height='60' "
        + "preserveAspectRatio='xMaxYMid meet' href='test.png'/></g></svg>";
    Bitmap source = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    source.eraseColor(Color.RED);
    SVGDrawable.ImageCache cache = new SVGDrawable.ImageCache();
    cache.put("test.png", source);
    onMain(() -> {
      try (SVGDrawable drawable = new SVGDrawable(
               content, null, (url, cb) -> cb.onFailed(), cache)) {
        Bitmap frame = draw(drawable);
        assertEquals(Color.TRANSPARENT, frame.getPixel(78, 60));
        assertEquals(Color.RED, frame.getPixel(81, 31));
        assertEquals(Color.RED, frame.getPixel(138, 88));
        assertEquals(Color.TRANSPARENT, frame.getPixel(141, 60));
      }
    });
  }

  @Test
  public void workerRecording_canRunAlongsideAnimatedImagePlayback()
      throws Exception {
    SVGDrawable.ImageCache cache = new SVGDrawable.ImageCache();
    Bitmap tile = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    tile.eraseColor(Color.RED);
    cache.put("test.png", tile);
    String scene = STATIC_IMAGE.replace(
        "</svg>", "<rect x='100' width='100' height='200' fill='blue'/></svg>");
    String animated = scene.replace(
        "/></svg>",
        "><animate attributeName='x' from='100' to='150' dur='1s'/></rect></svg>");

    // Release both renderers together, including the first JNI lookups when
    // this test is run in a fresh instrumentation process.
    CountDownLatch ready = new CountDownLatch(1);
    CountDownLatch start = new CountDownLatch(1);
    FutureTask<Void> playback = new FutureTask<>(() -> {
      try (SVGDrawable owner = new SVGDrawable(animated, null, null, cache)) {
        assertTrue(owner.hasAnimations());
        ready.countDown();
        assertTrue(start.await(2, TimeUnit.SECONDS));
        for (int i = 0; i < 16; i++) {
          Bitmap frame = draw(owner);
          assertEquals(Color.RED, frame.getPixel(50, 100));
          assertEquals(Color.BLUE, frame.getPixel(175, 100));
        }
      }
      return null;
    });
    new Handler(Looper.getMainLooper()).post(playback);
    assertTrue(ready.await(5, TimeUnit.SECONDS));
    start.countDown();
    for (int i = 0; i < 16; i++) {
      SVGRender renderer = new SVGRender();
      renderer.setResourceManager((url, cb) -> cb.onSuccess(cache.get(url)));
      try (SVGRender.SVGSession session = renderer.createSession(scene)) {
        SVGRender.SVGRenderResult result =
            session.renderPictureAtTimeWithResult(new Rect(0, 0, 200, 200), 0);
        try (SVGDrawable fixed = new SVGDrawable(result.picture)) {
          Bitmap frame = draw(fixed);
          assertEquals(Color.RED, frame.getPixel(50, 100));
          assertEquals(Color.BLUE, frame.getPixel(175, 100));
        }
      }
    }
    playback.get(5, TimeUnit.SECONDS);
  }

  // Use the instrumentation thread as the host worker. Advancing one task at
  // a time makes it possible to inspect the drawable before and after publish.
  private static final class RenderQueue implements Executor {
    final LinkedBlockingQueue<Runnable> tasks = new LinkedBlockingQueue<>();

    @Override
    public void execute(Runnable task) {
      tasks.add(task);
    }

    SVGDrawable create(String content, SVGDrawable.ImageLoader loader) {
      SVGDrawable[] owner = new SVGDrawable[1];
      onMain(() -> {
        owner[0] = new SVGDrawable();
        owner[0].updateData(content, 200, 200, null, loader, this);
      });
      return owner[0];
    }

    void advance() throws Exception {
      Runnable task = tasks.poll(5, TimeUnit.SECONDS);
      assertNotNull("Expected a host render task", task);
      task.run();
      // Wait for the worker's main-thread publication.
      InstrumentationRegistry.getInstrumentation().waitForIdleSync();
    }
  }

  @Test
  public void updateData_updatesAttachedImageViewInPlace() throws Exception {
    RenderQueue queue = new RenderQueue();
    ImageView[] views = new ImageView[1];
    SVGDrawable[] owners = new SVGDrawable[1];
    onMain(() -> {
      views[0] = new ImageView(
          InstrumentationRegistry.getInstrumentation().getTargetContext());
      views[0].layout(0, 0, 200, 200);
      owners[0] = new SVGDrawable();
      views[0].setImageDrawable(owners[0]);
    });
    SVGDrawable drawable = owners[0];
    try {
      for (int color : new int[] {Color.RED, Color.BLUE}) {
        onMain(
            ()
                -> drawable.updateData(
                    "<svg><rect width='200' height='200' fill='currentColor'/></svg>",
                    200, 200, color == Color.RED ? "#ff0000" : "#0000ff", null,
                    queue));
        queue.advance();
        onMain(() -> {
          assertSame(drawable, views[0].getDrawable());
          Bitmap frame = Bitmap.createBitmap(200, 200, Bitmap.Config.ARGB_8888);
          views[0].draw(new Canvas(frame));
          assertEquals(color, frame.getPixel(100, 100));
        });
      }
    } finally {
      onMain(drawable::close);
    }
  }

  @Test
  public void updateData_reusesDrawableAndDropsObsoleteTasksAndImages()
      throws Exception {
    RenderQueue oldQueue = new RenderQueue();
    RenderQueue nextQueue = new RenderQueue();
    SVGRender.BitmapRequestCallBack[] late =
        new SVGRender.BitmapRequestCallBack[1];
    SVGDrawable drawable =
        oldQueue.create(STATIC_IMAGE, (url, cb) -> late[0] = cb);
    try {
      oldQueue.advance();
      assertNotNull(late[0]);
      onMain(() -> {
        drawable.updateData(ANIMATED_IMAGE, 200, 200, null, null, oldQueue);
        drawable.updateData(
            "<svg><rect width='200' height='200' fill='currentColor'/></svg>",
            200, 200, "#0000ff", null, nextQueue);
      });
      nextQueue.advance();
      late[0].onSuccess(Bitmap.createBitmap(1, 1, Bitmap.Config.ARGB_8888));
      oldQueue.advance();
      onMain(() -> {
        assertFalse(drawable.hasAnimations());
        assertEquals(Color.BLUE, draw(drawable).getPixel(100, 100));
        assertTrue(oldQueue.tasks.isEmpty());
        assertTrue(nextQueue.tasks.isEmpty());
        drawable.updateData(null, 200, 200, null, null, nextQueue);
        assertNull(drawable.getPicture());
        assertEquals(Color.TRANSPARENT, draw(drawable).getPixel(100, 100));
      });
    } finally {
      onMain(drawable::close);
    }
  }

  @Test
  public void updateData_preservesPausedPlayerAndReplacesWithStaticContent()
      throws Exception {
    RenderQueue queue = new RenderQueue();
    SVGDrawable drawable = queue.create(ANIMATED_IMAGE, null);
    try {
      queue.advance();
      onMain(() -> {
        assertTrue(drawable.isRunning());
        drawable.stop();
        drawable.updateData(ANIMATED_IMAGE, 100, 100, "red", null, queue);
        assertTrue(drawable.hasAnimations());
        assertFalse(drawable.isRunning());
        assertTrue(queue.tasks.isEmpty());
        drawable.updateData(
            "<svg><rect width='200' height='200' fill='red'/></svg>", 200, 200,
            null, null, queue);
        assertFalse(drawable.hasAnimations());
      });
      queue.advance();
      onMain(() -> assertEquals(Color.RED, draw(drawable).getPixel(50, 50)));
    } finally {
      onMain(drawable::close);
    }
  }

  @Test
  public void updateData_usesHostExecutorForRecordingAndResize()
      throws Exception {
    String svg =
        "<svg viewBox='0 0 200 200'><!-- <image/> -->"
        + "<defs><filter id='f'><feOffset dx='10'/></filter></defs>"
        + "<rect width='100' height='100' fill='red' filter='url(#f)'/></svg>";
    RenderQueue queue = new RenderQueue();
    SVGDrawable drawable = queue.create(svg, null);
    try {
      onMain(() -> assertNull(drawable.getPicture()));
      queue.advance();
      onMain(() -> {
        SVGRender.SVGRenderResult recorded = drawable.getLastRenderResult();
        assertNotNull(recorded);
        Bitmap frame = draw(drawable);
        assertEquals(Color.RED, frame.getPixel(50, 50));
        assertEquals(Color.TRANSPARENT, frame.getPixel(5, 50));
        drawable.setBounds(0, 0, 100, 100);
        assertSame(recorded, drawable.getLastRenderResult());
      });
      queue.advance();
      onMain(() -> assertEquals(100, drawable.getPicture().getWidth()));
    } finally {
      onMain(drawable::close);
    }
  }

  @Test
  public void updateData_defersUnknownSizeAndTransfersAnimatedSession()
      throws Exception {
    String start =
        "<svg viewBox='0 0 10 10'><rect width='10' height='10' fill='red'>";
    String end = "</rect></svg>";
    RenderQueue queue = new RenderQueue();
    SVGDrawable[] owners = new SVGDrawable[2];
    onMain(() -> {
      owners[0] = new SVGDrawable();
      owners[0].updateData(start + end, 0, 200, null, null, queue);
      assertTrue(queue.tasks.isEmpty());
      owners[0].setBounds(0, 0, 200, 200);
      owners[1] = new SVGDrawable();
      owners[1].updateData(
          start + "<animate attributeName='x' from='0' to='5' dur='1s'/>" + end,
          200, 200, null, null, queue);
      owners[1].stop();
    });
    try {
      queue.advance();
      queue.advance();
      onMain(() -> {
        assertEquals(Color.RED, draw(owners[0]).getPixel(100, 100));
        assertTrue(owners[1].hasAnimations());
        assertFalse(owners[1].isRunning());
        assertNull(owners[1].getLastRenderResult());
      });
    } finally {
      onMain(() -> {
        owners[0].close();
        owners[1].close();
      });
    }
  }

  @Test
  public void updateData_loadsPatternOnMainAndRefreshesOnHostExecutor()
      throws Exception {
    String svg =
        "<svg viewBox='0 0 10 10'><defs>"
        + "<pattern id='p' width='1' height='1'>"
        + "<image width='10' height='10' href='tile.png'/></pattern></defs>"
        + "<rect width='10' height='10' fill='url(#p)'/>"
        + "<image width='10' height='10' href='other.png'/></svg>";
    RenderQueue queue = new RenderQueue();
    Bitmap tile = Bitmap.createBitmap(10, 10, Bitmap.Config.ARGB_8888);
    tile.eraseColor(Color.RED);
    AtomicInteger requests = new AtomicInteger();
    SVGDrawable drawable = queue.create(svg, (url, cb) -> {
      assertEquals(Looper.getMainLooper(), Looper.myLooper());
      requests.incrementAndGet();
      if ("tile.png".equals(url)) {
        cb.onSuccess(tile);
      } else {
        assertEquals("other.png", url);
        cb.onFailed();
      }
    });
    try {
      assertEquals(0, requests.get());
      queue.advance();
      onMain(() -> {
        assertEquals(Color.TRANSPARENT, draw(drawable).getPixel(100, 100));
      });
      queue.advance();
      onMain(() -> assertEquals(Color.RED, draw(drawable).getPixel(100, 100)));
      assertEquals(2, requests.get());
      assertTrue(queue.tasks.isEmpty());
    } finally {
      onMain(drawable::close);
    }
    assertFalse(tile.isRecycled());
  }

  @Test
  public void updateData_fallsBackForRejectedOrInlineWork() throws Exception {
    Executor rejected = task -> {
      throw new RejectedExecutionException();
    };
    for (Executor executor : new Executor[] {Runnable::run, rejected}) {
      CountDownLatch loaded = new CountDownLatch(1);
      SVGDrawable[] owner = new SVGDrawable[1];
      onMain(() -> {
        owner[0] = new SVGDrawable();
        owner[0].updateData(STATIC_IMAGE, 200, 200, null, (url, cb) -> {
          cb.onFailed();
          loaded.countDown();
        }, executor);
        assertNull(owner[0].getPicture());
      });
      try {
        assertTrue(loaded.await(5, TimeUnit.SECONDS));
        onMain(() -> assertNotNull(owner[0].getPicture()));
      } finally {
        onMain(() -> owner[0].close());
      }
    }
  }

  @Test
  @SdkSuppress(minSdkVersion = Build.VERSION_CODES.Q)
  public void updateData_recordsHardwareImagesForEitherCanvas()
      throws Exception {
    RenderQueue queue = new RenderQueue();
    SVGDrawable drawable = queue.create(
        STATIC_IMAGE, (url, cb) -> cb.onSuccess(redHardwareBitmap()));
    try {
      queue.advance();
      queue.advance();
      onMain(() -> {
        SVGRender.SVGRenderResult result = drawable.getLastRenderResult();
        assertNotNull(result);
        assertFalse(result.picture.requiresHardwareAcceleration());
        assertSame(result, drawHardware(drawable));
        assertEquals(Color.RED, draw(drawable).getPixel(100, 100));
        assertSame(result, drawable.getLastRenderResult());
      });
    } finally {
      onMain(drawable::close);
    }
  }

  private static final String FILTERED_IMAGE_PREFIX =
      "<svg viewBox='0 0 200 200'>"
      + "<defs><filter id='f' filterUnits='userSpaceOnUse' "
      + "x='0' y='0' width='200' height='200'>"
      + "<feOffset dx='10' dy='0'/></filter></defs>"
      + "<g filter='url(#f)'>"
      + "<image width='100' height='100' href='tile.png'/></g>";

  @Test
  public void updateData_recordsFilteredImageAfterCacheFill() throws Exception {
    Bitmap tile = Bitmap.createBitmap(4, 4, Bitmap.Config.ARGB_8888);
    tile.eraseColor(Color.RED);
    RenderQueue queue = new RenderQueue();
    SVGDrawable drawable = queue.create(FILTERED_IMAGE_PREFIX + "</svg>",
                                        (url, cb) -> cb.onSuccess(tile));
    try {
      queue.advance();
      onMain(() -> {
        assertEquals(Color.TRANSPARENT, draw(drawable).getPixel(105, 50));
      });
      queue.advance();
      onMain(() -> {
        SVGRender.SVGRenderResult recorded = drawable.getLastRenderResult();
        Bitmap frame = draw(drawable);
        assertEquals(Color.TRANSPARENT, frame.getPixel(5, 50));
        assertEquals(Color.RED, frame.getPixel(105, 50));
        assertSame(recorded, drawable.getLastRenderResult());
      });
    } finally {
      onMain(drawable::close);
    }
  }

  private static Bitmap redHardwareBitmap() {
    Bitmap source = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    source.eraseColor(Color.RED);
    Bitmap hardware = source.copy(Bitmap.Config.HARDWARE, false);
    assertNotNull(hardware);
    return hardware;
  }

  private static SVGRender.SVGRenderResult drawHardware(SVGDrawable drawable) {
    RenderNode node = new RenderNode("SVG");
    drawable.setBounds(0, 0, 200, 200);
    Canvas canvas = node.beginRecording(200, 200);
    try {
      assertTrue(canvas.isHardwareAccelerated());
      drawable.draw(canvas);
    } finally {
      node.endRecording();
    }
    assertNotNull(drawable.getLastRenderResult());
    return drawable.getLastRenderResult();
  }

  @Test
  @SdkSuppress(minSdkVersion = Build.VERSION_CODES.Q)
  public void hardwareImage_reRecordsOnlyForIncompatiblePlayback() {
    SVGDrawable.ImageCache cache = new SVGDrawable.ImageCache();
    cache.put("test.png", redHardwareBitmap());
    onMain(() -> {
      try (SVGDrawable drawable = new SVGDrawable(
               STATIC_IMAGE, null, (url, cb) -> cb.onFailed(), cache)) {
        assertNull(drawable.getLastRenderResult());
        SVGRender.SVGRenderResult first = drawHardware(drawable);
        assertTrue(first.picture.requiresHardwareAcceleration());
        assertSame(first, drawHardware(drawable));

        // A software snapshot at identical bounds must not replay the hardware picture.
        assertEquals(Color.RED, draw(drawable).getPixel(100, 100));
        SVGRender.SVGRenderResult snapshot = drawable.getLastRenderResult();
        assertFalse(snapshot.picture.requiresHardwareAcceleration());
        assertSame(snapshot, drawHardware(drawable));
      }
    });
  }

  @Test
  @SdkSuppress(minSdkVersion = Build.VERSION_CODES.Q)
  public void hardwareImage_filterStillUsesSoftwareOnHardwareTarget() {
    SVGDrawable.ImageCache cache = new SVGDrawable.ImageCache();
    cache.put("tile.png", redHardwareBitmap());
    onMain(() -> {
      try (SVGDrawable drawable =
               new SVGDrawable(FILTERED_IMAGE_PREFIX + "</svg>", null,
                               (url, cb) -> cb.onFailed(), cache)) {
        SVGRender.SVGRenderResult filtered = drawHardware(drawable);
        assertFalse(filtered.picture.requiresHardwareAcceleration());
        assertEquals(Color.RED, draw(drawable).getPixel(105, 50));
        assertSame(filtered, drawable.getLastRenderResult());
      }
    });
  }

  @Test
  @SdkSuppress(minSdkVersion = Build.VERSION_CODES.O)
  public void hardwareImage_standalonePictureSupportsSoftwarePlayback() {
    Bitmap hardware = redHardwareBitmap();
    SVGRender render = new SVGRender();
    render.setResourceManager((url, cb) -> cb.onSuccess(hardware));
    try (SVGRender.SVGSession session = render.createSession(STATIC_IMAGE)) {
      SVGRender.SVGRenderResult result =
          session.renderPictureAtTimeWithResult(new Rect(0, 0, 200, 200), 0.0);
      Bitmap frame = Bitmap.createBitmap(200, 200, Bitmap.Config.ARGB_8888);
      new Canvas(frame).drawPicture(result.picture);
      assertEquals(Color.RED, frame.getPixel(100, 100));
    }
  }

  @Test
  @SdkSuppress(minSdkVersion = Build.VERSION_CODES.O)
  public void hardwareImage_drawsInStaticAndAnimatedFilterLayers() {
    String animation = "<rect x='190' width='10' height='10'>"
                       + "<animate attributeName='y' from='0' to='100' "
                       + "dur='3s' repeatCount='indefinite'/></rect>";
    Bitmap hardware = redHardwareBitmap();
    AtomicInteger requests = new AtomicInteger();
    for (boolean animated : new boolean[] {false, true}) {
      SVGDrawable[] owner = new SVGDrawable[1];
      try {
        onMain(() -> {
          String content =
              FILTERED_IMAGE_PREFIX + (animated ? animation : "") + "</svg>";
          SVGDrawable.ImageCache cache = new SVGDrawable.ImageCache();
          owner[0] = new SVGDrawable(content, null, (url, cb) -> {
            requests.incrementAndGet();
            cb.onSuccess(hardware);
          }, cache);
          assertEquals(animated, owner[0].hasAnimations());
          if (animated) {
            assertEquals(Color.TRANSPARENT, draw(owner[0]).getPixel(105, 50));
          } else {
            cache.put("tile.png", hardware);
            assertEquals(Color.RED, draw(owner[0]).getPixel(105, 50));
          }
        });
        onMain(() -> {
          Bitmap frame = draw(owner[0]);
          assertEquals(Color.TRANSPARENT, frame.getPixel(5, 50));
          assertEquals(Color.RED, frame.getPixel(105, 50));
          assertEquals(Color.RED, draw(owner[0]).getPixel(105, 50));
        });
      } finally {
        onMain(() -> owner[0].close());
      }
      assertFalse(hardware.isRecycled());
    }
    assertEquals(1, requests.get());
  }

  @Test
  @SdkSuppress(minSdkVersion = Build.VERSION_CODES.O)
  public void softwareCanvas_usesCurrentHardwareBitmapForSameUrl() {
    Bitmap source = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    Bitmap[] current = new Bitmap[1];
    SVGRender render = new SVGRender();
    render.setResourceManager((url, cb) -> cb.onSuccess(current[0]));
    Rect viewport = new Rect(0, 0, 200, 200);
    try (SVGRender.SVGSession session = render.createSession(STATIC_IMAGE)) {
      for (int color : new int[] {Color.RED, Color.BLUE}) {
        source.eraseColor(color);
        current[0] = source.copy(Bitmap.Config.HARDWARE, false);
        assertNotNull(current[0]);
        Bitmap frame = Bitmap.createBitmap(200, 200, Bitmap.Config.ARGB_8888);
        session.renderCurrentFrameToCanvas(new Canvas(frame), viewport);
        assertEquals(color, frame.getPixel(100, 100));
      }
    }
    assertFalse(current[0].isRecycled());
  }

  @Test
  public void animatedFilter_staysInsideTranslatedDrawable() {
    String content =
        "<svg viewBox='0 0 100 100'>"
        + "<defs><filter id='f' filterUnits='userSpaceOnUse' "
        +
        "x='0' y='0' width='100' height='100'><feOffset dx='1' dy='2'/></filter></defs>"
        +
        "<g filter='url(#f)'><rect x='65' y='20' width='20' height='20' fill='red'/></g>"
        + "<rect width='5' height='5' fill='blue'>"
        + "<animate attributeName='x' from='0' to='2' dur='1s'/></rect></svg>";
    onMain(() -> {
      try (SVGDrawable drawable = new SVGDrawable(content)) {
        assertTrue(drawable.hasAnimations());
        drawable.stop();
        for (int left : new int[] {0, 50}) {
          Bitmap frame = Bitmap.createBitmap(200, 100, Bitmap.Config.ARGB_8888);
          drawable.setBounds(left, 0, left + 100, 100);
          drawable.draw(new Canvas(frame));
          assertEquals(Color.RED, frame.getPixel(left + 66, 22));
          assertEquals(Color.RED, frame.getPixel(left + 85, 41));
          assertEquals(Color.TRANSPARENT, frame.getPixel(left + 86, 41));
          assertEquals(Color.BLUE, frame.getPixel(left + 3, 3));
        }
      }
    });
  }

  @Test
  public void filteredNonScalingStrokes_keepDeviceWidthAndMarkerSize() {
    String content =
        "<svg viewBox='0 0 100 40'><defs>"
        + "<filter id='f' filterUnits='userSpaceOnUse' "
        + "x='0' y='0' width='100' height='40'><feOffset dx='1'/></filter>"
        + "<marker id='tip' refY='1.5'>"
        + "<rect width='3' height='3' fill='red'/></marker>"
        +
        "<pattern id='p' width='10' height='10' patternUnits='userSpaceOnUse'>"
        + "<rect width='10' height='10' fill='#00ff00'/></pattern></defs>"
        + "<g filter='url(#f)' fill='none' stroke-width='4'>"
        + "<path d='M10 12H40' stroke='blue' marker-end='url(#tip)' "
        + "vector-effect='non-scaling-stroke'/>"
        + "<g filter='url(#f)'><path d='M10 24H40' stroke='url(#p)' "
        + "vector-effect='non-scaling-stroke'/></g></g></svg>";
    Bitmap frame = Bitmap.createBitmap(320, 100, Bitmap.Config.ARGB_8888);
    try (SVGRender.SVGSession session =
             new SVGRender().createSession(content)) {
      Canvas canvas = new Canvas(frame);
      canvas.translate(3, 5);
      canvas.scale(3, 2);
      session.renderCurrentFrameToCanvas(canvas, new Rect(0, 0, 100, 40));
      // Both strokes stay four device pixels wide, including the nested pattern.
      for (int center : new int[] {29, 53}) {
        assertEquals(center == 29 ? Color.BLUE : Color.GREEN,
                     frame.getPixel(65, center));
        for (int dy = -4; dy < 4; ++dy) {
          assertEquals(dy >= -2 && dy < 2,
                       Color.alpha(frame.getPixel(65, center + dy)) >= 128);
        }
      }
      // The first offset moves the tip to x=126. Its width remains 3 * 4 px.
      assertEquals(Color.RED, frame.getPixel(132, 29));
      assertEquals(Color.TRANSPARENT, frame.getPixel(142, 29));
    }
  }

  @Test
  public void nestedFilters_applyHostMatrixOnceAndKeepLocalTransforms() {
    String content =
        "<svg viewBox='0 0 100 100'>"
        + "<defs><filter id='f' filterUnits='userSpaceOnUse' "
        +
        "x='0' y='0' width='100' height='100'><feOffset dx='2'/></filter></defs>"
        + "<g transform='translate(5 0)' filter='url(#f)'><g filter='url(#f)'>"
        +
        "<rect x='60' y='20' width='10' height='10' fill='red'/></g></g></svg>";
    Rect viewport = new Rect(0, 0, 100, 100);
    SVGRender render = new SVGRender();
    try (SVGRender.SVGSession session = render.createSession(content)) {
      for (boolean diagnostics : new boolean[] {false, true}) {
        Bitmap frame = Bitmap.createBitmap(300, 140, Bitmap.Config.ARGB_8888);
        frame.setDensity(160);
        Canvas canvas = new Canvas(frame);
        canvas.translate(50, 20);
        canvas.scale(2, 1);
        if (diagnostics) {
          session.renderToCanvasAtTimeWithDiagnostics(canvas, viewport, 0);
        } else {
          session.renderToCanvasAtTime(canvas, viewport, 0);
        }
        assertEquals(Color.RED, frame.getPixel(190, 41));
        assertEquals(Color.RED, frame.getPixel(206, 48));
        assertEquals(Color.TRANSPARENT, frame.getPixel(186, 41));
        assertEquals(Color.TRANSPARENT, frame.getPixel(210, 48));
      }
    }
  }

  @Test
  public void filterComposite_preservesPixelBoundsAcrossCanvasDensities() {
    String content =
        "<svg viewBox='0 0 200 200'>"
        + "<defs><filter id='f' filterUnits='userSpaceOnUse' "
        + "x='0' y='0' width='200' height='200'>"
        + "<feOffset dx='1' dy='2'/></filter></defs>"
        + "<g filter='url(#f)'>"
        + "<image x='20' y='30' width='100' height='100' href='test.png'/>"
        + "</g></svg>";
    Bitmap image = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    image.eraseColor(Color.RED);
    SVGRender render = new SVGRender();
    render.setResourceManager((url, cb) -> cb.onSuccess(image));
    Rect viewport = new Rect(0, 0, 200, 200);
    try (SVGRender.SVGSession session = render.createSession(content)) {
      // At least one target density differs from the intermediate bitmap's.
      for (int density : new int[] {160, 320}) {
        Bitmap frame = Bitmap.createBitmap(200, 200, Bitmap.Config.ARGB_8888);
        frame.setDensity(density);
        session.renderCurrentFrameToCanvas(new Canvas(frame), viewport);
        assertEquals(Color.TRANSPARENT, frame.getPixel(20, 32));
        assertEquals(Color.TRANSPARENT, frame.getPixel(21, 31));
        assertEquals(Color.RED, frame.getPixel(21, 32));
        assertEquals(Color.RED, frame.getPixel(120, 131));
        assertEquals(Color.TRANSPARENT, frame.getPixel(121, 131));
        assertEquals(Color.TRANSPARENT, frame.getPixel(120, 132));
      }
    }
  }

  @Test
  public void closeReleasesRecordedImageWithoutRecyclingHostBitmap()
      throws Exception {
    Bitmap image = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    image.eraseColor(Color.RED);
    SVGDrawable[] owner = new SVGDrawable[1];
    Field cached = SVGDrawable.class.getDeclaredField("mCachedResult");
    cached.setAccessible(true);
    try {
      onMain(() -> {
        owner[0] = new SVGDrawable(STATIC_IMAGE, null,
                                   (url, cb) -> cb.onSuccess(image));
        draw(owner[0]);
      });
      onMain(() -> assertEquals(Color.RED, draw(owner[0]).getPixel(100, 100)));
      assertNotNull(owner[0].getLastRenderResult());
      assertSame(owner[0].getLastRenderResult(), cached.get(owner[0]));
    } finally {
      onMain(() -> owner[0].close());
    }
    assertNull(owner[0].getLastRenderResult());
    assertNull(cached.get(owner[0]));
    assertFalse(image.isRecycled());
  }

  @Test
  public void staticResourceCallback_canInvalidateAndCloseWithoutRecursion() {
    SVGDrawable[] owner = new SVGDrawable[1];
    AtomicInteger requests = new AtomicInteger();
    AtomicBoolean inProvider = new AtomicBoolean();
    Drawable.Callback host = new Drawable.Callback() {
      @Override
      public void invalidateDrawable(Drawable who) {
        assertFalse(inProvider.get());
        draw(who);
      }
      @Override
      public void scheduleDrawable(Drawable who, Runnable what, long when) {}
      @Override
      public void unscheduleDrawable(Drawable who, Runnable what) {}
    };
    try {
      onMain(() -> {
        owner[0] = new SVGDrawable(STATIC_IMAGE, null, (url, cb) -> {
          inProvider.set(true);
          if (requests.incrementAndGet() == 1) {
            owner[0].invalidateResources();
          } else {
            owner[0].close();
          }
          cb.onFailed();
          inProvider.set(false);
        });
        owner[0].setCallback(host);
        draw(owner[0]);
        draw(owner[0]);
        assertEquals(0, requests.get());
      });
      InstrumentationRegistry.getInstrumentation().waitForIdleSync();
      onMain(() -> {
        owner[0].invalidateResources();
        draw(owner[0]);
        assertEquals(2, requests.get());
      });
    } finally {
      onMain(() -> owner[0].close());
    }
  }

  @Test
  public void cachedPattern_isRequestedOnceAfterDrawAndReused() {
    String content =
        "<svg viewBox='0 0 200 200'><defs><pattern id='p' "
        + "patternUnits='userSpaceOnUse' width='50' height='50'>"
        + "<image width='50' height='50' href='tile.png'/></pattern></defs>"
        + "<rect width='200' height='200' fill='url(#p)'/></svg>";
    Bitmap image = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    image.eraseColor(Color.RED);
    SVGDrawable[] owner = new SVGDrawable[1];
    AtomicInteger requests = new AtomicInteger();
    try {
      onMain(() -> {
        owner[0] = new SVGDrawable(content, null, (url, cb) -> {
          requests.incrementAndGet();
          cb.onSuccess(image);
        });
        assertEquals(Color.TRANSPARENT, draw(owner[0]).getPixel(25, 25));
        assertEquals(0, requests.get());
      });
      onMain(() -> {
        assertEquals(Color.RED, draw(owner[0]).getPixel(25, 25));
        assertEquals(Color.RED, draw(owner[0]).getPixel(175, 175));
      });
      onMain(() -> assertEquals(1, requests.get()));
    } finally {
      onMain(() -> owner[0].close());
    }
  }

  @Test
  public void cacheWithoutProvider_drawsFirstFrameAndRechecksMisses() {
    SVGDrawable.ImageCache cache = new SVGDrawable.ImageCache();
    Bitmap tile = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    tile.eraseColor(Color.RED);
    cache.put("test.png", tile);
    String animated = STATIC_IMAGE.replace(
        "</svg>", "<circle r='1'><animate attributeName='cx' from='0' "
                      + "to='10' dur='2s'/></circle></svg>");
    SVGDrawable[] owner = new SVGDrawable[1];
    try {
      onMain(() -> {
        try (SVGDrawable playing = new SVGDrawable(animated, null, null, cache);
             SVGDrawable regular =
                 new SVGDrawable(STATIC_IMAGE, null, null, cache)) {
          assertTrue(playing.hasAnimations());
          assertEquals(Color.RED, draw(playing).getPixel(100, 100));
          assertEquals(Color.RED, draw(regular).getPixel(100, 100));
        }
        String cold = STATIC_IMAGE.replace("test.png", "later.png");
        owner[0] = new SVGDrawable(cold, null, null, cache);
        assertEquals(Color.TRANSPARENT, draw(owner[0]).getPixel(100, 100));
        cache.put("later.png", tile);
        owner[0].invalidateResources();
      });
      onMain(() -> assertEquals(Color.RED, draw(owner[0]).getPixel(100, 100)));
    } finally {
      onMain(() -> {
        if (owner[0] != null) {
          owner[0].close();
        }
      });
    }
  }

  @Test
  public void cachedImages_drawImmediatelyAndOnlyMissesReachProvider() {
    String content =
        "<svg viewBox='0 0 200 200'>"
        + "<image width='100' height='100' href='warm.png'/>"
        + "<image x='100' width='100' height='100' href='cold.png'/></svg>";
    Bitmap image = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    image.eraseColor(Color.RED);
    Bitmap recycled = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    recycled.recycle();
    SVGDrawable.ImageCache images = new SVGDrawable.ImageCache();
    images.put("cold.png", recycled);
    AtomicInteger requests = new AtomicInteger();
    SVGDrawable[] owner = new SVGDrawable[1];
    try {
      onMain(() -> {
        owner[0] = new SVGDrawable(content, null, (url, cb) -> {
          assertEquals("cold.png", url);
          requests.incrementAndGet();
          cb.onSuccess(image);
        }, images);
        // A different preview can populate the cache after construction.
        images.put("warm.png", image);
        Bitmap first = draw(owner[0]);
        assertEquals(Color.RED, first.getPixel(50, 50));
        assertEquals(Color.TRANSPARENT, first.getPixel(150, 50));
        assertEquals(0, requests.get());
      });
      onMain(() -> {
        assertEquals(1, requests.get());
        Bitmap next = draw(owner[0]);
        assertEquals(Color.RED, next.getPixel(50, 50));
        assertEquals(Color.RED, next.getPixel(150, 50));
      });
    } finally {
      onMain(() -> owner[0].close());
    }
    assertFalse(image.isRecycled());
    assertSame(image, images.get("cold.png"));
    onMain(() -> {
      SVGRender.ResourceManager miss = (url, cb) -> cb.onFailed();
      try (SVGDrawable next = new SVGDrawable(content, null, miss, images);
           SVGDrawable isolated = new SVGDrawable(content, null, miss)) {
        assertEquals(Color.RED, draw(next).getPixel(150, 50));
        assertEquals(Color.TRANSPARENT, draw(isolated).getPixel(150, 50));
      }
    });
  }

  @Test
  public void sharedImages_keepPendingRequestsLocalAndRecheckBeforeLoading() {
    SVGDrawable.ImageCache cache = new SVGDrawable.ImageCache();
    Bitmap image = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    image.eraseColor(Color.RED);
    AtomicInteger requests = new AtomicInteger();
    SVGDrawable[] owners = new SVGDrawable[2];
    try {
      onMain(() -> {
        for (int i = 0; i < owners.length; i++) {
          owners[i] = new SVGDrawable(STATIC_IMAGE, null, (url, cb) -> {
            requests.incrementAndGet();
            cb.onSuccess(image);
          }, cache);
          assertEquals(Color.TRANSPARENT, draw(owners[i]).getPixel(100, 100));
        }
      });
      onMain(() -> {
        assertEquals(1, requests.get());
        owners[0].close();
        assertEquals(Color.RED, draw(owners[1]).getPixel(100, 100));
      });
    } finally {
      onMain(() -> {
        for (SVGDrawable owner : owners) {
          if (owner != null)
            owner.close();
        }
      });
    }
  }

  @Test
  public void readyImage_repaintsWhileAnotherImageIsPending() {
    String content =
        "<svg viewBox='0 0 200 200'>"
        + "<image width='100' height='100' href='slow.png'/>"
        + "<image x='100' width='100' height='100' href='fast.png'/></svg>";
    Bitmap image = Bitmap.createBitmap(8, 8, Bitmap.Config.ARGB_8888);
    image.eraseColor(Color.RED);
    SVGDrawable[] owner = new SVGDrawable[1];
    PreviewImageView[] views = new PreviewImageView[1];
    AtomicBoolean ready = new AtomicBoolean();
    AtomicInteger fastRequests = new AtomicInteger();
    AtomicInteger redraws = new AtomicInteger();
    try {
      onMain(() -> {
        owner[0] = new SVGDrawable(content, null, (url, cb) -> {
          if ("fast.png".equals(url)) {
            fastRequests.incrementAndGet();
            cb.onSuccess(image);
          } else if (ready.get()) {
            cb.onSuccess(image);
          } else {
            cb.onFailed();
          }
        });
        views[0] = new PreviewImageView(
            InstrumentationRegistry.getInstrumentation().getTargetContext());
        views[0].onDrawableInvalidated = () -> {
          Bitmap frame = draw(owner[0]);
          assertEquals(Color.RED, frame.getPixel(150, 50));
          assertEquals(ready.get() ? Color.RED : Color.TRANSPARENT,
                       frame.getPixel(50, 50));
          redraws.incrementAndGet();
        };
        owner[0].setCallback(views[0]);
        draw(owner[0]);
      });
      onMain(() -> {
        assertEquals(1, redraws.get());
        ready.set(true);
        owner[0].invalidateResources();
      });
      onMain(() -> {
        assertEquals(2, redraws.get());
        assertEquals(1, fastRequests.get());
      });
    } finally {
      onMain(() -> owner[0].close());
    }
  }

  @Test
  public void closeReleasesHostProvider() throws Exception {
    SVGRender.ResourceManager host = (url, cb) -> cb.onFailed();
    SVGDrawable[] owner = new SVGDrawable[1];
    onMain(() -> owner[0] = new SVGDrawable(STATIC_IMAGE, null, host));
    // Check the retained drawable directly instead of relying on GC timing.
    Field images = SVGDrawable.class.getDeclaredField("mImages");
    images.setAccessible(true);
    Object resources = images.get(owner[0]);
    Field provider = resources.getClass().getDeclaredField("provider");
    provider.setAccessible(true);
    assertSame(host, provider.get(resources));
    onMain(() -> owner[0].close());
    assertNull(provider.get(resources));
    Field cache = resources.getClass().getDeclaredField("cache");
    cache.setAccessible(true);
    assertNull(cache.get(resources));
  }

  @Test
  public void closeCancelsQueuedAndRemainingRequests() {
    AtomicInteger requests = new AtomicInteger();
    SVGDrawable[] owner = new SVGDrawable[1];
    onMain(() -> {
      try (SVGDrawable closed =
               new SVGDrawable(STATIC_IMAGE, null,
                               (url, cb) -> { requests.incrementAndGet(); })) {
        draw(closed);
      }
      String content = STATIC_IMAGE.replace(
          "</svg>", "<image width='20' height='20' href='second.png'/></svg>");
      owner[0] = new SVGDrawable(content, null, (url, cb) -> {
        requests.incrementAndGet();
        owner[0].close();
        cb.onFailed();
      });
      draw(owner[0]);
    });
    onMain(() -> assertEquals(1, requests.get()));
  }

  @Test
  public void
  previewWithoutImage_keepsAnimatedSessionAndIgnoresImageInComment() {
    Context context =
        InstrumentationRegistry.getInstrumentation().getTargetContext();
    String content =
        "<svg viewBox='0 0 200 200'><!-- <image href='ignored'/> -->"
        + "<rect width='20' height='20' fill='red'>"
        + "<animate attributeName='x' from='0' to='100' dur='1s' "
        + "repeatCount='indefinite'/></rect></svg>";
    SvgImageLoader loader = new SvgImageLoader();
    onMain(() -> {
      ImageView view = new ImageView(context);
      SvgPreview preview = new SvgPreview(content, null, view, loader);
      try {
        assertTrue(view.getDrawable() instanceof SVGDrawable);
        assertTrue(((SVGDrawable)view.getDrawable()).hasAnimations());
      } finally {
        preview.close();
        loader.close();
      }
    });
  }

  @Test
  public void dataImagePreview_reRecordsPictureWhenDecoded() throws Exception {
    Context context =
        InstrumentationRegistry.getInstrumentation().getTargetContext();
    Bitmap source = Bitmap.createBitmap(4, 4, Bitmap.Config.ARGB_8888);
    source.eraseColor(Color.GREEN);
    ByteArrayOutputStream encoded = new ByteArrayOutputStream();
    assertTrue(source.compress(Bitmap.CompressFormat.PNG, 100, encoded));
    String content =
        "<svg viewBox='0 0 200 200'><image width='100%' height='100%' "
        + "href='data:image/png;base64," +
        Base64.encodeToString(encoded.toByteArray(), Base64.NO_WRAP) +
        "'/></svg>";
    SvgImageLoader loader = new SvgImageLoader();
    CountDownLatch ready = new CountDownLatch(1);
    PreviewImageView[] views = new PreviewImageView[1];
    SvgPreview[] previews = new SvgPreview[1];
    try {
      onMain(() -> {
        views[0] = new PreviewImageView(context);
        previews[0] = new SvgPreview(content, null, views[0], loader);
        views[0].onDrawableInvalidated = ready::countDown;
        assertEquals(Color.TRANSPARENT,
                     draw(views[0].getDrawable()).getPixel(100, 100));
      });
      assertTrue(ready.await(5, TimeUnit.SECONDS));
      onMain(() -> {
        assertEquals(Color.GREEN,
                     draw(views[0].getDrawable()).getPixel(100, 100));
        previews[0].close();
        loader.clearCallbacks();
        previews[0] = new SvgPreview(content, null, views[0], loader);
        assertEquals(
            "A new preview should show cached images on its first draw",
            Color.GREEN, draw(views[0].getDrawable()).getPixel(100, 100));
      });
    } finally {
      onMain(() -> {
        if (previews[0] != null) {
          previews[0].close();
        }
        loader.close();
      });
    }
  }

  @Test
  public void dataImage_isDecodedAsynchronouslyAndCached() throws Exception {
    Bitmap source = Bitmap.createBitmap(4, 4, Bitmap.Config.ARGB_8888);
    source.eraseColor(Color.GREEN);
    ByteArrayOutputStream encoded = new ByteArrayOutputStream();
    assertTrue(source.compress(Bitmap.CompressFormat.PNG, 100, encoded));
    String url = "data:image/png;base64," +
                 Base64.encodeToString(encoded.toByteArray(), Base64.NO_WRAP);
    SvgImageLoader loader = new SvgImageLoader();
    CountDownLatch ready = new CountDownLatch(1);
    Bitmap[] result = new Bitmap[1];
    AtomicInteger misses = new AtomicInteger();
    SVGRender.BitmapRequestCallBack callback =
        new SVGRender.BitmapRequestCallBack() {
          @Override
          public void onSuccess(Bitmap bitmap) {
            result[0] = bitmap;
          }

          @Override
          public void onFailed() {
            misses.incrementAndGet();
          }
        };
    SVGRender.ResourceManager resources =
        loader.resourceManager(ready::countDown);
    try {
      onMain(() -> resources.requestBitMap(url, callback));
      assertEquals(1, misses.get());
      assertTrue(ready.await(5, TimeUnit.SECONDS));
      onMain(() -> {
        resources.requestBitMap(url, callback);
        assertNotNull(result[0]);
        assertEquals(Color.GREEN, result[0].getPixel(2, 2));
        assertEquals(1, misses.get());
      });
    } finally {
      onMain(loader::close);
    }
  }

  private static final class PreviewImageView extends ImageView {
    Runnable onDrawableInvalidated;

    PreviewImageView(Context context) { super(context); }

    @Override
    public void invalidateDrawable(Drawable drawable) {
      super.invalidateDrawable(drawable);
      if (onDrawableInvalidated != null) {
        onDrawableInvalidated.run();
      }
    }
  }

  private static Bitmap draw(Drawable drawable) {
    Bitmap output = Bitmap.createBitmap(200, 200, Bitmap.Config.ARGB_8888);
    drawable.setBounds(0, 0, 200, 200);
    drawable.draw(new Canvas(output));
    return output;
  }

  private static void onMain(Runnable action) {
    InstrumentationRegistry.getInstrumentation().runOnMainSync(action);
  }
}
