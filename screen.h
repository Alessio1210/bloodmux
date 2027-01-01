// A compact screen on top of libvterm's parser. Scrolling rotates row pointers
// instead of copying cells, and the alternate buffer exists only while in use.
#ifndef BLOODMUX_SCREEN_H
#define BLOODMUX_SCREEN_H
#include <stdint.h>
#include <vterm.h>

// glyph holds the code point in the low 21 bits and the attributes above it.
// Colors are 0 for the default, or 0x01RRGGBB.
typedef struct {
  uint32_t glyph, mark[2], fg, bg;
} Cell;

#define CELL_CHAR 0x1fffffu
#define CELL_TAIL CELL_CHAR // second half of a wide character
#define CELL_BOLD (1u << 21)
#define CELL_ITALIC (1u << 22)
#define CELL_UNDERLINE (1u << 23)
#define CELL_REVERSE (1u << 24)
#define CELL_STRIKE (1u << 25)
#define CELL_BLINK (1u << 26)
#define CELL_PROTECTED (1u << 27)
#define CELL_WIDE (1u << 28)

typedef struct {
  VTerm *vt;
  int rows, cols;
  int top, bottom; // rows changed since the last paint
  int cursor, shape, alternate, reverse, bells;
  Cell **lines, **primary, **other;
  Cell pen;
  // Lines that left the top of the primary screen, oldest at first.
  struct HistoryLine **history;
  Cell *decoded;
  int size, first, count, width;
  int view; // how many lines back the screen is scrolled
} Screen;

Screen *screen_new(VTerm *vt, int rows, int cols);
void screen_free(Screen *s);
void screen_resize(Screen *s, int rows, int cols);
// Lines kept per pane. Zero turns scrollback off.
void screen_set_history(int lines);
int screen_history(void);
// A stored line, oldest first, for handing history to a new server.
const unsigned char *screen_history_get(const Screen *s, int index, int *len);
void screen_history_add(Screen *s, const unsigned char *data, int len);
// The cells shown at a row, taking the scroll position into account.
const Cell *screen_line(Screen *s, int row);
// Writes one row as escape sequences and text to stdout.
void screen_emit(Screen *s, int row);
void screen_highlight(Screen *s, int row, int from, int until);
#endif
