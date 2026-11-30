// Copyright 2024 The Lynx Authors. All rights reserved.
// Licensed under the Apache License Version 2.0 that can be found in the
// LICENSE file in the root directory of this source tree.
package com.lynx.markdown;

import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import com.lynx.textra.JavaFontManager;
import com.lynx.textra.JavaTypeface;
import com.lynx.textra.TTText;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Hashtable;
import java.util.Map;

public class MarkdownResourceManager {
  private static final int INDEX_MASK = 0x00ffffff;
  private static final int TYPE_MASK = 0xff000000;
  private static final int IMAGE_TYPE = 0;
  private static final int FORMULA_TYPE = 1 << 24;

  private final ArrayList<Object> mRunDelegateList;
  private final ArrayDeque<Integer> mFreeSlots = new ArrayDeque<>();
  private final Map<Object, Integer> mIDMap;
  private final JavaFontManager mFontManager;

  public MarkdownResourceManager() {
    mRunDelegateList = new ArrayList<>();
    mRunDelegateList.add(null);
    mIDMap = new Hashtable<>();
    mFontManager = TTText.mFontManager;
  }

  public synchronized int add(Drawable run_delegate) {
    if (run_delegate == null)
      return 0;
    int id = find(run_delegate);
    if (id != -1)
      return id;
    id = addDelegate(run_delegate, IMAGE_TYPE);
    if (id != 0)
      mIDMap.put(run_delegate, id);
    return id;
  }

  public JavaTypeface add(Typeface font, String families, int weight,
                          int style) {
    if (font == null) {
      families = "";
    }
    return mFontManager.CreateOrRegisterTypeface(font, families, weight,
                                                 style == Typeface.ITALIC);
  }

  public synchronized Drawable getRunDelegate(int id) {
    if ((id & TYPE_MASK) != IMAGE_TYPE || id >= mRunDelegateList.size()) {
      return null;
    }
    return (Drawable)mRunDelegateList.get(id);
  }

  synchronized int addFormula(MarkdownFormulaRunDelegate formula) {
    return addDelegate(formula, FORMULA_TYPE);
  }

  static boolean isFormula(int id) { return (id & TYPE_MASK) == FORMULA_TYPE; }

  synchronized MarkdownFormulaRunDelegate getFormula(int id) {
    return (MarkdownFormulaRunDelegate)mRunDelegateList.get(id & INDEX_MASK);
  }

  synchronized void releaseFormula(int id) {
    int index = id & INDEX_MASK;
    mRunDelegateList.set(index, null);
    mFreeSlots.addLast(index);
  }

  private int addDelegate(Object delegate, int type) {
    int index;
    if (mFreeSlots.isEmpty()) {
      index = mRunDelegateList.size();
      if (index > INDEX_MASK)
        return 0;
      mRunDelegateList.add(delegate);
    } else {
      index = mFreeSlots.removeLast();
      mRunDelegateList.set(index, delegate);
    }
    return type | index;
  }

  public JavaTypeface getFont(int id) {
    return mFontManager.GetTypefaceByIndex(id);
  }

  private int find(Object obj) {
    if (obj == null)
      return -1;
    Integer id = mIDMap.get(obj);
    if (id == null) {
      return -1;
    }
    return id;
  }
}
