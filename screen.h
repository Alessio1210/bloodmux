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
} Screen;

Screen *screen_new(VTerm *vt, int rows, int cols);
void screen_free(Screen *s);
void screen_resize(Screen *s, int rows, int cols);
// Writes one row as escape sequences and text to stdout.
void screen_emit(const Screen *s, int row);
#endif
