// SGR mouse coordinates are 1-based and include the tab bar.
static void highlight(Pane *a, int x, int y) {
  Screen *s = a->screen;
  int start = start_y * s->cols + start_x, end = y * s->cols + x;
  if (start > end) {
    int tmp = start;
    start = end;
    end = tmp;
  }
  printf("\0337");
  for (int row = 0; row < s->rows; row++) {
    int from = maximum(0, start - row * s->cols);
    int until = minimum(s->cols, end - row * s->cols + 1);
    printf("\033[%d;%dH", row + 2 + a->y, 1 + a->x);
    if (from < until)
      screen_highlight(s, row, from, until);
    else
      screen_emit(s, row);
  }
  printf("\0338");
  fflush(stdout);
}
int bm_clicked(void) { return clicked; }

static char *put_char(char *p, uint32_t c) {
  if (c < 32 || (c >= 127 && c < 160) || c > 0x10ffff ||
      (c >= 0xd800 && c <= 0xdfff))
    c = ' ';
  if (c < 128) {
    *p++ = c;
    return p;
  }
  if (c < 2048)
    *p++ = 192 | (c >> 6);
  else {
    if (c < 65536)
      *p++ = 224 | (c >> 12);
    else {
      *p++ = 240 | (c >> 18);
      *p++ = 128 | ((c >> 12) & 63);
    }
    *p++ = 128 | ((c >> 6) & 63);
  }
  *p++ = 128 | (c & 63);
  return p;
}

static void selected_text(Screen *s, int x, int y) {
  int left = start_x, top = start_y;
  if (top > y || (top == y && left > x)) {
    int tmp = y;
    y = top;
    top = tmp;
    tmp = x;
    x = left;
    left = tmp;
  }
  if (top < 0 || y >= s->rows || left < 0 || x >= s->cols)
    return;
  char text[8192], *p = text;
  for (int row = top; row <= y; row++) {
    const Cell *line = screen_line(s, row);
    char *begin = p;
    for (int col = row == top ? left : 0; col <= (row == y ? x : s->cols - 1);
         col++) {
      if (p > text + sizeof text - 16) {
        out("\033[?5h\033[?5l");
        return;
      }
      Cell cell = line[col];
      uint32_t c = cell.glyph & CELL_CHAR;
      if (c == CELL_TAIL)
        continue;
      p = put_char(p, c);
      for (int i = 0; i < 2 && cell.mark[i]; i++)
        p = put_char(p, cell.mark[i]);
    }
    while (p > begin && p[-1] == ' ')
      p--;
    // Keep the draft on one line, even in clients without bracketed paste.
    if (row != y)
      *p++ = ' ';
  }
  *p = 0;
  if (p != text)
    agent_selection(text);
}

static int move_divider(Pane *owner, int pos) {
  Divider d = owner->divider;
  if (!d.span || pos == d.pos)
    return 0;
  owner->ratio = maximum(
      1, minimum(9999, (int)((long long)(pos - d.origin) * 10000 / d.length)));
  return 256;
}

// Choose the innermost matching split so reversing the arrow undoes a move.
static int resize_arrow(int key) {
  Pane *a = &panes[active], *owner = NULL;
  int vertical = key == 'C' || key == 'D';
  int start = vertical ? a->x : a->y;
  int end = start + (vertical ? a->area.ws_col : a->area.ws_row);
  int cross = vertical ? a->y : a->x;
  for (int i = 0; i < capacity; i++) {
    Divider d = panes[i].divider;
    if (!d.span || d.vertical != vertical || cross < d.from ||
        cross >= d.from + d.span || (d.pos != start - 1 && d.pos != end))
      continue;
    if (!owner || d.length < owner->divider.length)
      owner = &panes[i];
  }
  if (!owner)
    return 0;
  int delta = key == 'A' || key == 'D' ? -1 : 1;
  return move_divider(owner, owner->divider.pos + delta);
}

static int mouse_event(int button, int x, int y, int up) {
  x--;
  y -= 2;
  if (button == 64 || button == 65) {
    if (button == 64 || panes[active].scrolling) {
      for (int j = 0; j < 3; j++) {
        scroll_key(active, (const unsigned char *)(button == 64 ? "k" : "j"),
                   1);
        if (!panes[active].scrolling)
          break;
      }
      flush(1);
    }
    return 0;
  }
  if (button != 0 && button != 32)
    return 0;
  if (!up && !button) {
    drag = selecting = -1;
    for (int i = 0; i < capacity; i++) {
      Pane *a = &panes[i];
      if (!a->visible)
        continue;
      Divider d = a->divider;
      int cross = d.vertical ? y : x;
      if (d.span && (d.vertical ? x : y) == d.pos && cross >= d.from &&
          cross < d.from + d.span) {
        drag = i;
        return 0;
      }
      if (x >= a->x && x < a->x + a->area.ws_col && y >= a->y &&
          y < a->y + a->area.ws_row) {
        if (context_enabled) {
          selecting = i;
          start_x = x - a->x;
          start_y = y - a->y;
        }
        clicked = i;
        return i == active ? 0 : 260;
      }
    }
  } else if (live(drag)) {
    Pane *a = &panes[drag];
    Divider d = a->divider;
    if (up)
      drag = -1;
    return move_divider(a, d.vertical ? x : y);
  } else if (live(selecting)) {
    Pane *a = &panes[selecting];
    x -= a->x;
    y -= a->y;
    if (!up) {
      if (context_enabled && a->visible && x >= 0 && y >= 0 &&
          x < a->screen->cols && y < a->screen->rows)
        highlight(a, x, y);
      return 0;
    }
    selecting = -1;
    if (a->visible) {
      redraw(clicked);
      flush(1);
    }
    if (context_enabled && a->visible && (x != start_x || y != start_y))
      selected_text(a->screen, x, y);
  }
  return 0;
}

// Leave ordinary escape sequences untouched. A report can straddle tty reads.
static int pane_report(unsigned char *buf, size_t *end, size_t off, int *event,
                       int enabled, int resize) {
  for (;;) {
    size_t n = *end - off;
    if (resize && !memcmp(buf + off, "\033[1;5", minimum(n, 5))) {
      if (n >= 6) {
        int key = buf[off + 5];
        if (key >= 'A' && key <= 'D')
          *event = resize_arrow(key);
        return *event ? 6 : 0;
      }
    } else if (!mouse_enabled || memcmp(buf + off, "\033[<", minimum(n, 3))) {
      return 0;
    }
    if (n >= 3 && buf[off + 2] == '<') {
      int v[3] = {0}, field = 0;
      for (size_t j = 3; j < n; j++) {
        int ch = buf[off + j];
        if (ch >= '0' && ch <= '9' && v[field] < 100000)
          v[field] = v[field] * 10 + ch - '0';
        else if (ch == ';' && field < 2)
          field++;
        else if ((ch == 'M' || ch == 'm') && field == 2) {
          if (enabled)
            *event = mouse_event(v[0], v[1], v[2], ch == 'm');
          return j + 1;
        } else
          return 0;
      }
    }
    struct pollfd more = {0, POLLIN, 0};
    if (*end >= 4096 || poll(&more, 1, 12) <= 0)
      return 0;
    ssize_t got = read(0, buf + *end, 4096 - *end);
    if (got <= 0)
      return 0;
    *end += got;
  }
}
