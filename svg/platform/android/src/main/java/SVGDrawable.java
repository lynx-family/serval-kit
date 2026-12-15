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
import java.util.Collection;
import java.util.Collections;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;

public class SVGDrawable
    extends PictureDrawable implements Animatable, AutoCloseable {
  @Nullable private final SVGRender.SVGSession mSession;
  private final Rect mRenderRect = new Rect();
  @Nullable private SVGRender.SVGRenderResult mCachedResult;
  @Nullable private SVGRender.SVGRenderResult mLastResult;
  @NonNull
  private List<SVGRender.SVGDiagnostic> mLastDiagnostics =
      Collections.emptyList();
  private int mCachedWidth = -1;
  private int mCachedHeight = -1;
  private final boolean mHasAnimations;
  private boolean mClosed;
  private boolean mRunning;
  private boolean mFrameCallbackPosted;
  @Nullable private ImageResources mImages;
  private Set<String> mMissingImageUrls = Collections.emptySet();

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
    this(content, color, resources, cache, 0, 0);
  }

  /**
   * For hosts that record static content on a worker and only replay it on
   * the UI thread. A positive size produces a fixed picture for static SVGs.
   * Recording reads only the cache. After accepting the picture, load the
   * URLs in {@link #getMissingImageUrls()} and record a replacement when
   * images arrive or the size changes.
   *
   * <p>Animations and unknown sizes use the regular drawable, which queries
   * {@code resources} on the main thread after drawing.
   */
  @NonNull
  public static SVGDrawable createForSize(
      @NonNull String content, @Nullable String color,
      @Nullable SVGRender.ResourceManager resources, @Nullable ImageCache cache,
      int width, int height) {
    return new SVGDrawable(content, color, resources, cache, width, height);
  }

  private SVGDrawable(@NonNull String content, @Nullable String color,
                      @Nullable SVGRender.ResourceManager resources,
                      @Nullable ImageCache cache, int width, int height) {
    super(null);
    SVGRender render = new SVGRender();
    render.setColor(color);
    SVGRender.SVGSession session = render.createSession(content);
    mHasAnimations = session.isValid() && session.hasAnimations();
    if (!mHasAnimations && width > 0 && height > 0 && session.isValid()) {
      mSession = null;
      // The worker owns the session until recording ends. Only the completed
      // picture and its cache misses cross over to the UI thread.
      try {
        RecordingImages images = new RecordingImages(cache);
        render.setResourceManager(images);
        mRenderRect.set(0, 0, width, height);
        mLastResult = session.renderPictureAtTimeWithResult(mRenderRect, 0.0);
        mLastDiagnostics = mLastResult.diagnostics;
        if (images.missing != null) {
          mMissingImageUrls = Collections.unmodifiableSet(images.missing);
        }
        setPicture(mLastResult.picture);
        setBounds(mRenderRect);
      } finally {
        session.close();
      }
      return;
    }
    mSession = session;
    if (resources != null || cache != null) {
      mImages = new ImageResources(resources, cache);
      render.setResourceManager(mImages);
    }
    if (mHasAnimations) {
      start();
    }
  }

  /** Unresolved hrefs in a fixed picture created by {@link #createForSize}. */
  @NonNull
  public Set<String> getMissingImageUrls() {
    return mMissingImageUrls;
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
    @Nullable private final ImageCache cache;
    @Nullable private Set<String> missing;

    RecordingImages(@Nullable ImageCache cache) { this.cache = cache; }

    @Override
    public void requestBitMap(String url, SVGRender.BitmapRequestCallBack cb) {
      Bitmap image = cache == null ? null : cache.get(url);
      if (image != null) {
        cb.onSuccess(image);
      } else {
        if (missing == null) {
          missing = new LinkedHashSet<>();
        }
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
      if (mClosed) {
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
          if (mClosed) {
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
  protected void onBoundsChange(Rect bounds) {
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

  @Override
  public void close() {
    if (mClosed) {
      return;
    }
    stop();
    if (mSession == null && mLastResult != null) {
      setPicture(null);
      mLastResult = null;
      mMissingImageUrls = Collections.emptySet();
    }
    if (mImages != null) {
      mImages.close();
      // A recorded Picture can retain image data after the cache is cleared.
      mCachedResult = null;
      mLastResult = null;
    }
    if (mSession != null) {
      mSession.close();
    }
    mClosed = true;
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
