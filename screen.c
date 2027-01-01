#include "screen.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Bits that do not change how a cell is drawn.
#define CELL_STYLELESS (CELL_CHAR | CELL_PROTECTED | CELL_WIDE)

// Allocation failure leaves no usable screen, so stop as libvterm would.
static void *allocate(size_t count, size_t size) {
  void *p = calloc(count, size);
  if (!p)
    abort();
  return p;
}

static void damage(Screen *s, int from, int to) {
  if (from < s->top)
    s->top = from;
  if (to > s->bottom)
    s->bottom = to;
}

static Cell **buffer(int rows, int cols) {
  Cell **lines = allocate(rows, sizeof *lines);
  for (int r = 0; r < rows; r++)
    lines[r] = allocate(cols, sizeof **lines);
  return lines;
}

static void release(Cell **lines, int rows) {
  if (!lines)
    return;
  for (int r = 0; r < rows; r++)
    free(lines[r]);
  free(lines);
}

// Editing can separate the halves of a wide character. Either half alone must
// be drawn as a blank, or the rest of the row shifts sideways.
static uint32_t shown(const Cell *line, int c, int cols) {
  uint32_t u = line[c].glyph & CELL_CHAR;
  if (u == CELL_TAIL)
    return c && (line[c - 1].glyph & CELL_WIDE) ? CELL_TAIL : 0;
  if ((line[c].glyph & CELL_WIDE) &&
      (c + 1 >= cols || (line[c + 1].glyph & CELL_CHAR) != CELL_TAIL))
    return 0;
  return u;
}

// History is stored compactly: UTF-8 text, with markers before style changes,
// wide characters and combining marks. The markers never occur in UTF-8.
enum { MARK_STYLE = 0xff, MARK_WIDE = 0xfe, MARK_COMBINE = 0xfd };
struct HistoryLine {
  int len;
  unsigned char data[];
};
static int history_limit = 2000;

void screen_set_history(int lines) {
  history_limit = lines < 0 ? 0 : lines > 100000 ? 100000 : lines;
}
int screen_history(void) { return history_limit; }

static struct HistoryLine **slot(const Screen *s, int index) {
  return &s->history[(s->first + index) % s->size];
}

static void forget(Screen *s) {
  for (int i = 0; i < s->count; i++)
    free(*slot(s, i));
  free(s->history);
  s->history = NULL;
  s->size = s->first = s->count = s->view = 0;
}

// The configured limit can change while a pane is alive. Keep the newest lines.
static void fit_history(Screen *s) {
  if (s->size == history_limit || (s->count < s->size && s->size < history_limit))
    return;
  int keep = s->count < history_limit ? s->count : history_limit;
  // Grow on demand instead of reserving every pointer on the first scroll.
  int capacity = s->size ? 2 * s->size : 32;
  if (capacity > history_limit) capacity = history_limit;
  struct HistoryLine **next = capacity ? allocate(capacity, sizeof *next) : NULL;
  for (int i = 0; i < s->count; i++)
    if (i < s->count - keep)
      free(*slot(s, i));
    else
      next[i - (s->count - keep)] = *slot(s, i);
  free(s->history);
  s->history = next;
  s->size = capacity;
  s->first = 0;
  s->count = keep;
  if (s->view > keep)
    s->view = keep;
}

void screen_history_add(Screen *s, const unsigned char *data, int len) {
  fit_history(s);
  if (!s->size)
    return;
  struct HistoryLine *line = NULL;
  if (s->count == s->size) {
    line = *slot(s, 0);
    s->first = (s->first + 1) % s->size;
    s->count--;
  }
  // A full history reuses the oldest allocation.
  line = realloc(line, sizeof *line + len);
  if (!line)
    abort();
  line->len = len;
  memcpy(line->data, data, len);
  *slot(s, s->count++) = line;
  // A scrolled view stays on the same text while output continues.
  if (s->view && s->view < s->count)
    s->view++;
}

const unsigned char *screen_history_get(const Screen *s, int index, int *len) {
  struct HistoryLine *line = *slot(s, index);
  *len = line->len;
  return line->data;
}

static unsigned char *encode_char(unsigned char *p, uint32_t u) {
  if (u < 128) {
    *p++ = u;
    return p;
  }
  int k = u < 2048 ? 1 : u < 65536 ? 2 : 3;
  *p++ = (k == 1 ? 192 : k == 2 ? 224 : 240) | (u >> (6 * k));
  while (k) {
    --k;
    *p++ = 128 | ((u >> (6 * k)) & 63);
  }
  return p;
}

static const unsigned char *decode_char(const unsigned char *p, uint32_t *u) {
  int k = *p < 128 ? 0 : *p < 224 ? 1 : *p < 240 ? 2 : 3;
  *u = *p++ & (k ? 63 >> k : 127);
  while (k--)
    *u = *u << 6 | (*p++ & 63);
  return p;
}

static void remember(Screen *s, const Cell *line, int cols) {
  const int full = cols;
  if (!history_limit) {
    fit_history(s);
    return;
  }
  static unsigned char *buf;
  static int room;
  // At most 13 bytes of style, one width marker, and three characters.
  if (cols * 28 > room) {
    free(buf);
    room = cols * 28;
    buf = allocate(room, 1);
  }
  // Skip the blank end of the row in blocks, which short lines mostly are.
  static const Cell blank[8];
  while (cols >= 8 && !memcmp(line + cols - 8, blank, sizeof blank))
    cols -= 8;
  while (cols && !(line[cols - 1].glyph & ~CELL_PROTECTED) &&
         !line[cols - 1].fg && !line[cols - 1].bg)
    cols--;
  unsigned char *p = buf;
  Cell pen = {0};
  for (int c = 0; c < cols; c++) {
    const Cell *x = &line[c];
    // Most text is unstyled ASCII in the same colors as its neighbor.
    if (x->glyph < 128 && !pen.glyph && x->fg == pen.fg && x->bg == pen.bg &&
        !x->mark[0]) {
      *p++ = x->glyph;
      continue;
    }
    uint32_t u = shown(line, c, full), style = x->glyph & ~CELL_STYLELESS;
    if (u == CELL_TAIL)
      continue;
    if (style != pen.glyph || x->fg != pen.fg || x->bg != pen.bg) {
      pen = (Cell){.glyph = style, .fg = x->fg, .bg = x->bg};
      *p++ = MARK_STYLE;
      memcpy(p, &style, 4);
      memcpy(p + 4, &x->fg, 4);
      memcpy(p + 8, &x->bg, 4);
      p += 12;
    }
    if (u && (x->glyph & CELL_WIDE))
      *p++ = MARK_WIDE;
    p = encode_char(p, u);
    for (int i = 0; i < 2 && x->mark[i]; i++) {
      *p++ = MARK_COMBINE;
      p = encode_char(p, x->mark[i]);
    }
  }
  screen_history_add(s, buf, p - buf);
}

// Decodes a stored line to the current width. Longer lines are cut off.
static void recall(const Screen *s, const struct HistoryLine *line, Cell *out) {
  memset(out, 0, s->cols * sizeof *out);
  const unsigned char *p = line->data, *end = p + line->len;
  Cell pen = {0};
  int c = -1, next = 0, wide = 0;
  while (p < end) {
    if (*p == MARK_STYLE) {
      memcpy(&pen.glyph, p + 1, 4);
      memcpy(&pen.fg, p + 5, 4);
      memcpy(&pen.bg, p + 9, 4);
      p += 13;
    } else if (*p == MARK_WIDE) {
      wide = 1;
      p++;
    } else if (*p == MARK_COMBINE) {
      uint32_t mark;
      p = decode_char(p + 1, &mark);
      if (c >= 0 && c < s->cols)
        out[c].mark[out[c].mark[0] != 0] = mark;
    } else {
      uint32_t u;
      p = decode_char(p, &u);
      c = next;
      next += 1 + wide;
      if (c < s->cols) {
        out[c] = pen;
        out[c].glyph |= u | (wide && c + 1 < s->cols ? CELL_WIDE : 0);
        if (wide && c + 1 < s->cols) {
          out[c + 1] = pen;
          out[c + 1].glyph |= CELL_TAIL;
        }
      }
      wide = 0;
    }
  }
}

const Cell *screen_line(Screen *s, int row) {
  if (row >= s->view)
    return s->lines[row - s->view];
  if (s->width != s->cols) {
    free(s->decoded);
    s->decoded = allocate(s->cols, sizeof *s->decoded);
    s->width = s->cols;
  }
  recall(s, *slot(s, s->count - s->view + row), s->decoded);
  return s->decoded;
}

static void fill(Screen *s, Cell *line, int from, int to, int selective) {
  Cell blank = {.fg = s->pen.fg, .bg = s->pen.bg};
  for (int c = from; c < to; c++)
    if (!selective || !(line[c].glyph & CELL_PROTECTED))
      line[c] = blank;
}

// libvterm can pass rectangles outside the screen, for example with side
// margins left over from before a resize. Returns zero when nothing remains.
static int clamp(const Screen *s, VTermRect *r) {
  if (r->start_row < 0)
    r->start_row = 0;
  if (r->start_col < 0)
    r->start_col = 0;
  if (r->end_row > s->rows)
    r->end_row = s->rows;
  if (r->end_col > s->cols)
    r->end_col = s->cols;
  return r->start_row < r->end_row && r->start_col < r->end_col;
}

static int erase(VTermRect r, int selective, void *user) {
  Screen *s = user;
  if (!clamp(s, &r))
    return 1;
  for (int row = r.start_row; row < r.end_row; row++)
    fill(s, s->lines[row], r.start_col, r.end_col, selective);
  damage(s, r.start_row, r.end_row);
  return 1;
}

static int putglyph(VTermGlyphInfo *info, VTermPos pos, void *user) {
  Screen *s = user;
  if (pos.row >= s->rows || pos.col >= s->cols)
    return 1;
  Cell *line = s->lines[pos.row];
  Cell x = s->pen;
  x.glyph |= info->chars[0] & CELL_CHAR;
  if (info->protected_cell)
    x.glyph |= CELL_PROTECTED;
  for (int i = 0; i < 2 && info->chars[0] && info->chars[i + 1]; i++)
    x.mark[i] = info->chars[i + 1];
  // Overwriting half of a wide character blanks the other half.
  if (pos.col && (line[pos.col].glyph & CELL_CHAR) == CELL_TAIL &&
      (line[pos.col - 1].glyph & CELL_WIDE))
    line[pos.col - 1].glyph &= ~(CELL_CHAR | CELL_WIDE);
  if (info->width == 2)
    x.glyph |= CELL_WIDE;
  line[pos.col] = x;
  int next = pos.col + 1;
  if (info->width == 2 && next < s->cols) {
    line[next] = s->pen;
    line[next++].glyph |= CELL_TAIL;
  }
  if (next < s->cols && (line[next].glyph & CELL_CHAR) == CELL_TAIL)
    line[next].glyph &= ~CELL_CHAR;
  damage(s, pos.row, pos.row + 1);
  return 1;
}

static int moverect(VTermRect dest, VTermRect src, void *user) {
  Screen *s = user;
  int rows = src.end_row - src.start_row;
  size_t bytes = (src.end_col - src.start_col) * sizeof(Cell);
  int down = dest.start_row > src.start_row;
  for (int i = 0; i < rows; i++) {
    int k = down ? rows - 1 - i : i;
    memmove(s->lines[dest.start_row + k] + dest.start_col,
            s->lines[src.start_row + k] + src.start_col, bytes);
  }
  damage(s, dest.start_row, dest.end_row);
  return 1;
}

static void reverse_rows(Cell **lines, int from, int to) {
  for (to--; from < to; from++, to--) {
    Cell *swap = lines[from];
    lines[from] = lines[to];
    lines[to] = swap;
  }
}

static int scrollrect(VTermRect r, int downward, int rightward, void *user) {
  Screen *s = user;
  if (!clamp(s, &r))
    return 1;
  int height = r.end_row - r.start_row;
  // Text scrolled off the top of the primary screen goes into history.
  if (!s->alternate && !rightward && !r.start_row && !r.start_col &&
      r.end_col == s->cols)
    for (int row = 0; row < downward && row < height; row++)
      remember(s, s->lines[row], s->cols);
  if (rightward || r.start_col || r.end_col != s->cols ||
      abs(downward) >= height) {
    vterm_scroll_rect(r, downward, rightward, moverect, erase, s);
    return 1;
  }
  // Rotate by three reversals. Positive counts move the text up.
  int shift = downward > 0 ? downward : height + downward;
  reverse_rows(s->lines, r.start_row, r.start_row + shift);
  reverse_rows(s->lines, r.start_row + shift, r.end_row);
  reverse_rows(s->lines, r.start_row, r.end_row);
  int from = downward > 0 ? r.end_row - downward : r.start_row;
  for (int row = from; row < from + abs(downward); row++)
    fill(s, s->lines[row], 0, s->cols, 0);
  damage(s, r.start_row, r.end_row);
  return 1;
}

static int movecursor(VTermPos pos, VTermPos old, int visible, void *user) {
  return 1;
}

static uint32_t color(Screen *s, VTermColor c, int background) {
  if (background ? VTERM_COLOR_IS_DEFAULT_BG(&c)
                 : VTERM_COLOR_IS_DEFAULT_FG(&c))
    return 0;
  vterm_state_convert_color_to_rgb(vterm_obtain_state(s->vt), &c);
  return 0x01000000u | c.rgb.red << 16 | c.rgb.green << 8 | c.rgb.blue;
}

static int setpenattr(VTermAttr attr, VTermValue *v, void *user) {
  Screen *s = user;
  uint32_t bit = 0;
  switch (attr) {
  case VTERM_ATTR_BOLD:
    bit = CELL_BOLD;
    break;
  case VTERM_ATTR_ITALIC:
    bit = CELL_ITALIC;
    break;
  case VTERM_ATTR_UNDERLINE:
    bit = CELL_UNDERLINE;
    break;
  case VTERM_ATTR_REVERSE:
    bit = CELL_REVERSE;
    break;
  case VTERM_ATTR_STRIKE:
    bit = CELL_STRIKE;
    break;
  case VTERM_ATTR_BLINK:
    bit = CELL_BLINK;
    break;
  case VTERM_ATTR_FOREGROUND:
    s->pen.fg = color(s, v->color, 0);
    return 1;
  case VTERM_ATTR_BACKGROUND:
    s->pen.bg = color(s, v->color, 1);
    return 1;
  default:
    return 1;
  }
  // Underline carries a style number. The rest are booleans.
  if (attr == VTERM_ATTR_UNDERLINE ? v->number : v->boolean)
    s->pen.glyph |= bit;
  else
    s->pen.glyph &= ~bit;
  return 1;
}

static int settermprop(VTermProp prop, VTermValue *v, void *user) {
  Screen *s = user;
  if (prop == VTERM_PROP_CURSORVISIBLE)
    s->cursor = v->boolean;
  else if (prop == VTERM_PROP_CURSORSHAPE)
    s->shape = v->number;
  else if (prop == VTERM_PROP_REVERSE) {
    s->reverse = v->boolean;
    damage(s, 0, s->rows);
  } else if (prop == VTERM_PROP_ALTSCREEN && v->boolean != s->alternate) {
    s->alternate = v->boolean;
    if (v->boolean) {
      s->other = buffer(s->rows, s->cols);
      s->primary = s->lines;
      s->lines = s->other;
    } else {
      s->lines = s->primary;
      release(s->other, s->rows);
      s->other = s->primary = NULL;
    }
    damage(s, 0, s->rows);
  }
  return 1;
}

static int bell(void *user) {
  ((Screen *)user)->bells = 1;
  return 1;
}

static int blank_line(const Cell *line, int cols) {
  for (int c = 0; c < cols; c++)
    if (line[c].glyph & CELL_CHAR)
      return 0;
  return 1;
}

// libvterm restores a saved cursor without clamping it after the screen
// shrank, then indexes this array with that row. Spare entries keep it in range.
static VTermLineInfo *line_info(int rows) {
  return allocate(rows < 1024 ? 1024 : rows, sizeof(VTermLineInfo));
}

static int clear_history(void *user) {
  Screen *s = user;
  forget(s);
  damage(s, 0, s->rows);
  return 1;
}

// Resizes one buffer and returns how many rows left at the top. Text stays at
// the top unless the cursor or content would fall off the bottom.
static int reshape(Screen *keep, Cell ***lines, VTermLineInfo **info, int rows,
                   int cols, int new_rows, int new_cols, int cursor) {
  int used = rows;
  while (used > cursor + 1 && blank_line((*lines)[used - 1], cols))
    used--;
  int drop = used > new_rows ? used - new_rows : 0;
  if (cursor >= 0 && drop > cursor)
    drop = cursor;
  for (int r = 0; keep && r < drop; r++)
    remember(keep, (*lines)[r], cols);
  Cell **next = buffer(new_rows, new_cols);
  int width = cols < new_cols ? cols : new_cols;
  for (int r = 0; r < new_rows && r + drop < rows; r++)
    memcpy(next[r], (*lines)[r + drop], width * sizeof(Cell));
  release(*lines, rows);
  *lines = next;
  // libvterm's default allocator is malloc and free.
  VTermLineInfo *lineinfo = line_info(new_rows);
  for (int r = 0; r < new_rows && r + drop < rows; r++)
    lineinfo[r] = (*info)[r + drop];
  free(*info);
  *info = lineinfo;
  return drop;
}

static int resize(int rows, int cols, VTermStateFields *fields, void *user) {
  Screen *s = user;
  VTermLineInfo **info = (VTermLineInfo **)fields->lineinfos;
  int active = s->alternate ? 1 : 0;
  int drop = reshape(active ? NULL : s, &s->lines, &info[active], s->rows,
                     s->cols, rows, cols, fields->pos.row);
  if (s->alternate) {
    s->other = s->lines;
    reshape(s, &s->primary, &info[0], s->rows, s->cols, rows, cols, -1);
  } else {
    // The unused alternate line information only needs the new length.
    free(info[1]);
    info[1] = line_info(rows);
  }
  s->rows = rows;
  s->cols = cols;
  fields->pos.row -= drop;
  if (fields->pos.row >= rows)
    fields->pos.row = rows - 1;
  if (fields->pos.col >= cols)
    fields->pos.col = cols - 1;
  s->top = 0;
  s->bottom = rows;
  return 1;
}

static const VTermStateCallbacks callbacks = {.putglyph = putglyph,
                                              .movecursor = movecursor,
                                              .scrollrect = scrollrect,
                                              .moverect = moverect,
                                              .erase = erase,
                                              .setpenattr = setpenattr,
                                              .settermprop = settermprop,
                                              .bell = bell,
                                              .resize = resize,
                                              .sb_clear = clear_history};

Screen *screen_new(VTerm *vt, int rows, int cols) {
  Screen *s = allocate(1, sizeof *s);
  *s = (Screen){.vt = vt, .rows = rows, .cols = cols, .cursor = 1,
                .bottom = rows};
  s->lines = buffer(rows, cols);
  VTermState *state = vterm_obtain_state(vt);
  vterm_state_set_callbacks(state, &callbacks, s);
  vterm_state_reset(state, 1);
  return s;
}

void screen_free(Screen *s) {
  if (!s)
    return;
  release(s->lines, s->rows);
  release(s->primary, s->rows);
  forget(s);
  free(s->decoded);
  free(s);
}

void screen_resize(Screen *s, int rows, int cols) {
  // libvterm keeps a scroll region that no longer fits, and the next line feed
  // then crashes it. Reset region and margins first, as xterm does on resize.
  // The leading cancel ends any half received escape sequence.
  if (rows < s->rows || cols < s->cols) {
    VTermPos at;
    vterm_state_get_cursorpos(vterm_obtain_state(s->vt), &at);
    char reset[48];
    int n = snprintf(reset, sizeof reset, "\030\033[?69l\033[r\033[%d;%dH",
                     at.row + 1, at.col + 1);
    vterm_input_write(s->vt, reset, n);
  }
  vterm_set_size(s->vt, rows, cols);
}

static void rune(uint32_t u) {
  if (u < 128) {
    putchar_unlocked(u);
    return;
  }
  int k = u < 2048 ? 1 : u < 65536 ? 2 : 3;
  putchar_unlocked((k == 1 ? 192 : k == 2 ? 224 : 240) | (u >> (6 * k)));
  while (k) {
    --k;
    putchar_unlocked(128 | ((u >> (6 * k)) & 63));
  }
}

static void sgr(const Cell *x, int reverse) {
  uint32_t a = x->glyph;
  printf("\033[0%s%s%s%s%s%s", a & CELL_BOLD ? ";1" : "",
         a & CELL_ITALIC ? ";3" : "", a & CELL_UNDERLINE ? ";4" : "",
         !(a & CELL_REVERSE) != !reverse ? ";7" : "",
         a & CELL_STRIKE ? ";9" : "", a & CELL_BLINK ? ";5" : "");
  if (x->fg)
    printf(";38;2;%u;%u;%u", x->fg >> 16 & 255, x->fg >> 8 & 255, x->fg & 255);
  if (x->bg)
    printf(";48;2;%u;%u;%u", x->bg >> 16 & 255, x->bg >> 8 & 255, x->bg & 255);
  putchar_unlocked('m');
}

static int same_style(const Cell *a, const Cell *b) {
  return (a->glyph & ~CELL_STYLELESS) ==
             (b->glyph & ~CELL_STYLELESS) &&
         a->fg == b->fg && a->bg == b->bg;
}

void screen_emit(Screen *s, int row) {
  screen_highlight(s, row, 0, 0);
}

void screen_highlight(Screen *s, int row, int from, int until) {
  const Cell *line = screen_line(s, row);
  // A blank tail becomes one erase sequence instead of a run of spaces.
  int end = s->cols;
  const Cell *last = &line[end - 1];
  while (end && !(line[end - 1].glyph & CELL_CHAR) &&
         same_style(&line[end - 1], last))
    end--;
  int erase_tail = s->cols - end > 8 && !s->reverse &&
                   !(last->glyph & ~CELL_STYLELESS);
  if (until > end) erase_tail = 0;
  if (!erase_tail)
    end = s->cols;
  const Cell *style = NULL;
  for (int c = 0; c < end; c++) {
    const Cell *x = &line[c];
    uint32_t u = shown(line, c, s->cols);
    if (u == CELL_TAIL)
      continue;
    if (!style || c == from || c == until || !same_style(style, x)) {
      sgr(x, s->reverse ^ (c >= from && c < until));
      style = x;
    }
    rune(u ? u : ' ');
    for (int i = 0; i < 2 && x->mark[i]; i++)
      rune(x->mark[i]);
  }
  if (erase_tail) {
    sgr(last, 0);
    printf("\033[%dX", s->cols - end);
  }
}
