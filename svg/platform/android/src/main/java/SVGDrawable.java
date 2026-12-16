// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.

package com.lynx.serval.svg;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Picture;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.drawable.Animatable;
import android.graphics.drawable.PictureDrawable;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.view.Choreographer;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import java.lang.ref.WeakReference;
import java.util.Collection;
import java.util.Collections;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.Executor;
import java.util.concurrent.Executors;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.atomic.AtomicBoolean;

public class SVGDrawable
    extends PictureDrawable implements Animatable, AutoCloseable {
  @Nullable private SVGRender.SVGSession mSession;
  private final Rect mRenderRect = new Rect();
  @Nullable private SVGRender.SVGRenderResult mCachedResult;
  @Nullable private SVGRender.SVGRenderResult mLastResult;
  @NonNull
  private List<SVGRender.SVGDiagnostic> mLastDiagnostics =
      Collections.emptyList();
  private int mCachedWidth = -1;
  private int mCachedHeight = -1;
  private boolean mHasAnimations;
  @Nullable private volatile Playback mPlayback;
  private boolean mClosed;
  private boolean mRunning;
  private boolean mFrameCallbackPosted;
  @Nullable private ImageResources mImages;

  private final Choreographer.FrameCallback mFrameCallback =
      new Choreographer.FrameCallback() {
        @Override
        public void doFrame(long frameTimeNanos) {
          mFrameCallbackPosted = false;
          if (mRunning && !mClosed && isVisible()) {
            mRunning =
                mSession != null && mSession.onFrameTimeNanos(frameTimeNanos);
            invalidateSelf();
          }
        }
      };

  public interface ImageLoader {
    /**
     * Called once per missing href on the main thread. Complete once on any
     * thread with onSuccess(bitmap) or onFailed(). Keep the bitmap valid
     * until the drawable is closed.
     */
    void load(@NonNull String href,
              @NonNull SVGRender.BitmapRequestCallBack callback);
  }

  /** Create once, attach to the host and call updateData on the UI thread. */
  public SVGDrawable() { super(null); }

  /**
   * Updates this drawable in place. Parsing and static recording run on a
   * worker. Empty content clears the drawable. Pass the viewport in pixels,
   * or set positive bounds later. Close the drawable when disposing the host.
   *
   * <p>Pass a background executor for parsing and all static recordings, or
   * null for the SDK serial worker. The caller owns the executor. Work that
   * is rejected or dispatched on the main thread uses the SDK worker.
   */
  public void updateData(@Nullable String content, int width, int height,
                         @Nullable String color, @Nullable ImageLoader loader,
                         @Nullable Executor renderExecutor) {
    if (mClosed) {
      return;
    }
    Playback previous = mPlayback;
    if (previous != null && previous.animationRenderer != null &&
        previous.content.equals(content)) {
      // A color or viewport update must not restart the animation clock.
      SVGRender render = previous.animationRenderer;
      render.setColor(color);
      if (previous.loader != loader) {
        Playback next = new Playback(content, color, loader, renderExecutor);
        next.play = previous.play;
        mPlayback = next;
        next.bindAnimationImages(render);
      }
      setBounds(0, 0, width, height);
      invalidateSelf();
      return;
    }
    clearDocument();
    setBounds(0, 0, width, height);
    if (content != null && !content.isEmpty()) {
      Playback next = new Playback(content, color, loader, renderExecutor);
      mPlayback = next;
      next.record();
    }
    invalidateSelf();
  }

  private static final Executor DEFAULT_WORKER =
      Executors.newSingleThreadExecutor();

  // Only one recording per update can be in flight. Worker code owns its
  // session until it either closes it or hands it to the animation player.
  private final class Playback {
    final String content;
    final String color;
    final ImageLoader loader;
    final Executor executor;
    final ImageCache cache = new ImageCache();
    final Handler main = new Handler(Looper.getMainLooper());
    final Set<String> requested = new LinkedHashSet<>();
    @Nullable SVGRender animationRenderer;
    boolean recording;
    boolean play = true;

    Playback(String content, String color, ImageLoader loader,
             Executor renderExecutor) {
      this.content = content;
      this.color = color;
      this.loader = loader;
      executor = renderExecutor != null ? renderExecutor : DEFAULT_WORKER;
    }

    void record() {
      final int width = getBounds().width();
      final int height = getBounds().height();
      if (mPlayback != this || recording || mHasAnimations || width <= 0 ||
          height <= 0) {
        return;
      }
      recording = true;
      Runnable task = new Runnable() {
        @Override
        public void run() {
          // A direct executor or CallerRunsPolicy must not rasterize on UI.
          if (Looper.myLooper() == Looper.getMainLooper()) {
            DEFAULT_WORKER.execute(this);
          } else {
            recordOnWorker(width, height);
          }
        }
      };
      try {
        executor.execute(task);
      } catch (RejectedExecutionException rejected) {
        DEFAULT_WORKER.execute(task);
      }
    }

    private void recordOnWorker(final int width, final int height) {
      if (mPlayback != this) {
        return;
      }
      final SVGRender render = new SVGRender();
      render.setColor(color);
      final SVGRender.SVGSession session = render.createSession(content);
      if (!session.isValid()) {
        session.close();
        main.post(new Runnable() {
          @Override
          public void run() {
            recording = false;
          }
        });
        return;
      }
      if (session.hasAnimations()) {
        main.post(new Runnable() {
          @Override
          public void run() {
            attachAnimation(render, session);
          }
        });
        return;
      }
      final RecordingImages images = new RecordingImages(cache);
      final SVGRender.SVGRenderResult result =
          images.record(render, session, new Rect(0, 0, width, height));
      main.post(new Runnable() {
        @Override
        public void run() {
          publish(width, height, result, images);
        }
      });
    }

    void attachAnimation(SVGRender render, SVGRender.SVGSession session) {
      if (mPlayback != this) {
        session.close();
        return;
      }
      recording = false;
      mSession = session;
      mHasAnimations = true;
      bindAnimationImages(render);
      if (play && isVisible()) {
        start();
      } else {
        invalidateSelf();
      }
    }

    void bindAnimationImages(SVGRender render) {
      animationRenderer = render;
      if (mImages != null) {
        mImages.close();
      }
      if (loader == null) {
        mImages = null;
      } else {
        SVGRender.ResourceManager provider = new SVGRender.ResourceManager() {
          @Override
          public void requestBitMap(String url,
                                    SVGRender.BitmapRequestCallBack callback) {
            // Report a synchronous miss. The loader refreshes the player on completion.
            request(url);
            callback.onFailed();
          }
        };
        mImages = new ImageResources(provider, cache);
      }
      render.setResourceManager(mImages);
    }

    void publish(int width, int height, SVGRender.SVGRenderResult result,
                 RecordingImages images) {
      recording = false;
      if (mPlayback != this) {
        return;
      }
      if (width != getBounds().width() || height != getBounds().height()) {
        record();
        return;
      }
      mLastResult = result;
      mLastDiagnostics = result.diagnostics;
      setPicture(result.picture);
      invalidateSelf();
      for (String href : images.missing) {
        if (cache.get(href) != null) {
          // A second image arrived while the worker was recording.
          record();
        } else {
          request(href);
        }
      }
    }

    void request(String href) {
      if (mPlayback != this || loader == null || !requested.add(href)) {
        return;
      }
      loader.load(href, new LoadCallback(this, href));
    }

    void loaded(String href, Bitmap bitmap) {
      if (mPlayback != this || bitmap == null || bitmap.isRecycled()) {
        return;
      }
      cache.put(href, bitmap);
      if (mHasAnimations) {
        invalidateResources();
      } else {
        record();
      }
    }
  }

  // A loader may retain a completion after the host has discarded its view.
  private static final class LoadCallback
      implements SVGRender.BitmapRequestCallBack {
    private final WeakReference<Playback> owner;
    private final String href;
    private final AtomicBoolean done = new AtomicBoolean();

    LoadCallback(Playback playback, String href) {
      owner = new WeakReference<>(playback);
      this.href = href;
    }

    @Override
    public void onSuccess(final Bitmap bitmap) {
      final Playback playback = owner.get();
      if (playback != null && done.compareAndSet(false, true)) {
        playback.main.post(new Runnable() {
          @Override
          public void run() {
            playback.loaded(href, bitmap);
          }
        });
      }
    }

    @Override
    public void onFailed() {
      done.set(true);
    }
  }

  public SVGDrawable(Picture picture) {
    super(picture);
    mSession = null;
    mHasAnimations = false;
  }

  public SVGDrawable(@NonNull String content) { this(content, null); }

  public SVGDrawable(@NonNull String content, @Nullable String color) {
    this(content, color, null);
  }

  /**
   * Creates a drawable for static or animated SVG content. Use it on the UI
   * thread. The drawable queries {@code resources} for missing URLs after
   * drawing. Pass a shared {@link ImageCache} to reuse images across drawables.
   *
   * <p>Call {@code onSuccess(bitmap)} or {@code onFailed()} before returning
   * from {@code requestBitMap}. For an asynchronous load, report a miss now
   * and call {@link #invalidateResources()} on the UI thread only after the
   * bitmap becomes available in the host cache.
   *
   * <p>The caller owns the bitmaps. Closing a drawable releases its reference
   * to the cache without clearing it. Do not recycle, modify, or
   * return them to a bitmap pool while the drawable is using them.
   */
  public SVGDrawable(@NonNull String content, @Nullable String color,
                     @Nullable SVGRender.ResourceManager resources) {
    this(content, color, resources, null);
  }

  /**
   * Shares decoded images across drawables using the same loader. Omitting
   * the cache gives this drawable a private cache. Cache hits also work
   * without a resource manager. Pending requests are local.
   */
  public SVGDrawable(@NonNull String content, @Nullable String color,
                     @Nullable SVGRender.ResourceManager resources,
                     @Nullable ImageCache cache) {
    super(null);
    SVGRender render = new SVGRender();
    render.setColor(color);
    mSession = render.createSession(content);
    mHasAnimations = mSession.hasAnimations();
    if (resources != null || cache != null) {
      mImages = new ImageResources(resources, cache);
      render.setResourceManager(mImages);
    }
    if (mHasAnimations) {
      start();
    }
  }

  /**
   * Decoded images for one loader, keyed by exact href. Keep images valid
   * until all drawables using them have closed. This cache never recycles them.
   */
  public static final class ImageCache {
    private final ConcurrentHashMap<String, Bitmap> images =
        new ConcurrentHashMap<>();

    @Nullable
    public Bitmap get(@NonNull String href) {
      Bitmap image = images.get(href);
      return image != null && !image.isRecycled() ? image : null;
    }

    public void put(@NonNull String href, @NonNull Bitmap image) {
      if (!image.isRecycled()) {
        images.put(href, image);
      }
    }

    public Collection<Bitmap> values() {
      return Collections.unmodifiableCollection(images.values());
    }

    public void clear() { images.clear(); }
  }

  // Retry unresolved images without resetting the animation or hiding cache hits.
  public void invalidateResources() {
    if (mImages != null && !mClosed) {
      mImages.retryMissing();
    }
  }

  private static final class RecordingImages
      implements SVGRender.ResourceManager {
    private final ImageCache cache;
    final Set<String> missing = new LinkedHashSet<>();

    RecordingImages(ImageCache cache) { this.cache = cache; }

    // Close on the worker before publishing the completed picture to the UI.
    SVGRender.SVGRenderResult record(SVGRender render,
                                     SVGRender.SVGSession session,
                                     Rect bounds) {
      try {
        render.setResourceManager(this);
        return session.renderPictureAtTimeWithResult(bounds, 0.0);
      } finally {
        session.close();
      }
    }

    @Override
    public void requestBitMap(String url, SVGRender.BitmapRequestCallBack cb) {
      Bitmap image = cache.get(url);
      if (image != null) {
        cb.onSuccess(image);
      } else {
        missing.add(url);
        cb.onFailed();
      }
    }
  }

  // Only this cache is visible to SVGRender while the native session is locked.
  private final class ImageResources
      implements SVGRender.ResourceManager, Runnable {
    @Nullable private SVGRender.ResourceManager provider;
    private final Handler main = new Handler(Looper.getMainLooper());
    private ImageCache cache;
    private final Set<String> missing = new LinkedHashSet<>();
    private final Set<String> pending = new LinkedHashSet<>();
    private boolean posted;

    ImageResources(@Nullable SVGRender.ResourceManager provider,
                   @Nullable ImageCache cache) {
      this.provider = provider;
      this.cache = cache != null ? cache : new ImageCache();
    }

    @Override
    public void requestBitMap(String url, SVGRender.BitmapRequestCallBack cb) {
      Bitmap image = cache.get(url);
      if (image != null) {
        cb.onSuccess(image);
      } else if (missing.add(url) && provider != null) {
        pending.add(url);
        schedule();
      }
    }

    void retryMissing() {
      pending.addAll(missing);
      schedule();
    }

    private void schedule() {
      if (!posted && !pending.isEmpty()) {
        posted = main.post(this);
      }
    }

    @Override
    public void run() {
      posted = false;
      SVGRender.ResourceManager host = provider;
      if (mImages != this) {
        return;
      }
      String[] urls = pending.toArray(new String[0]);
      pending.clear();
      boolean changed = false;
      for (String url : urls) {
        // Another drawable or the loader may have filled the cache since draw.
        if (cache.get(url) == null) {
          if (host == null) {
            continue;
          }
          ImageResult result = new ImageResult();
          host.requestBitMap(url, result);
          if (mImages != this) {
            return;
          }
          if (result.bitmap != null) {
            cache.put(url, result.bitmap);
          }
          if (cache.get(url) == null) {
            continue;
          }
        }
        missing.remove(url);
        pending.remove(url);
        changed = true;
      }
      if (changed) {
        mCachedResult = null;
        invalidateSelf();
      }
    }

    void close() {
      provider = null;
      main.removeCallbacks(this);
      pending.clear();
      missing.clear();
      cache = null;
    }
  }

  private static final class ImageResult
      implements SVGRender.BitmapRequestCallBack {
    Bitmap bitmap;

    @Override
    public void onSuccess(Bitmap image) {
      bitmap = image;
    }

    @Override
    public void onFailed() {}
  }

  public boolean hasAnimations() { return mHasAnimations; }

  /**
   * The last static picture may require hardware playback. For a software
   * snapshot, draw this drawable into the destination canvas directly.
   */
  @Nullable
  public SVGRender.SVGRenderResult getLastRenderResult() {
    return mLastResult;
  }

  @NonNull
  public List<SVGRender.SVGDiagnostic> getLastDiagnostics() {
    return mLastDiagnostics;
  }

  @Override
  public void draw(Canvas canvas) {
    if (mClosed) {
      return;
    }
    Rect bounds = getBounds();
    if (bounds.width() <= 0 || bounds.height() <= 0) {
      return;
    }
    if (mHasAnimations) {
      if (drawAnimatedFrame(canvas, bounds)) {
        postFrameCallback();
      }
      return;
    }
    Picture picture = pictureForBounds(bounds, canvas.isHardwareAccelerated());
    if (picture == null) {
      return;
    }
    int saveCount = canvas.save();
    try {
      canvas.translate(bounds.left, bounds.top);
      canvas.drawPicture(picture);
    } finally {
      canvas.restoreToCount(saveCount);
    }
  }

  @Override
  public int getIntrinsicWidth() {
    return mPlayback != null ? getBounds().width() : super.getIntrinsicWidth();
  }

  @Override
  public int getIntrinsicHeight() {
    return mPlayback != null ? getBounds().height()
                             : super.getIntrinsicHeight();
  }

  @Override
  protected void onBoundsChange(Rect bounds) {
    if (mPlayback != null &&
        (getPicture() == null || getPicture().getWidth() != bounds.width() ||
         getPicture().getHeight() != bounds.height())) {
      mPlayback.record();
    }
    mCachedResult = null;
    mCachedWidth = -1;
    mCachedHeight = -1;
    if (mHasAnimations && mRunning && !mClosed && bounds.width() > 0 &&
        bounds.height() > 0) {
      invalidateSelf();
      postFrameCallback();
    }
  }

  @Override
  public void start() {
    if (mPlayback != null) {
      mPlayback.play = true;
    }
    if (!mHasAnimations || mClosed) {
      return;
    }
    if (!mRunning) {
      mSession.startAnimation();
      mRunning = mSession.needsAnimationFrame();
      invalidateSelf();
      postFrameCallback();
    }
  }

  @Override
  public void stop() {
    if (mPlayback != null) {
      mPlayback.play = false;
    }
    mRunning = false;
    if (mSession != null) {
      mSession.stopAnimation();
    }
    removeFrameCallback();
  }

  @Override
  public boolean isRunning() {
    return mRunning;
  }

  @Override
  public boolean setVisible(boolean visible, boolean restart) {
    boolean changed = super.setVisible(visible, restart);
    if (visible) {
      if (restart) {
        resetAnimationClock();
      }
      start();
    } else {
      stop();
    }
    return changed;
  }

  private void clearDocument() {
    // Invalidate pending jobs before releasing the current session. A worker
    // may still post its result, even for the same content and dimensions.
    mPlayback = null;
    stop();
    if (mImages != null) {
      mImages.close();
      mImages = null;
    }
    if (mSession != null) {
      mSession.close();
      mSession = null;
    }
    mHasAnimations = false;
    mCachedResult = null;
    mLastResult = null;
    mLastDiagnostics = Collections.emptyList();
    setPicture(null);
  }

  @Override
  public void close() {
    if (!mClosed) {
      mClosed = true;
      clearDocument();
    }
  }

  @Override
  public void setAlpha(int alpha) {}

  @Override
  public void setColorFilter(ColorFilter colorFilter) {}

  @Override
  public int getOpacity() {
    return PixelFormat.TRANSLUCENT;
  }

  @Nullable
  private Picture pictureForBounds(Rect bounds, boolean hardwarePlayback) {
    if (mSession == null) {
      return getPicture();
    }
    if (!mSession.isValid()) {
      return null;
    }
    int width = bounds.width();
    int height = bounds.height();
    mRenderRect.set(0, 0, width, height);
    if (mCachedResult == null || mCachedWidth != width ||
        mCachedHeight != height ||
        (!hardwarePlayback && Build.VERSION.SDK_INT >= Build.VERSION_CODES.P &&
         mCachedResult.picture.requiresHardwareAcceleration())) {
      // A software snapshot may follow a hardware draw at the same size.
      mCachedResult = mSession.renderPictureAtTimeWithResult(mRenderRect, 0.0,
                                                             hardwarePlayback);
      mCachedWidth = width;
      mCachedHeight = height;
    }
    mLastResult = mCachedResult;
    mLastDiagnostics = mCachedResult.diagnostics;
    return mCachedResult.picture;
  }

  private boolean drawAnimatedFrame(@NonNull Canvas canvas, Rect bounds) {
    if (mSession == null || !mSession.isValid()) {
      mLastDiagnostics = Collections.emptyList();
      return false;
    }
    mLastResult = null;
    mRenderRect.set(0, 0, bounds.width(), bounds.height());
    int saveCount = canvas.save();
    try {
      canvas.translate(bounds.left, bounds.top);
      mSession.renderCurrentFrameToCanvas(canvas, mRenderRect);
      mLastDiagnostics = Collections.emptyList();
    } finally {
      canvas.restoreToCount(saveCount);
    }
    return true;
  }

  private void resetAnimationClock() {
    if (mSession != null) {
      mSession.resetAnimationClock();
    }
  }

  private void postFrameCallback() {
    if (!mHasAnimations || !mRunning || mClosed || !isVisible() ||
        mSession == null || !mSession.needsAnimationFrame() ||
        mFrameCallbackPosted || Looper.myLooper() != Looper.getMainLooper()) {
      return;
    }
    Choreographer.getInstance().postFrameCallback(mFrameCallback);
    mFrameCallbackPosted = true;
  }

  private void removeFrameCallback() {
    if (!mFrameCallbackPosted || Looper.myLooper() != Looper.getMainLooper()) {
      return;
    }
    Choreographer.getInstance().removeFrameCallback(mFrameCallback);
    mFrameCallbackPosted = false;
  }
}
