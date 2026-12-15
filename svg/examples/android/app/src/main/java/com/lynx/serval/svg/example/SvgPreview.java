// Copyright 2026 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
package com.lynx.serval.svg.example;

import android.widget.ImageView;
import com.lynx.serval.svg.SVGDrawable;

final class SvgPreview implements AutoCloseable {
  private final SVGDrawable drawable;

  SvgPreview(String content, String color, ImageView view,
             SvgImageLoader imageLoader) {
    drawable = new SVGDrawable(content, color,
                               imageLoader.resourceManager(this::onImageReady),
                               imageLoader.cache);
    view.setImageDrawable(drawable);
  }

  private void onImageReady() { drawable.invalidateResources(); }

  @Override
  public void close() {
    drawable.close();
  }
}
