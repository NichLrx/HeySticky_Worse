// Sleep screen: a stylised drawing of the Sticky's own board. Drawn from tables in splash_data.h with plain
// shapes (no bitmap in flash), once, just before sleeping; nothing redraws it while asleep.
#pragma once
#include "ui.h"
#include "splash_data.h"

inline void splash_label(int x, int y, const char *s, bool centred, bool paper, int sc) {
  using namespace splashdata;
  const int n = strlen(s), adv = (GLYPH_W + 0) * sc;  // glyphs carry their own 1 px gap
  int px = centred ? x - n * adv / 2 : x;
  const int top = y - (GLYPH_H - 2) * sc;  // y is the baseline
  const uint16_t c = paper ? PAPER : INK;
  for (int i = 0; i < n; i++, px += adv) {
    const char *p = strchr(GLYPH_CHARS, s[i]);
    if (!p || s[i] == ' ') continue;
    const uint8_t *g = GLYPHS[p - GLYPH_CHARS];
    for (int r = 0; r < GLYPH_H; r++)
      for (int b = 0; b < GLYPH_W; b++)
        if (g[r] >> (GLYPH_W - 1 - b) & 1) display.fillRect(px + b * sc, top + r * sc, sc, sc, c);
  }
}

inline void splash_line(int x0, int y0, int x1, int y1, int w) {
  const int h = w / 2;
  if (x0 == x1) { display.fillRect(x0 - h, min(y0, y1) - h, w, abs(y1 - y0) + w, INK); return; }
  if (y0 == y1) { display.fillRect(min(x0, x1) - h, y0 - h, abs(x1 - x0) + w, w, INK); return; }
  const int dx = abs(x1 - x0), dy = abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
  int err = dx - dy;
  for (;;) {
    display.fillRect(x0 - h, y0 - h, w, w, INK);
    if (x0 == x1 && y0 == y1) break;
    const int e2 = 2 * err;
    if (e2 > -dy) { err -= dy; x0 += sx; }
    if (e2 < dx) { err += dx; y0 += sy; }
  }
}

inline void splash_rect(int x, int y, int w, int h, int fill, int stroke, int r) {
  if (fill == 1) { r ? display.fillRoundRect(x, y, w, h, r, INK) : display.fillRect(x, y, w, h, INK); return; }
  if (fill == 2) r ? display.fillRoundRect(x, y, w, h, r, PAPER) : display.fillRect(x, y, w, h, PAPER);
  const int s = stroke, o = s / 2;  // the stroke is centred on the edge
  if (s <= 0) return;
  if (r) { for (int k = 0; k < s; k++) display.drawRoundRect(x - o + k, y - o + k, w + 2 * (o - k), h + 2 * (o - k), r + o - k, INK); return; }
  display.fillRect(x - o, y - o, w + s, s, INK);
  display.fillRect(x - o, y + h - o, w + s, s, INK);
  display.fillRect(x - o, y - o, s, h + s, INK);
  display.fillRect(x + w - o, y - o, s, h + s, INK);
}

inline void splash_circle(int cx, int cy, int r, int fill, int stroke) {
  const int o = stroke / 2;
  if (fill == 1) { display.fillCircle(cx, cy, r, INK); return; }
  if (fill == 2) { display.fillCircle(cx, cy, r + o, INK); display.fillCircle(cx, cy, r - stroke + o, PAPER); return; }
  for (int k = 0; k < stroke; k++) display.drawCircle(cx, cy, r - o + k, INK);
}

// pct < 0: no reading. plugged: show the charging bolt next to the percentage.
inline void draw_splash(int pct, bool plugged) {
  using namespace splashdata;
  display.fillScreen(PAPER);
  for (int i = 0; i < N_OPS; i++) {
    const Op &o = OPS[i];
    switch (o.t) {
      case 0: splash_line(o.a, o.b, o.c, o.d, o.e); break;
      case 1: splash_rect(o.a, o.b, o.c, o.d, o.e, o.f, o.g); break;
      case 3: splash_circle(o.a, o.b, o.c, o.d, o.e); break;
      case 4: splash_label(o.a, o.b, STR[o.c], o.d, o.e, o.f); break;
    }
  }
  // Battery on the chip, under its name: gauge + percentage (+ bolt), centred as one group.
  const String num = pct >= 0 ? String(pct) + "%" : String("--");
  const int gw = 53, gap = 8, tw = ui_width(F_B25, num), bolt = plugged ? gap + 16 : 0;
  const int x0 = CHIP_CX - (gw + gap + tw + bolt) / 2, y0 = CHIP_CY + 3;  // gauge 48x24 + nub
  display.fillRect(x0, y0, 48, 24, PAPER);
  display.fillRect(x0 + 3, y0 + 3, 42, 18, INK);
  display.fillRect(x0 + 48, y0 + 6, 5, 12, PAPER);
  if (pct > 0) display.fillRect(x0 + 5, y0 + 5, max(1, 38 * min(pct, 100) / 100), 14, PAPER);  // the real charge
  ui_text(F_B25, num, x0 + gw + gap, y0 + 12 - 16, 33, AL_LEFT, PAPER, INK);
  if (plugged) ui_icon(ICON_BOLT, x0 + gw + gap + tw + gap, y0 + 12 - 15, PAPER);
  ui_text(F_B20, "ESP32-S3R8", CHIP_CX, CHIP_CY - 32, 26, AL_CENTER, PAPER, INK);
}
