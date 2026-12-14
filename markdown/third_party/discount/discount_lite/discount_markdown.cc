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
// #include "config.h"

#include "discount_markdown.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "discount_cstring.h"
#include "discount_cstring_private.h"

namespace serval::markdown::discount {

int line_whitespace_indent(Line* t);
typedef int (*stfu)(const void*, const void*);

// Returns whether blank lines separate direct blocks at this level.
static bool compile(Line*, MMIOT*);

static int need_to_initrng = 1;

#define INITRNG(x) srand((unsigned int)x)

void mkd_init_flags(mkd_flag_t* p) {
  memset(p, 0, sizeof(*p));
}

int ___mkd_different(mkd_flag_t* dst, mkd_flag_t* src) {
  int i;
  mkd_flag_t zeroes;

  if (dst == 0 || src == 0) {
    mkd_init_flags(&zeroes);
    if (!dst)
      dst = &zeroes;
    if (!src)
      src = &zeroes;
  }

  for (i = 0; i < MKD_NR_FLAGS; i++)
    if (DISCOUNT_IS_FLAG_SET(src, i) != DISCOUNT_IS_FLAG_SET(dst, i))
      return 1;

  return 0;
}

void mkd_initialize(void) {
  if (need_to_initrng) {
    need_to_initrng = 0;
    INITRNG(time(0));
  }
}

/* trim leading characters from a line, then adjust the dle.
 */
void __mkd_trim_line(Line* p, int clip) {
  if (clip >= p->text.size) {
    p->markdown_offset += p->text.size;
    p->text.size = p->dle = p->white_space = 0;
    p->text.text[0] = 0;
  } else if (clip > 0) {
    Clip(p->text, 0, clip);
    p->markdown_offset += clip;
    p->dle = mkd_firstnonblank(p);
    p->white_space = line_whitespace_indent(p);
  }
}

/* case insensitive string sort for Footnote tags.
 */
int __mkd_footsort(Footnote* a, Footnote* b) {
  int i;
  char ac, bc;

  if (a->tag.size != b->tag.size)
    return a->tag.size - b->tag.size;

  for (i = 0; i < a->tag.size; i++) {
    ac = tolower(a->tag.text[i]);
    bc = tolower(b->tag.text[i]);

    if (isspace(ac) && isspace(bc))
      continue;
    if (ac != bc)
      return ac - bc;
  }
  return 0;
}

/* find the first blank character after position <i>
 */
static int nextblank(Line* t, int i) {
  while ((i < t->text.size) && !isspace(t->text.text[i]))
    ++i;
  return i;
}

/* find the next nonblank character after position <i>
 */
static int nextnonblank(Line* t, int i) {
  while ((i < t->text.size) && isspace(t->text.text[i]))
    ++i;
  return i;
}

int line_whitespace_indent(Line* t) {
  int i = 0;
  int count = 0;
  while ((i < t->text.size) && isspace(t->text.text[i])) {
    ++i;
    if (t->text.text[i] == '\t') {
      count += 4;
    } else {
      count += 1;
    }
  }
  return count;
}

/* find the first nonblank character on the Line.
 */
int mkd_firstnonblank(Line* p) {
  return nextnonblank(p, 0);
}

static inline int blankline(Line* p) {
  return !(p && (p->text.size > p->dle));
}

static Line* skipempty(Line* p) {
  while (p && (p->dle == p->text.size))
    p = p->next;
  return p;
}

void ___mkd_tidy(Cstring* t) {
  while (t->size && isspace(t->text[t->size - 1]))
    --t->size;
}

#define UNCHECK(t) ((t)->is_checked = 0)

/*
 * walk a line, seeing if it's any of half a dozen interesting regular
 * types.
 */
static void checkline(Line* l, mkd_flag_t* flags) {
  int eol, i;
  int dashes = 0, equals = 0, underscores = 0, stars = 0, tildes = 0, other = 0,
      backticks = 0;
  int c, first;

  l->is_checked = 1;
  l->kind = chk_text;
  l->is_fenced = 0;
  l->count = 0;

  if (l->white_space >= 4) {
    l->kind = chk_code;
    return;
  }

  for (eol = l->text.size; eol > l->dle && isspace(l->text.text[eol - 1]);
       --eol)
    ;

  if (DISCOUNT_IS_FLAG_SET(flags, MKD_FENCEDCODE) &&
      !DISCOUNT_IS_FLAG_SET(flags, MKD_STRICT)) {
    first = l->text.text[l->dle];

    if (first == '~' || first == '`') {
      for (i = l->dle; i < eol; i++) {
        c = l->text.text[i];

        if ((c != '~') && (c != '`') && (c != first))
          break;
        l->count++;
      }

      if (l->count > 1) {
        l->kind = (first == '`' ? chk_backtick : chk_tilde);
        l->is_fenced = 1;
        return;
      }
    }
  }

  for (i = l->dle; i < eol; i++) {
    if ((c = l->text.text[i]) != ' ')
      l->count++;

    switch (c) {
      case '-':
        dashes = 1;
        break;
      case ' ':
        break;
      case '=':
        equals = 1;
        break;
      case '_':
        underscores = 1;
        break;
      case '*':
        stars = 1;
        break;
      default:
        other = 1;
        break;
    }
  }

  if (dashes + equals + underscores + stars + tildes + backticks > 1)
    return;

  if (!other) {
    if (underscores || stars)
      l->kind = chk_hr;
    else if (dashes)
      l->kind = chk_dash;
    else if (equals)
      l->kind = chk_equal;
    return;
  }

  if (tildes) {
    l->kind = chk_tilde;
  } else if (backticks) {
    l->kind = chk_backtick;
  }
}

/* footnotes look like ^<whitespace>{0,3}[stuff]: <content>$
 */
static int isfootnote(Line* t) {
  int i;

  if (((i = t->white_space) > 3) || (t->text.text[i] != '['))
    return 0;

  for (++i; i < t->text.size; ++i) {
    if (t->text.text[i] == '[')
      return 0;
    else if (t->text.text[i] == ']')
      return (t->text.text[i + 1] == ':');
  }
  return 0;
}

static inline int isquote(Line* t) {
  return (t->white_space < 4 && t->text.text[t->dle] == '>');
}

static inline int codefence(Line* t) {
  int dle = t->dle;
  return t->text.size >= dle + 3 &&
         (t->text.text[dle] == '`' && t->text.text[dle + 1] == '`' &&
          t->text.text[dle + 2] == '`');
}

static inline int isfencecode(Line* t, Line** end, int* indent) {
  if (!codefence(t)) {
    return 0;
  }
  *indent = t->dle;
  Line* before = t;
  t = t->next;
  while (t) {
    if (codefence(t)) {
      *end = t;
      return 1;
    }
    before = t;
    t = t->next;
  }
  *end = before;
  return 1;
}

static inline int iscode(Line* t) {
  return (t->white_space >= 4);
}

static inline int ishr(Line* t, mkd_flag_t* flags) {
  if (!(t->is_checked))
    checkline(t, flags);

  if (t->count > 2)
    return t->kind == chk_hr || t->kind == chk_dash || t->kind == chk_equal;
  return 0;
}

static int ishdr(Line* t, int* htyp) {
  /* ANY leading `#`'s make this into an ETX header
   */
  if ((t->text.size > t->dle + 1) && (t->text.text[t->dle] == '#')) {
    // check if the first character after '#'s is space
    char* text = t->text.text + t->dle;
    char* end = t->text.text + t->text.size;
    while (text != end) {
      if (*text != '#') {
        if (*text != ' ') {
          return 0;
        } else {
          break;
        }
      }
      text++;
    }
    if (text == end) {
      return 0;
    }
    *htyp = ETX;
    return 1;
  }

  return 0;
}

static inline int end_of_block(Line* t, mkd_flag_t* flags) {
  int dummy;

  if (!t)
    return 0;

  return ((t->text.size <= t->dle) || ishr(t, flags) || ishdr(t, &dummy));
}

static int list_level(int white_space) {
  int level, extra;
  level = white_space / 4;
  extra = white_space % 4;
  if (extra >= 2) {
    level++;
  }
  return level;
}

static int islist(Line* t, int* clip, mkd_flag_t* flags, int* list_type,
                  int* ol_index, int* list_extra_level) {
  int i, j;
  char* q;

  if (end_of_block(t, flags))
    return 0;

  //  if (isdefinition(t, clip, list_type, flags))
  //    return ParagraphType::DL;

  if (strchr("*-+", t->text.text[t->dle]) &&
      isspace(t->text.text[t->dle + 1])) {
    i = nextnonblank(t, t->dle + 1);
    *clip = i;
    *list_type = UL;
    *list_extra_level = list_level(t->white_space);
    return UL;
  }

  if ((j = nextblank(t, t->dle)) > t->dle + 1) {
    if (t->text.text[j - 1] == '.' && isdigit(t->text.text[j - 2])) {
      if (!(DISCOUNT_IS_FLAG_SET(flags, MKD_NOALPHALIST) ||
            DISCOUNT_IS_FLAG_SET(flags, MKD_STRICT)) &&
          (j == t->dle + 2) && isalpha(t->text.text[t->dle])) {
        j = nextnonblank(t, j);
        *clip = (j > 4) ? 4 : j;
        *list_type = AL;
        *list_extra_level = list_level(t->white_space);
        return AL;
      }

      *ol_index = (int)strtoul(t->text.text + t->dle, &q, 10);
      if ((q > t->text.text + t->dle) && (q == t->text.text + (j - 1))) {
        j = nextnonblank(t, j);
        *clip = j;
        *list_type = OL;
        *list_extra_level = list_level(t->white_space);
        return AL;
      }
    }
  }
  return 0;
}

static Line* headerblock(Line* p, int htyp, MMIOT* f) {
  Line* ret = 0;
  //  Line *p = pp->text;
  int i, j;
  int hnumber;
  switch (htyp) {
    case SETEXT:
      /* p->text is header, p->next->text is -'s or ='s
       */
      hnumber = (p->next->text.text[0] == '=') ? 1 : 2;
      f->cb->header_number(hnumber, f->cb->ud);
      f->cb->paragraph_start(HDR, p, f->cb->ud);
      ret = p->next->next;
      ___mkd_freeLine(p->next);
      p->next = 0;
      break;

    case ETX:
      /* p->text is ###header###, so we need to trim off
       * the leading and trailing `#`'s
       */
      for (i = p->dle;
           i < p->text.size - 1 && i - p->dle < 6 && p->text.text[i] == '#';
           i++)
        ;

      hnumber = i - p->dle;
      f->cb->header_number(hnumber, f->cb->ud);
      f->cb->paragraph_start(HDR, p, f->cb->ud);

      while ((i < p->text.size) && isspace(p->text.text[i]))
        ++i;

      Clip(p->text, 0, i);
      p->markdown_offset += i;
      UNCHECK(p);

      j = p->text.size;
      while (j && isspace(p->text.text[j - 1]))
        --j;

      p->text.size = j;

      ret = p->next;
      p->next = 0;
      break;
  }
  return ret;
}

static Line* fencecodeblock(Line* t, Line* end, int indent) {
  Line* r = end->next;
  end->next = 0;
  while (t != NULL) {
    if (t->dle > indent) {
      __mkd_trim_line(t, indent);
    } else {
      __mkd_trim_line(t, t->dle);
    }
    t = t->next;
  }
  return r;
}

static int centered(Line* first, Line* last) {
  if (first && last) {
    int len = last->text.size;

    if ((len > 2) && (strncmp(first->text.text, "->", 2) == 0) &&
        (strncmp(last->text.text + len - 2, "<-", 2) == 0)) {
      Clip(first->text, 0, 2);
      first->markdown_offset += 2;
      last->text.size -= 2;
      return CENTER;
    }
  }
  return 0;
}

/*
 * check if the first line of a quoted block is the special div-not-quote
 * marker %[kind:]name%
 */
#define iscsschar(c) (isalpha(c) || (c == '-') || (c == '_'))

/*
 * accumulate a blockquote.
 *
 * one sick horrible thing about blockquotes is that even though
 * it just takes ^> to start a quote, following lines, if quoted,
 * assume that the prefix is ``> ''.   This means that code needs
 * to be indented *5* spaces from the leading '>', but *4* spaces
 * from the start of the line.   This does not appear to be
 * documented in the reference implementation, but it's the
 * way the markdown sample web form at Daring Fireball works.
 */
static Line* quoteblock(Line* t, mkd_flag_t* flags) {
  Line* q;
  int qp;
  int tmp1;

  for (; t; t = q) {
    if (isquote(t)) {
      /* clip leading spaces */
      for (qp = 0; t->text.text[qp] != '>'; qp++)
        /* assert: the first nonblank character on this line
         * will be a >
         */
        ;
      /* clip '>' */
      qp++;
      /* clip next space, if any */
      if (t->text.text[qp] == ' ')
        qp++;
      __mkd_trim_line(t, qp);
      checkline(t, flags);
    }

    q = t->next;
    if (blankline(q) || islist(q, &tmp1, flags, &tmp1, &tmp1, &tmp1)) {
      t->next = 0;
      return q;
    }
  }

  return t;
}

typedef int (*linefn)(Line*);

/*
 * pull in a list block.  A list block starts with a list marker and
 * runs until the next list marker, the next non-indented paragraph,
 * or EOF.   You do not have to indent nonblank lines after the list
 * marker, but multiple paragraphs need to start with a 4-space indent.
 */
static Line* listitem(Line* p, int indent, mkd_flag_t* flags, linefn check,
                      MMIOT* f) {
  Line *t, *q;
  int clip = indent;
  int z;

  for (t = p; t; t = q) {
    UNCHECK(t);
    __mkd_trim_line(t, clip);

    if (t == p) {
      int checked = -1;
      const char* marker = t->text.text + t->dle;
      int remaining = t->text.size - t->dle;
      if (remaining >= 3 && marker[0] == '[' && marker[2] == ']' &&
          (remaining == 3 || isspace((unsigned char)marker[3])) &&
          (marker[1] == ' ' || marker[1] == 'x' || marker[1] == 'X')) {
        checked = marker[1] != ' ';
        __mkd_trim_line(t, t->dle + 3 + (remaining > 3));
      }
      f->cb->list_check(checked, f->cb->ud);
    }

    if ((q = skipempty(t->next)) == 0) {
      ___mkd_freeLineRange(t, q);
      return 0;
    }

    /* after a blank line, the next block needs to start with a line
     * that's indented 4(? -- reference implementation allows a 1
     * character indent, but that has unfortunate side effects here)
     * spaces, but after that the line doesn't need any indentation
     */
    if (q != t->next) {
      if (q->white_space < indent) {
        q = t->next;
        t->next = 0;
        return q;
      }
      /* indent at least 2, and at most as
       * as far as the initial line was indented. */
      indent = clip ? clip : 2;
    }

    if ((q->white_space < indent) &&
        (ishr(q, flags) || codefence(q) || islist(q, &z, flags, &z, &z, &z) ||
         (check && (*check)(q)))) {
      q = t->next;
      t->next = 0;
      return q;
    }

    clip = (q->dle > indent) ? indent : q->dle;
  }
  return t;
}

static Line* enumerated_block(Line* top, int clip, MMIOT* f, int list_class,
                              int ol_index, int current_extra_level) {
  Line* p;
  Line *q = top, *text;
  int z, extra_list_level;
  bool tight = true;

  while ((text = q)) {
    f->cb->paragraph_start(LISTITEM, text, f->cb->ud);
    p = text;
    text = listitem(p, clip, &(f->flags), 0, f);

    const bool item_has_separated_blocks = compile(p, f);
    if (item_has_separated_blocks) {
      tight = false;
    }
    f->cb->paragraph_end(f->cb->ud);

    if ((q = skipempty(text)) == 0 ||
        islist(q, &clip, &(f->flags), &z, &ol_index, &extra_list_level) !=
            list_class ||
        extra_list_level < current_extra_level) {
      break;
    }

    if (q != text) {
      tight = false;
      Line anchor;

      anchor.next = text;
      ___mkd_freeLineRange(&anchor, q);
    }
  }
  f->cb->list_tight(tight, f->cb->ud);
  return text;
}

static int tgood(char c) {
  switch (c) {
    case '\'':
    case '"':
      return c;
    case '(':
      return ')';
  }
  return 0;
}

/*
 * eat lines for a markdown extra footnote
 */
static Line* extrablock(Line* p) {
  Line* np;

  while (p && p->next) {
    np = p->next;

    if (np->dle < 4 && np->dle < np->text.size) {
      p->next = 0;
      return np;
    }
    __mkd_trim_line(np, 4);
    p = np;
  }
  return 0;
}

// TODO(zhouchaoying): footnote text offset needs impl
/*
 * add a new (image or link) footnote to the footnote table
 */
static Line* addfootnote(Line* p, MMIOT* f) {
  int j, i;
  int c;
  Line* np = p->next;

  Footnote* foot = &Expand(f->footnotes->note);

  foot->tag = {};
  foot->link = {};
  foot->title = {};
  foot->fn_flags = foot->height = foot->width = 0;

  /* keep the footnote label */
  for (j = i = p->dle + 1; p->text.text[j] != ']'; j++)
    Expand(foot->tag) = p->text.text[j];
  Expand(foot->tag) = 0;
  --foot->tag.size;

  /* consume the closing ]: */
  j = nextnonblank(p, j + 2);

  if (DISCOUNT_IS_FLAG_SET(&(f->flags), MKD_EXTRA_FOOTNOTE) &&
      !DISCOUNT_IS_FLAG_SET(&(f->flags), MKD_STRICT) &&
      (foot->tag.text[0] == '^')) {
    /* markdown extra footnote: All indented lines past this point;
     * the first line includes the footnote reference, so we need to
     * snip that out as we go.
     */
    foot->fn_flags |= DISCOUNT_EXTRA_FOOTNOTE;
    __mkd_trim_line(p, j);

    np = extrablock(p);

    compile(p, f);

    return np;
  }

  while ((j < p->text.size) && !isspace(p->text.text[j]))
    Expand(foot->link) = p->text.text[j++];
  Expand(foot->link) = 0;
  --foot->link.size;
  j = nextnonblank(p, j);

  if (p->text.text[j] == '=') {
    sscanf(p->text.text + j, "=%dx%d", &foot->width, &foot->height);
    j = nextblank(p, j);
    j = nextnonblank(p, j);
  }

  if ((j >= p->text.size) && np && np->dle && tgood(np->text.text[np->dle])) {
    ___mkd_freeLine(p);
    p = np;
    np = p->next;
    j = p->dle;
  }

  if ((c = tgood(p->text.text[j]))) {
    /* Try to take the rest of the line as a comment; read to
     * EOL, then shrink the string back to before the final
     * quote.
     */
    ++j; /* skip leading quote */

    while (j < p->text.size)
      Expand(foot->title) = p->text.text[j++];

    while (foot->title.size && foot->title.text[foot->title.size - 1] != c)
      --foot->title.size;
    if (foot->title.size) /* skip trailing quote */
      --foot->title.size;
    Expand(foot->title) = 0;
    --foot->title.size;
  }

  ___mkd_freeLine(p);
  return np;
}

static Line* consume(Line* ptr, int* eaten) {
  Line* next;
  int blanks = 0;

  for (; ptr && blankline(ptr); ptr = next, blanks++) {
    next = ptr->next;
    ___mkd_freeLine(ptr);
  }
  if (ptr)
    *eaten = blanks;
  return ptr;
}

using Cache = Anchor<Line>;

static void uncache(Cache* cache, /*ParagraphRoot *d,*/ MMIOT* f) {
  //  Paragraph *p;

  if (cache->text) {
    cache->end->next = 0;
    //    p = Pp(d, 0, ParagraphType::SOURCE);
    f->cb->paragraph_start(SOURCE, cache->text, f->cb->ud);
    compile(cache->text, f);
    f->cb->paragraph_end(f->cb->ud);
    cache->text = cache->end = 0;
  }
}

/*
 * top-level compilation; break the document into
 * style, html, and source blocks with footnote links
 * weeded out.
 */
static void compile_document(Line* ptr, MMIOT* f) {
  //  ParagraphRoot d = {0, 0};
  Cache source = {0, 0};
  //  Paragraph *p = 0;

  while (ptr) {
    checkline(ptr, &(f->flags));
    if (isfootnote(ptr)) {
      /* footnotes, like cats, sleep anywhere; pull them
       * out of the input stream and file them away for
       * later processing
       */
      // Leave any following blank lines for the enclosing block or list.
      ptr = addfootnote(ptr, f);
    } else {
      /* source; cache it up to wait for eof or the
       * next html/style block
       */
      Attach(source, ptr);
      ptr = ptr->next;
    }
  }
  /* if there's any cached source at EOF, compile
   * it now.
   */
  uncache(&source, f);
}

static int first_nonblank_before(Line* j, int dle) {
  return (j->dle < dle) ? j->dle : dle;
}

static int actually_a_table(MMIOT* f, Line* pp, Line** end) {
  Line *r, *te = NULL;
  int j;
  int c;

  /* tables need to be turned on */
  if (DISCOUNT_IS_FLAG_SET(&(f->flags), MKD_NOTABLES) ||
      DISCOUNT_IS_FLAG_SET(&(f->flags), MKD_STRICT))
    return 0;

  /* tables need three lines */
  if (!(pp && pp->next && pp->next->next)) {
    return 0;
  }

  /* all lines must contain |'s */
  for (r = pp; r; r = r->next)
    if (!(r->has_pipechar)) {
      te = r;
      break;
    }

  /* if the header has a leading |, all lines must have leading |'s */
  if (pp->text.text[pp->dle] == '|') {
    for (r = pp; r != te; r = r->next)
      if (r->text.text[first_nonblank_before(r, pp->dle)] != '|') {
        te = r;
        break;
      }
  }

  /* second line must be only whitespace, -, |, or : */
  r = pp->next;

  for (j = r->dle; j < r->text.size; ++j) {
    c = r->text.text[j];

    if (!(isspace(c) || (c == '-') || (c == ':') || (c == '|'))) {
      return 0;
    }
  }

  if (te != NULL && (te == pp || te == pp->next || te == pp->next->next)) {
    return 0;
  }

  for (r = pp; r; r = r->next) {
    if (r->next == te) {
      *end = r;
    }
  }

  return 1;
}

static int endoftextblock(Line* t, mkd_flag_t* flags) {
  int z;

  if (end_of_block(t, flags) || isquote(t))
    return 1;

  /* HORRIBLE STANDARDS KLUDGES:
   * 1. non-toplevel paragraphs absorb adjacent code blocks
   * 2. Toplevel paragraphs eat absorb adjacent list items,
   *    but sublevel blocks behave properly.
   * (What this means is that we only need to check for code
   *  blocks at toplevel, and only check for list items at
   *  nested levels.)
   */
  Line* end;
  return (iscode(t) || isfencecode(t, &end, &z) || ishr(t, flags) ||
          islist(t, &z, flags, &z, &z, &z) || isquote(t) || ishdr(t, &z));
}

static void emit_text(Line* first, const Line* last, MMIOT* f) {
  const int end_offset = last->markdown_offset + last->text.size;
  f->cb->paragraph_text(first, end_offset, f->cb->ud);
  ___mkd_freeLines(first);
}

static Line* textblock(Line* first, MMIOT* f) {
  Line* last = first;
  while (last->next && !endoftextblock(last->next, &f->flags)) {
    last = last->next;
  }
  centered(first, last);
  Line* next = last->next;
  last->next = nullptr;

  // Split off each part before handing its lines to emit_text.
  Line* before = nullptr;
  for (Line* table = first; table; table = table->next) {
    Line* end = nullptr;
    if (!actually_a_table(f, table, &end)) {
      before = table;
      continue;
    }
    if (before) {
      before->next = nullptr;
      f->cb->paragraph_start(MARKUP, first, f->cb->ud);
      emit_text(first, before, f);
      f->cb->paragraph_end(f->cb->ud);
    }
    Line* after = end->next;
    end->next = nullptr;
    f->cb->paragraph_start(TABLE, table, f->cb->ud);
    emit_text(table, end, f);
    if (after) {
      f->cb->paragraph_end(f->cb->ud);
      f->cb->paragraph_start(MARKUP, after, f->cb->ud);
      emit_text(after, last, f);
    }
    return next;
  }
  f->cb->paragraph_start(MARKUP, first, f->cb->ud);
  emit_text(first, last, f);
  return next;
}

/*
 * break a collection of markdown input into
 * blocks of lists, code, html, and text to
 * be marked up.
 */
static bool compile(Line* ptr, MMIOT* f) {
  Line* p = 0;
  Line* r;
  int blanks;
  bool separated = false;
  int hdr_type, list_type, list_class, indent, ol_index, extra_list_level,
      code_indent;

  ptr = consume(ptr, &blanks);
  while (ptr) {
    Line* end = NULL;
    if (isfencecode(ptr, &end, &code_indent)) {
      f->cb->paragraph_start(CODE, ptr, f->cb->ud);
      p = ptr;
      ptr = fencecodeblock(p, end, code_indent);
      emit_text(p, end, f);
    } else if (ishr(ptr, &(f->flags))) {
      f->cb->paragraph_start(HR, ptr, f->cb->ud);
      p = 0;
      r = ptr;
      ptr = ptr->next;
      ___mkd_freeLine(r);
    } else if ((list_class = islist(ptr, &indent, &(f->flags), &list_type,
                                    &ol_index, &extra_list_level))) {
      if (list_class == DL) {
      } else {
        if (list_type == OL) {
          f->cb->list_index(ol_index, f->cb->ud);
        }
        f->cb->list_extra_level(extra_list_level, f->cb->ud);
        f->cb->paragraph_start(list_type, ptr, f->cb->ud);
        p = ptr;
        ptr = enumerated_block(p, indent, f, list_class, ol_index,
                               extra_list_level);
      }
    } else if (isquote(ptr)) {
      f->cb->paragraph_start(QUOTE, ptr, f->cb->ud);
      p = ptr;
      ptr = quoteblock(p, &(f->flags));
      compile(p, f);
      p = 0;
    } else if (ishdr(ptr, &hdr_type)) {
      p = ptr;
      ptr = headerblock(p, hdr_type, f);
      emit_text(p, p, f);
    } else {
      ptr = textblock(ptr, f);
    }

    ptr = consume(ptr, &blanks);
    if (ptr && blanks > 0) {
      separated = true;
    }
    f->cb->paragraph_end(f->cb->ud);
  }
  return separated;
}

/*
 * the guts of the markdown() function, ripped out so I can do
 * debugging.
 */

/*
 * prepare and compile `text`, returning a Paragraph tree.
 */
int mkd_compile(Document* doc, mkd_flag_t* flags) {
  if (!doc)
    return 0;

  doc->compiled = 1;
  memset(doc->ctx, 0, sizeof(MMIOT));
  doc->ctx->ref_prefix = doc->ref_prefix;
  doc->ctx->cb = &(doc->cb);
  if (flags)
    DISCOUNT_COPY_FLAGS(doc->ctx->flags, *flags);
  else
    mkd_init_flags(&doc->ctx->flags);
  doc->ctx->in = {};
  doc->ctx->footnotes =
      static_cast<footnote_list*>(malloc(sizeof(footnote_list)));
  doc->ctx->footnotes->reference = 0;
  doc->ctx->footnotes->note = {};

  mkd_initialize();

  /*doc->code = */ compile_document(doc->content.text, doc->ctx);
  qsort(doc->ctx->footnotes->note.text, doc->ctx->footnotes->note.size,
        sizeof doc->ctx->footnotes->note.text[0], (stfu)__mkd_footsort);
  memset(&doc->content, 0, sizeof doc->content);
  return 1;
}

/* build a Document from any old input.
 */
typedef int (*getc_func)(void*);

Document* populate(getc_func getc, void* ctx, mkd_flag_t* flags) {
  Cstring line;
  Document* a = __mkd_new_Document();
  int c;
  int pandoc = 0;

  if (flags && (DISCOUNT_IS_FLAG_SET(flags, MKD_NOHEADER) ||
                DISCOUNT_IS_FLAG_SET(flags, MKD_STRICT)))
    pandoc = EOF;

  if (!a)
    return 0;

  if (flags && (DISCOUNT_IS_FLAG_SET(flags, MKD_TABSTOP) ||
                DISCOUNT_IS_FLAG_SET(flags, MKD_STRICT)))
    a->tabstop = 4;
  else
    a->tabstop = DISCOUNT_TABSTOP;

  line = {};
  int line_offset = 0;
  while ((c = (*getc)(ctx)) != EOF) {
    if (c == '\n') {
      if (pandoc != EOF && pandoc < 3) {
        if (line.size && (line.text[0] == '%'))
          pandoc++;
        else
          pandoc = EOF;
      }
      __mkd_enqueue(a, &line, line_offset);
      line_offset += line.size + 1;
      line.size = 0;
    } else if ((c & 0x80) || isprint(c) || isspace(c)) {
      Expand(line) = c;
    }
  }

  if (line.size)
    __mkd_enqueue(a, &line, line_offset);

  Delete(line);

  if (pandoc == 3) {
    /* the first three lines started with %, so we have a header.
     * clip the first three lines out of content and hang them
     * off header.
     */
    Line* headers = a->content.text;

    a->title = headers;
    __mkd_trim_line(a->title, 1);
    a->author = headers->next;
    __mkd_trim_line(a->author, 1);
    a->date = headers->next->next;
    __mkd_trim_line(a->date, 1);

    a->content.text = headers->next->next->next;
  }

  return a;
}

Document* mkd_string(const char* buf, int len, mkd_flag_t* flags) {
  struct string_stream about;

  about.data = buf;
  about.size = len;

  return populate((getc_func)__mkd_io_strget, &about, flags);
}

/* add a line to the markdown input chain, expanding tabs and
 * noting the presence of special characters as we go.
 */
void __mkd_enqueue(Document* a, Cstring* line, int line_offset) {
  Line* p = (Line*)calloc(sizeof *p, 1);
  unsigned char c;
  int size = line->size;
  unsigned char* str = (unsigned char*)line->text;

  p->text = {};
  Attach(a->content, p);

  while (size--) {
    c = *str++;
    if (c < ' ')
      c = ' ';  // replace control chars to space
    if (c == '|')
      p->has_pipechar = 1;
    Expand(p->text) = c;
  }
  Expand(p->text) = 0;
  --p->text.size;
  p->dle = mkd_firstnonblank(p);
  p->white_space = line_whitespace_indent(p);
  p->markdown_offset = line_offset;
}

/* return a single character out of a buffer
 */
int __mkd_io_strget(struct string_stream* in) {
  if (!in->size)
    return EOF;

  --(in->size);

  return *(in->data)++;
}

/* create a new blank Document
 */
Document* __mkd_new_Document(void) {
  Document* ret = (Document*)calloc(sizeof(Document), 1);

  if (ret) {
    ret->ctx = (MMIOT*)calloc(sizeof(MMIOT), 1);
    if (ret->ctx) {
      ret->magic = DISCOUNT_VALID_DOCUMENT;
      return ret;
    }
    free(ret);
  }
  return 0;
}

}  // namespace serval::markdown::discount
