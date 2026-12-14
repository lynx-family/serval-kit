/* markdown: a C implementation of John Gruber's Markdown markup language.
 *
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
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// #include "config.h"

#include "discount_cstring.h"
#include "discount_cstring_private.h"
#include "discount_markdown.h"
// #include "amalloc.h"

namespace serval::markdown::discount {

/* free a (single) line
 */
void ___mkd_freeLine(Line* ptr) {
  if (ptr->fence_class)
    free(ptr->fence_class);
  Delete(ptr->text);
  free(ptr);
}

/* free a list of lines
 */
void ___mkd_freeLines(Line* p) {
  while (p) {
    Line* next = p->next;
    ___mkd_freeLine(p);
    p = next;
  }
}

/* bye bye footnote.
 */
void ___mkd_freefootnote(Footnote* f) {
  Delete(f->tag);
  Delete(f->link);
  Delete(f->title);
  //    if ( f->text) ___mkd_freeParagraph(f->text);
}

/* bye bye footnotes.
 */
void ___mkd_freefootnotes(MMIOT* f) {
  int i;

  if (f->footnotes) {
    for (i = 0; i < f->footnotes->note.size; i++)
      ___mkd_freefootnote(&f->footnotes->note.text[i]);
    Delete(f->footnotes->note);
    free(f->footnotes);
  }
}

/* initialize a new MMIOT
 */
void ___mkd_initmmiot(MMIOT* f, void* footnotes) {
  if (f) {
    memset(f, 0, sizeof *f);
    f->in = {};
    f->out = {};
    f->Q = {};
    if (footnotes)
      f->footnotes = static_cast<footnote_list*>(footnotes);
    else {
      f->footnotes = static_cast<footnote_list*>(malloc(sizeof(footnote_list)));
      f->footnotes->note = {};
    }
  }
}

/* free the contents of a MMIOT, but leave the object alone.
 */
void ___mkd_freemmiot(MMIOT* f, void* footnotes) {
  if (f) {
    Delete(f->in);
    Delete(f->out);
    Delete(f->Q);
    if (f->footnotes != footnotes)
      ___mkd_freefootnotes(f);
    memset(f, 0, sizeof *f);
  }
}

/* free lines up to an barrier.
 */
void ___mkd_freeLineRange(Line* anchor, Line* stop) {
  Line* r = anchor->next;

  if (r != stop) {
    while (r && (r->next != stop))
      r = r->next;
    if (r)
      r->next = 0;
    ___mkd_freeLines(anchor->next);
  }
  anchor->next = 0;
}

/* clean up everything allocated in __mkd_compile()
 */
void mkd_cleanup(Document* doc) {
  if (doc && (doc->magic == DISCOUNT_VALID_DOCUMENT)) {
    if (doc->ctx) {
      ___mkd_freemmiot(doc->ctx, 0);
      free(doc->ctx);
    }

    //	if ( doc->code) ___mkd_freeParagraph(doc->code);
    if (doc->title)
      ___mkd_freeLine(doc->title);
    if (doc->author)
      ___mkd_freeLine(doc->author);
    if (doc->date)
      ___mkd_freeLine(doc->date);
    if (doc->content.text)
      ___mkd_freeLines(doc->content.text);
    memset(doc, 0, sizeof doc[0]);
    free(doc);
  }
}

}  // namespace serval::markdown::discount
