/*
 * Copyright (C) 2007 David L Parsons.
 * The redistribution terms are provided in the COPYRIGHT file that must
 * be distributed with this source code.
 *
 * Use of this source code is governed by a BSD-style license
 * that can be found in the COPYRIGHT file in the root of the source
 * tree.
 *
 * This file may have been modified by The Lynx Authors.
 */

#ifndef MARKDOWN_THIRD_PARTY_DISCOUNT_DISCOUNT_LITE_DISCOUNT_CSTRING_H_
#define MARKDOWN_THIRD_PARTY_DISCOUNT_DISCOUNT_LITE_DISCOUNT_CSTRING_H_

#include <stdlib.h>
#include <string.h>

namespace serval::markdown::discount {

template <typename T>
struct String {
  T* text;
  int size, alloc;
};

template <typename T>
struct Anchor {
  T *text, *end;
};

using Cstring = String<char>;

extern void Csputc(int, Cstring*);
extern int Csprintf(Cstring*, char*, ...);
extern int Cswrite(Cstring*, char*, int);

}  // namespace serval::markdown::discount

#endif  // MARKDOWN_THIRD_PARTY_DISCOUNT_DISCOUNT_LITE_DISCOUNT_CSTRING_H_
