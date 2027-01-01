// Differential test: random terminal streams must leave screen.c with the same
// cells and cursor as libvterm's own screen layer, including across resizes.
#include "../screen.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned seed;
static int pick(int n) { return rand_r(&seed) % n; }

static size_t command(char *out, int rows, int cols) {
  static const char *text[] = {"a",  "hello world ", "x", " ",  "~",
                               "é",  "界",           "漢字", "e\xcc\x81",
                               "0123456789012345678901234567890123456789"};
  static const char *fixed[] = {
      "\r",       "\n",       "\r\n",     "\t",       "\b",      "\033M",
      "\033D",    "\033E",    "\0337",    "\0338",    "\033[?1049h",
      "\033[?1049l", "\033[?47h", "\033[?47l", "\033[?5h", "\033[?5l",
      "\033[?25l", "\033[?25h", "\033[r",  "\033[?6h", "\033[?6l",
      "\033[4h",  "\033[4l",  "\033[?7l", "\033[?7h", "\033#8",  "\033c",
      "\033[?69h", "\033[?69l", "\033[1\"q", "\033[0\"q", "\a"};
  int kind = pick(12);
  if (kind < 4)
    return sprintf(out, "%s", text[pick(10)]);
  if (kind < 6) {
    int k = pick(sizeof fixed / sizeof *fixed);
    // A full reset is rare so that the screen has time to fill.
    if (!strcmp(fixed[k], "\033c") && pick(10))
      k = 1;
    return sprintf(out, "%s", fixed[k]);
  }
  if (kind == 6)
    return sprintf(out, "\033[%d;%dH", pick(rows + 2), pick(cols + 2));
  if (kind == 7) {
    static const int sgr[] = {0, 1, 3, 4, 5, 7, 9, 22, 23, 24, 27, 31, 44, 39,
                              49, 92, 103};
    if (!pick(4))
      return sprintf(out, "\033[38;2;%d;%d;%d;48;5;%dm", pick(256), pick(256),
                     pick(256), pick(256));
    return sprintf(out, "\033[%dm", sgr[pick(17)]);
  }
  if (kind == 8) {
    char op = "JKXLMP@STABCD"[pick(13)];
    int n = op == 'J' || op == 'K' ? pick(3) : pick(6);
    return sprintf(out, "\033[%s%d%c",
                   (op == 'J' || op == 'K') && !pick(5) ? "?" : "", n, op);
  }
  if (kind == 9) {
    int top = 1 + pick(rows);
    return sprintf(out, "\033[%d;%dr", top, top + pick(rows));
  }
  if (kind == 10 && !pick(3)) {
    int left = 1 + pick(cols);
    return sprintf(out, "\033[%d;%ds", left, left + pick(cols));
  }
  return sprintf(out, "line %d\r\n", pick(1000));
}

static unsigned rgb(VTermScreen *s, VTermColor c, int background) {
  if (background ? VTERM_COLOR_IS_DEFAULT_BG(&c)
                 : VTERM_COLOR_IS_DEFAULT_FG(&c))
    return 0;
  vterm_screen_convert_color_to_rgb(s, &c);
  return 0x01000000u | c.rgb.red << 16 | c.rgb.green << 8 | c.rgb.blue;
}

static int damage(VTermRect rect, void *user) { return 1; }
static const VTermScreenCallbacks reference_callbacks = {.damage = damage};

static int compare(VTermScreen *reference, const Screen *s) {
  for (int r = 0; r < s->rows; r++)
    for (int c = 0; c < s->cols; c++) {
      VTermScreenCell x = {0};
      vterm_screen_get_cell(reference, (VTermPos){r, c}, &x);
      Cell y = s->lines[r][c];
      unsigned u = y.glyph & CELL_CHAR;
      int tail = x.chars[0] == UINT32_MAX;
      // screen.c blanks the other half of an overwritten wide character,
      // where libvterm leaves it behind.
      // The wide characters in this test all lie above U+3000.
      int repaired = !u && (tail || x.chars[0] >= 0x3000);
      int same = repaired || (tail ? u == CELL_TAIL
                                   : u == x.chars[0] &&
                                         (!u || (y.mark[0] == x.chars[1] &&
                                                 (!y.mark[0] ||
                                                  y.mark[1] == x.chars[2]))));
      int reverse = !(y.glyph & CELL_REVERSE) != !s->reverse;
      if (!tail && same)
        same = !(y.glyph & CELL_BOLD) == !x.attrs.bold &&
               !(y.glyph & CELL_ITALIC) == !x.attrs.italic &&
               !(y.glyph & CELL_UNDERLINE) == !x.attrs.underline &&
               !(y.glyph & CELL_STRIKE) == !x.attrs.strike &&
               !(y.glyph & CELL_BLINK) == !x.attrs.blink &&
               reverse == x.attrs.reverse &&
               y.fg == rgb(reference, x.fg, 0) &&
               y.bg == rgb(reference, x.bg, 1);
      if (!same) {
        fprintf(stderr,
                "cell %d,%d: char %x/%x width %d glyph %x fg %x/%x bg %x/%x\n",
                r, c, u, x.chars[0], x.width, y.glyph, y.fg,
                rgb(reference, x.fg, 0), y.bg, rgb(reference, x.bg, 1));
        return 0;
      }
    }
  return 1;
}

// Resizes with nothing reset in between and no reference screen to shield
// screen.c: scroll regions, margins and saved cursors outlive the old size.
static void survive(int runs) {
  for (int run = 0; run < runs; run++) {
    seed = run + 100001;
    int rows = 2 + pick(40), cols = 4 + pick(80);
    VTerm *vt = vterm_new(rows, cols);
    vterm_set_utf8(vt, 1);
    Screen *s = screen_new(vt, rows, cols);
    for (int step = 0; step < 600; step++) {
      if (!pick(20)) {
        rows = 2 + pick(40);
        cols = 4 + pick(80);
        screen_resize(s, rows, cols);
        continue;
      }
      char input[128];
      size_t n = command(input, rows, cols);
      vterm_input_write(vt, input, n);
      // Read through history at every scroll position, while limits change.
      if (!pick(30)) {
        screen_set_history(pick(4) * 7);
        s->view = s->count ? pick(s->count + 1) : 0;
        for (int r = 0; r < s->rows; r++)
          screen_line(s, r);
        s->view = 0;
      }
    }
    vterm_free(vt);
    screen_free(s);
  }
  screen_set_history(2000);
}

// A row must look the same once it has scrolled into history.
static int history_round_trip(int runs) {
  for (int run = 0; run < runs; run++) {
    seed = run + 200001;
    int rows = 2 + pick(8), cols = 4 + pick(40);
    VTerm *vt = vterm_new(rows, cols);
    vterm_set_utf8(vt, 1);
    Screen *s = screen_new(vt, rows, cols);
    for (int step = 0; step < 200; step++) {
      char input[128];
      size_t n = command(input, rows, cols);
      vterm_input_write(vt, input, n);
    }
    // Leave the alternate screen and any margins, then scroll one line off.
    const char *reset = "\030\033[?1049l\033[?69l\033[r\033[?6l\033[0m";
    vterm_input_write(vt, reset, strlen(reset));
    Cell *before = malloc(cols * sizeof *before);
    memcpy(before, s->lines[0], cols * sizeof *before);
    char scroll[32];
    int n = sprintf(scroll, "\033[%d;1H\n", rows);
    vterm_input_write(vt, scroll, n);
    s->view = 1;
    const Cell *after = screen_line(s, 0);
    for (int c = 0; c < cols; c++) {
      Cell x = before[c], y = after[c];
      x.glyph &= ~CELL_PROTECTED;
      y.glyph &= ~CELL_PROTECTED;
      // Half a wide character cannot be stored, and shows as blank.
      int orphan =
          (x.glyph & CELL_CHAR) == CELL_TAIL
              ? !c || !(before[c - 1].glyph & CELL_WIDE)
              : (x.glyph & CELL_WIDE) &&
                    (c + 1 >= cols ||
                     (before[c + 1].glyph & CELL_CHAR) != CELL_TAIL);
      if (!orphan && memcmp(&x, &y, sizeof x)) {
        fprintf(stderr, "history run %d cell %d: %x/%x\n", run, c, x.glyph,
                y.glyph);
        return 0;
      }
    }
    free(before);
    vterm_free(vt);
    screen_free(s);
  }
  return 1;
}

int main(int argc, char **argv) {
  int runs = argc > 1 ? atoi(argv[1]) : 3000;
  survive(runs);
  if (!history_round_trip(runs))
    return 1;
  for (int run = 0; run < runs; run++) {
    seed = run + 1;
    int rows = 2 + pick(12), cols = 4 + pick(40);
    VTerm *a = vterm_new(rows, cols), *b = vterm_new(rows, cols);
    vterm_set_utf8(a, 1);
    vterm_set_utf8(b, 1);
    VTermScreen *reference = vterm_obtain_screen(a);
    vterm_screen_set_callbacks(reference, &reference_callbacks, NULL);
    vterm_screen_enable_altscreen(reference, 1);
    vterm_screen_reset(reference, 1);
    Screen *s = screen_new(b, rows, cols);
    for (int step = 0; step < 400; step++) {
      char input[128];
      size_t n = command(input, rows, cols);
      int resized = !pick(60);
      if (resized) {
        rows = 2 + pick(12);
        cols = 4 + pick(40);
        // The reference needs the reset that screen_resize applies itself.
        const char *reset = "\030\033[?69l\033[r";
        vterm_input_write(a, reset, strlen(reset));
        vterm_input_write(b, reset, strlen(reset));
        vterm_set_size(a, rows, cols);
        screen_resize(s, rows, cols);
      } else {
        vterm_input_write(a, input, n);
        vterm_input_write(b, input, n);
      }
      vterm_screen_flush_damage(reference);
      VTermPos p, q;
      vterm_state_get_cursorpos(vterm_obtain_state(a), &p);
      vterm_state_get_cursorpos(vterm_obtain_state(b), &q);
      // After a resize the two may keep different rows, so compare from a
      // cleared screen. Saving the cursor again avoids another libvterm crash,
      // from restoring a position outside the smaller screen.
      if (resized) {
        const char *clear = "\033[?1049l\033[r\033[?69l\033[0m\033[2J\033[H\0337";
        vterm_input_write(a, clear, strlen(clear));
        vterm_input_write(b, clear, strlen(clear));
        vterm_screen_flush_damage(reference);
        continue;
      }
      if (p.row != q.row || p.col != q.col || !compare(reference, s)) {
        fprintf(stderr, "run %d step %d size %dx%d cursor %d,%d/%d,%d input ",
                run + 1, step, rows, cols, p.row, p.col, q.row, q.col);
        for (size_t i = 0; i < n; i++)
          fprintf(stderr, input[i] < 32 ? "\\%03o" : "%c",
                  (unsigned char)input[i]);
        fprintf(stderr, "\n");
        return 1;
      }
    }
    vterm_free(a);
    vterm_free(b);
    screen_free(s);
  }
  printf("Screen matches libvterm over %d random sessions\n", runs);
  return 0;
}
