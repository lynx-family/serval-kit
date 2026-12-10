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
#ifndef MARKDOWN_THIRD_PARTY_DISCOUNT_DISCOUNT_LITE_DISCOUNT_CSTRING_PRIVATE_H_
#define MARKDOWN_THIRD_PARTY_DISCOUNT_DISCOUNT_LITE_DISCOUNT_CSTRING_PRIVATE_H_

#include "discount_cstring.h"

namespace serval::markdown::discount {

template <typename T>
T& Expand(String<T>& string) {
  const int index = string.size++;
  if (string.size >= string.alloc) {
    string.alloc += 100;
    string.text =
        static_cast<T*>(realloc(string.text, sizeof(T) * string.alloc));
  }
  return string.text[index];
}

template <typename T>
void Delete(String<T>& string) {
  if (string.alloc) {
    free(string.text);
    string.alloc = 0;
  }
  string.size = 0;
}

template <typename T>
void Clip(String<T>& string, int index, int size) {
  if (index >= 0 && size > 0 && index + size <= string.size) {
    memmove(string.text + index, string.text + index + size,
            (string.size - index - size + 1) * sizeof(T));
    string.size -= size;
  }
}

template <typename T>
void Attach(Anchor<T>& anchor, T* item) {
  if (anchor.text) {
    anchor.end->next = item;
  } else {
    anchor.text = item;
  }
  anchor.end = item;
}

}  // namespace serval::markdown::discount

#endif  // MARKDOWN_THIRD_PARTY_DISCOUNT_DISCOUNT_LITE_DISCOUNT_CSTRING_PRIVATE_H_
