// Sleep screen generator: a dense, made-up circuit board, new each time the Sticky sleeps (splash.h).
// Plain C++ with no Arduino calls, so tools/splash_preview.cpp draws the same boards on a computer.
// Everything is drawn through one callback, fill(x, y, w, h, ink); a seed gives the same board every time.
#pragma once
#include <initializer_list>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace pcb {

constexpr int W = 480, H = 800;
constexpr int CHIP_CX = 240, CHIP_CY = 400, CHIP_W = 210, CHIP_H = 124;  // the black chip: splash.h writes on it
constexpr int CELL = 4, GW = W / CELL + 2, GH = H / CELL + 2;              // occupancy grid: what is taken, in 4 px cells
constexpr int CAPC = 8, CW = W / CAPC + 1, CH = H / CAPC + 1;              // cap grid: where vias, pads and dots sit
constexpr int CAP_GAP = 3;                                                 // px of paper at least between two caps
constexpr int TW = 2;                                                      // trace width
constexpr int MAXPTS = 48;

typedef void (*FillFn)(int x, int y, int w, int h, bool ink);
static const int8_t DX[8] = {1, 1, 0, -1, -1, -1, 0, 1}, DY[8] = {0, 1, 1, 1, 0, -1, -1, -1};
enum Cap : uint8_t { CAP_VIA, CAP_PAD, CAP_DOT, CAP_ANY };

struct Gen {
  FillFn fill;
  uint8_t *occ;     // GW x GH, 1 = taken
  uint16_t *caps;   // CW x CH: 0, or the cap there (x, y packed with its radius)
  uint32_t s;
  struct Box { int x, y, w, h; } res[8];
  int nres = 0;

  // ---------- random ----------
  uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
  int rint(int a, int b) { return a + int(next() % uint32_t(b - a + 1)); }  // a..b
  int rstep(int a, int b, int step) { return a + int(next() % uint32_t((b - a + step - 1) / step)) * step; }
  float rf() { return (next() & 0xFFFFFF) / 16777216.0f; }
  bool chance(float p) { return rf() < p; }

  // ---------- drawing ----------
  void rect(int x, int y, int w, int h, bool ink = true) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > W) w = W - x;
    if (y + h > H) h = H - y;
    if (w > 0 && h > 0) fill(x, y, w, h, ink);
  }
  void frame(int x, int y, int w, int h, int t = 2) { rect(x, y, w, t); rect(x, y + h - t, w, t); rect(x, y, t, h); rect(x + w - t, y, t, h); }
  void disc(int cx, int cy, int r, bool ink = true) {
    for (int dy = -r; dy <= r; dy++) {
      const int hw = int(sqrtf(r * r + r * 0.6f - dy * dy));
      rect(cx - hw, cy + dy, 2 * hw + 1, 1, ink);
    }
  }
  void ring(int cx, int cy, int r, int t = 2) { disc(cx, cy, r); disc(cx, cy, r - t, false); }
  void line(int x0, int y0, int x1, int y1, int w = TW) {
    const int h = w / 2;
    if (x0 == x1 || y0 == y1) { rect(x0 < x1 ? x0 - h : x1 - h, y0 < y1 ? y0 - h : y1 - h, abs(x1 - x0) + w, abs(y1 - y0) + w); return; }
    const int n = abs(x1 - x0) > abs(y1 - y0) ? abs(x1 - x0) : abs(y1 - y0);
    for (int i = 0; i <= n; i++) rect(x0 + (x1 - x0) * i / n - h, y0 + (y1 - y0) * i / n - h, w, w);
  }
  void rrect(int x, int y, int w, int h, int r, bool ink = true) {
    for (int yy = y; yy < y + h; yy++) {
      const float a = y + r - yy - 0.5f, b = yy + 0.5f - (y + h - r), dy = a > b ? (a > 0 ? a : 0) : (b > 0 ? b : 0);
      const int dx = dy > 0 ? int(lroundf(r - sqrtf(r * r - dy * dy > 0 ? r * r - dy * dy : 0))) : 0;
      rect(x + dx, yy, w - 2 * dx, 1, ink);
    }
  }
  void diamond(int cx, int cy, int r, bool ink = true) {
    for (int dy = -r; dy <= r; dy++) { const int hw = r - abs(dy); rect(cx - hw, cy + dy, 2 * hw + 1, 1, ink); }
  }

  // ---------- room ----------
  static int fdiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
  void mark(int x, int y, int w, int h, int m = 4) {
    for (int cy = fdiv(y - m, CELL); cy <= fdiv(y + h + m, CELL); cy++)
      for (int cx = fdiv(x - m, CELL); cx <= fdiv(x + w + m, CELL); cx++)
        if (cx >= 0 && cy >= 0 && cx < GW && cy < GH) occ[cy * GW + cx] = 1;
  }
  bool free(int x, int y, int w, int h, int m = 0) {
    if (x - m < 6 || y - m < 6 || x + w + m > W - 6 || y + h + m > H - 6) return false;
    for (int i = 0; i < nres; i++) {
      const Box &r = res[i];
      if (x - m < r.x + r.w && r.x < x + w + m && y - m < r.y + r.h && r.y < y + h + m) return false;
    }
    for (int cy = fdiv(y - m, CELL); cy <= fdiv(y + h + m, CELL); cy++)
      for (int cx = fdiv(x - m, CELL); cx <= fdiv(x + w + m, CELL); cx++)
        if (occ[cy * GW + cx]) return false;
    return true;
  }
  bool seg_free(int x0, int y0, int x1, int y1, int skip = 0) {
    const int n = (abs(x1 - x0) > abs(y1 - y0) ? abs(x1 - x0) : abs(y1 - y0)) / 2 + 1;
    for (int i = 0; i <= n; i++) {
      if (i * 2 < skip) continue;
      const int x = x0 + (x1 - x0) * i / n, y = y0 + (y1 - y0) * i / n;
      if (x < 4 || y < 4 || x > W - 4 || y > H - 4) return false;
      if (occ[(y / CELL) * GW + x / CELL]) return false;
    }
    return true;
  }
  void mark_seg(int x0, int y0, int x1, int y1, int m = 3) {
    const int n = (abs(x1 - x0) > abs(y1 - y0) ? abs(x1 - x0) : abs(y1 - y0)) / 2 + 1;
    for (int i = 0; i <= n; i++) mark(x0 + (x1 - x0) * i / n - 1, y0 + (y1 - y0) * i / n - 1, 2, 2, m);
  }

  // ---------- caps: vias, pads and dots never touch each other ----------
  static int cap_r(Cap k) { return k == CAP_VIA ? 5 : k == CAP_PAD ? 5 : 4; }  // outer radius, rounded up
  bool cap_ok(int x, int y, int r) {
    const int gx = x / CAPC, gy = y / CAPC;
    for (int j = gy - 2; j <= gy + 2; j++)
      for (int i = gx - 2; i <= gx + 2; i++) {
        if (i < 0 || j < 0 || i >= CW || j >= CH || !caps[j * CW + i]) continue;
        const uint16_t c = caps[j * CW + i];
        const int ox = i * CAPC + (c & 7), oy = j * CAPC + (c >> 3 & 7), orr = c >> 6;
        const int d = r + orr + CAP_GAP;
        if ((ox - x) * (ox - x) + (oy - y) * (oy - y) < d * d) return false;
      }
    return true;
  }
  void cap_add(int x, int y, int r) {
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    caps[(y / CAPC) * CW + x / CAPC] = uint16_t((x % CAPC) | (y % CAPC) << 3 | r << 6);
  }
  void cap_draw(int x, int y, Cap k) {
    if (k == CAP_VIA) ring(x, y, 4);
    else if (k == CAP_PAD) rect(x - 3, y - 3, 7, 7);
    else disc(x, y, 3);
    mark(x - 4, y - 4, 8, 8, 3);
    cap_add(x, y, cap_r(k));
  }
  Cap pick() { const int r = rint(0, 4); return r < 3 ? CAP_VIA : r == 3 ? CAP_PAD : CAP_DOT; }
  // The cap that fits at (x, y): the wanted one, else a dot, else none (CAP_ANY).
  Cap fit(int x, int y, Cap want) {
    if (want == CAP_ANY) want = pick();
    if (cap_ok(x, y, cap_r(want))) return want;
    if (want != CAP_DOT && cap_ok(x, y, cap_r(CAP_DOT))) return CAP_DOT;
    return CAP_ANY;
  }

  // ---------- traces ----------
  // Draws the polyline pts[0..n) ending in a cap; the end backs off until the cap has room. minPts: points that must stay.
  bool finish(int *px, int *py, int n, Cap want, int minPts, int minLen = 8) {
    Cap k = CAP_ANY;
    while (n >= 2) {
      k = fit(px[n - 1], py[n - 1], want);
      if (k != CAP_ANY) break;
      const int sx = (px[n - 2] > px[n - 1]) - (px[n - 2] < px[n - 1]), sy = (py[n - 2] > py[n - 1]) - (py[n - 2] < py[n - 1]);
      px[n - 1] += sx * 4; py[n - 1] += sy * 4;
      if ((sx > 0 ? px[n - 1] >= px[n - 2] : sx < 0 ? px[n - 1] <= px[n - 2] : true) &&
          (sy > 0 ? py[n - 1] >= py[n - 2] : sy < 0 ? py[n - 1] <= py[n - 2] : true)) n--;
      k = CAP_ANY;
    }
    if (n < minPts || k == CAP_ANY) return false;
    int len = 0;
    for (int i = 1; i < n; i++) len += abs(px[i] - px[i - 1]) > abs(py[i] - py[i - 1]) ? abs(px[i] - px[i - 1]) : abs(py[i] - py[i - 1]);
    if (len < minLen) return false;
    for (int i = 1; i < n; i++) line(px[i - 1], py[i - 1], px[i], py[i]);
    for (int i = 1; i < n; i++) mark_seg(px[i - 1], py[i - 1], px[i], py[i]);
    cap_draw(px[n - 1], py[n - 1], k);
    return true;
  }

  // Walks from (x, y) in direction d, turning 45 degrees now and then. stub: px drawn first without looking,
  // to clear the part's own keepout.
  bool route(int x, int y, int d, int length, int turns = 3, Cap cap = CAP_ANY, int skip = 10, float bend = 0.25f, int stub = 0,
             int minLen = 8) {
    const int step = 8;
    int px[MAXPTS], py[MAXPTS], n = 0;
    px[n] = x; py[n++] = y;
    if (stub) { x += DX[d] * stub; y += DY[d] * stub; px[n] = x; py[n++] = y; }
    int cur = d, walked = 0, t = 0;
    bool first = true;
    while (walked < length && n < MAXPTS) {
      int nx = x + DX[cur] * step, ny = y + DY[cur] * step;
      if (!seg_free(x, y, nx, ny, first ? skip : 0)) {
        bool ok = false;
        if (t < turns) {
          const int a = chance(0.5f) ? 1 : 7;
          for (int alt : {(cur + a) & 7, (cur + 8 - a) & 7})
            if (seg_free(x, y, x + DX[alt] * step, y + DY[alt] * step, first ? skip : 0)) { cur = alt; t++; ok = true; break; }
        }
        if (!ok) break;
        continue;
      }
      x = nx; y = ny; walked += step; first = false;
      if (n >= 2 && ((px[n - 1] - px[n - 2]) * (y - py[n - 1]) == (py[n - 1] - py[n - 2]) * (x - px[n - 1])) &&
          (n > 2 || !stub)) { px[n - 1] = x; py[n - 1] = y; }  // same direction: stretch the last leg
      else { px[n] = x; py[n++] = y; }
      if (t < turns && walked > 16 && rf() < bend / 4) { cur = (cur + (chance(0.5f) ? 1 : 7)) & 7; t++; }
    }
    return finish(px, py, n, cap, stub ? 3 : 2, minLen);
  }

  // Fixed legs (direction, length), cut where blocked.
  bool path(int x, int y, const int *dirs, const int *lens, int legs, Cap cap = CAP_ANY, int stub = 0) {
    int px[8], py[8], n = 0;
    px[n] = x; py[n++] = y;
    if (stub) { x += DX[dirs[0]] * stub; y += DY[dirs[0]] * stub; px[n] = x; py[n++] = y; }
    for (int l = 0; l < legs; l++) {
      bool blocked = false;
      for (int k = 0; k < lens[l]; k += 4) {
        const int nx = x + DX[dirs[l]] * 4, ny = y + DY[dirs[l]] * 4;
        if (!seg_free(x, y, nx, ny)) { blocked = true; break; }
        x = nx; y = ny;
      }
      if (x != px[n - 1] || y != py[n - 1]) { px[n] = x; py[n++] = y; }
      if (blocked) break;
    }
    return finish(px, py, n, cap, stub ? 3 : 2, 16);
  }

  // n parallel traces leaving in direction d, each bending 45 degrees after a staggered run: a bus fanning out.
  void fan(int x, int y, int d, int n, int side, int stub) {
    const int pdx = -DY[d] * side * 8, pdy = DX[d] * side * 8, turn = (d + (side > 0 ? 1 : 7)) & 7;
    for (int i = 0; i < n; i++) {
      const int sx = x + pdx * i, sy = y + pdy * i;
      const int dirs[3] = {d, turn, d}, lens[3] = {20 + (n - 1 - i) * 8, 24 + rint(0, 40), rint(30, 140)};
      if (!cap_ok(sx, sy, 4)) continue;
      cap_add(sx, sy, 4);
      if (path(sx, sy, dirs, lens, 3, CAP_ANY, stub)) disc(sx, sy, 3);
      else caps[(sy / CAPC) * CW + sx / CAPC] = 0;
    }
  }

  // ---------- parts ----------
  void qfp(int cx, int cy, int w, int h, int pitch, int pin, bool solid, float traces) {
    const int x = cx - w / 2, y = cy - h / 2;
    if (solid) rrect(x, y, w, h, 6); else frame(x, y, w, h, 3);
    mark(x - pin, y - pin, w + 2 * pin, h + 2 * pin, 2);
    int ps[96][3], n = 0;
    for (int i = 1; i < w / pitch && n < 94; i++) {
      const int p = x + i * pitch;
      rect(p - 2, y - pin, 4, pin - 1); ps[n][0] = p; ps[n][1] = y - pin; ps[n++][2] = 6;
      rect(p - 2, y + h + 1, 4, pin - 1); ps[n][0] = p; ps[n][1] = y + h + pin; ps[n++][2] = 2;
    }
    for (int i = 1; i < h / pitch && n < 94; i++) {
      const int p = y + i * pitch;
      rect(x - pin, p - 2, pin - 1, 4); ps[n][0] = x - pin; ps[n][1] = p; ps[n++][2] = 4;
      rect(x + w + 1, p - 2, pin - 1, 4); ps[n][0] = x + w + pin; ps[n][1] = p; ps[n++][2] = 0;
    }
    for (int i = n - 1; i > 0; i--) { const int j = rint(0, i); for (int k = 0; k < 3; k++) { const int t = ps[i][k]; ps[i][k] = ps[j][k]; ps[j][k] = t; } }
    for (int i = 0; i < n; i++)
      if (chance(traces)) route(ps[i][0], ps[i][1], ps[i][2], rint(60, 240), 3, CAP_ANY, 0, 0.5f, 6);
  }

  void diamond_keep(int cx, int cy, int r) {
    for (int yy = 0; yy < GH; yy++)
      for (int xx = 0; xx < GW; xx++)
        if (abs(xx * CELL + 2 - cx) + abs(yy * CELL + 2 - cy) <= r + 10) occ[yy * GW + xx] = 1;
  }

  void diamond_qfp(int cx, int cy, int r) {
    diamond(cx, cy, r); diamond(cx, cy, r - 6, false);
    ring(cx, cy - r + 22, 4);
    diamond_keep(cx, cy, r);
    const int ex[4][2] = {{cx, cx + r}, {cx + r, cx}, {cx, cx - r}, {cx - r, cx}}, ey[4][2] = {{cy - r, cy}, {cy, cy + r}, {cy + r, cy}, {cy, cy - r}};
    const int dirs[4] = {7, 1, 3, 5};
    for (int e = 0; e < 4; e++) {
      const int n = int(r * 1.41421f / 10);
      for (int i = 2; i < n - 1; i++) {
        const int px = ex[e][0] + (ex[e][1] - ex[e][0]) * i / n, py = ey[e][0] + (ey[e][1] - ey[e][0]) * i / n, d = dirs[e];
        const int x1 = px + DX[d] * 8, y1 = py + DY[d] * 8;
        line(px + DX[d] * 2, py + DY[d] * 2, x1, y1, 3);
        if (chance(0.9f)) route(x1, y1, d, rint(40, 180), 3, CAP_ANY, 0, 0.6f, 10);
      }
    }
  }

  void bga(int x, int y, int n, int m) {
    const int pitch = 14;
    frame(x - 10, y - 10, (n - 1) * pitch + 20, (m - 1) * pitch + 20);
    mark(x - 12, y - 12, (n - 1) * pitch + 24, (m - 1) * pitch + 24, 2);
    for (int i = 0; i < n; i++)
      for (int j = 0; j < m; j++) ring(x + i * pitch, y + j * pitch, 4);
    for (int i = 0; i < n; i++) {
      route(x + i * pitch, y - 10, 6, rint(40, 160), 3, CAP_ANY, 0, 0.6f, 6);
      route(x + i * pitch, y + (m - 1) * pitch + 10, 2, rint(40, 160), 3, CAP_ANY, 0, 0.6f, 6);
    }
    for (int j = 0; j < m; j++) {
      route(x - 10, y + j * pitch, 4, rint(30, 120), 3, CAP_ANY, 0, 0.6f, 6);
      route(x + (n - 1) * pitch + 10, y + j * pitch, 0, rint(30, 120), 3, CAP_ANY, 0, 0.6f, 6);
    }
  }

  bool qfn(int cx, int cy, int s) {
    const int x = cx - s / 2, y = cy - s / 2;
    if (!free(x - 8, y - 8, s + 16, s + 16, 4)) return false;
    frame(x, y, s, s); rect(x + 5, y + 5, s - 10, s - 10);
    for (int i = 3; i < s - 2; i += 5) {
      rect(x + i - 1, y - 5, 2, 4); rect(x + i - 1, y + s + 1, 2, 4);
      rect(x - 5, y + i - 1, 4, 2); rect(x + s + 1, y + i - 1, 4, 2);
    }
    mark(x - 6, y - 6, s + 12, s + 12, 2);
    const int sx[4] = {cx, cx, x - 6, x + s + 6}, sy[4] = {y - 6, y + s + 6, cy, cy}, sd[4] = {6, 2, 4, 0};
    for (int i = 0; i < 4; i++)
      if (chance(0.9f)) route(sx[i], sy[i], sd[i], rint(30, 140), 3, CAP_ANY, 0, 0.6f, 4);
    return true;
  }

  bool soic(int cx, int cy, int n, bool vert) {
    const int L = n * 10 + 6, T = 26, w = vert ? T : L, h = vert ? L : T, x = cx - w / 2, y = cy - h / 2;
    if (!free(x - 14, y - 14, w + 28, h + 28, 2)) return false;
    rrect(x, y, w, h, 3); disc(x + 7, y + 7, 2, false);
    mark(x - 8, y - 8, w + 16, h + 16, 2);
    for (int i = 0; i < n; i++) {
      const int o = 8 + i * 10;
      if (vert) {
        rect(x - 7, y + o - 2, 6, 4); rect(x + w + 1, y + o - 2, 6, 4);
        if (chance(0.8f)) route(x - 7, y + o, 4, rint(30, 140), 3, CAP_ANY, 0, 0.5f, 8);
        if (chance(0.8f)) route(x + w + 7, y + o, 0, rint(30, 140), 3, CAP_ANY, 0, 0.5f, 8);
      } else {
        rect(x + o - 2, y - 7, 4, 6); rect(x + o - 2, y + h + 1, 4, 6);
        if (chance(0.8f)) route(x + o, y - 7, 6, rint(30, 140), 3, CAP_ANY, 0, 0.5f, 8);
        if (chance(0.8f)) route(x + o, y + h + 7, 2, rint(30, 140), 3, CAP_ANY, 0, 0.5f, 8);
      }
    }
    return true;
  }

  bool small_qfp(int cx, int cy, int s) {
    if (!free(cx - s / 2 - 20, cy - s / 2 - 20, s + 40, s + 40, 2)) return false;
    qfp(cx, cy, s, s, 8, 7, false, 0.8f);
    disc(cx - s / 2 + 9, cy - s / 2 + 9, 3);
    return true;
  }

  bool passive(int cx, int cy, bool vert) {
    const int w = vert ? 8 : 18, h = vert ? 18 : 8;
    if (!free(cx - w / 2 - 4, cy - h / 2 - 4, w + 8, h + 8, 3)) return false;
    if (vert) {
      rect(cx - 4, cy - 9, 8, 7); rect(cx - 4, cy + 2, 8, 7); mark(cx - 4, cy - 9, 8, 18, 2);
      route(cx, cy - 12, 6, rint(16, 90), 3, CAP_ANY, 0, 0.25f, 4);
      route(cx, cy + 12, 2, rint(16, 90), 3, CAP_ANY, 0, 0.25f, 4);
    } else {
      rect(cx - 9, cy - 4, 7, 8); rect(cx + 2, cy - 4, 7, 8); mark(cx - 9, cy - 4, 18, 8, 2);
      route(cx - 12, cy, 4, rint(16, 90), 3, CAP_ANY, 0, 0.25f, 4);
      route(cx + 12, cy, 0, rint(16, 90), 3, CAP_ANY, 0, 0.25f, 4);
    }
    return true;
  }

  bool via_row(int x, int y, int n) {
    const int pitch = 22;
    if (!free(x - 12, y - 12, (n - 1) * pitch + 24, 24, 2)) return false;
    rect(x - 7, y - 7, 15, 15); rect(x - 4, y - 4, 9, 9, false);
    for (int i = 1; i < n; i++) ring(x + i * pitch, y, 7, 3);
    mark(x - 9, y - 9, (n - 1) * pitch + 18, 18, 2);
    for (int i = 0; i < n; i++) cap_add(x + i * pitch, y, 8);
    return true;
  }

  bool oval_pairs(int x, int y, int cols, int rows) {
    if (!free(x - 10, y - 12, (cols - 1) * 22 + 20, (rows - 1) * 26 + 24, 2)) return false;
    for (int i = 0; i < cols; i++)
      for (int j = 0; j < rows; j++) {
        rrect(x + i * 22 - 5, y + j * 26 - 8, 11, 16, 5);
        rrect(x + i * 22 - 3, y + j * 26 - 6, 7, 12, 3, false);
      }
    mark(x - 7, y - 10, (cols - 1) * 22 + 14, (rows - 1) * 26 + 20, 2);
    return true;
  }

  bool crystal(int x, int y) {
    const int w = 44, h = 22;
    if (!free(x - 20, y - 6, w + 40, h + 12, 2)) return false;
    rrect(x, y, w, h, 6); rrect(x + 3, y + 3, w - 6, h - 6, 4, false); rect(x + 8, y + 7, w - 16, h - 14);
    mark(x - 2, y - 2, w + 4, h + 4, 2);
    route(x - 4, y + h / 2, 4, rint(30, 120), 3, CAP_ANY, 0, 0.25f, 4);
    route(x + w + 4, y + h / 2, 0, rint(30, 120), 3, CAP_ANY, 0, 0.25f, 4);
    return true;
  }

  void header(int x, int y, int n) {
    for (int i = 0; i < n; i++) rect(x + i * 12, y, 6, 22);
    mark(x - 2, y - 2, (n - 1) * 12 + 10, 26, 2);
    for (int i = 0; i < n; i++)
      if (chance(0.7f)) route(x + i * 12 + 3, y + 22, 2, rint(40, 160), 3, CAP_ANY, 0, 0.5f, 12);
  }

  void pad_row(int x, int y, int n) {
    for (int i = 0; i < n; i++) rect(x + i * 26, y, 14, 14);
    mark(x - 2, y - 2, (n - 1) * 26 + 18, 18, 2);
    for (int i = 0; i < n; i++)
      if (chance(0.7f)) route(x + i * 26 + 7, y, 6, rint(40, 180), 3, CAP_ANY, 0, 0.5f, 12);
  }

  // ---------- the board ----------
  void board() {
    // The big parts: the chip in the middle, a ball grid and a turned chip in two of the four corners,
    // a connector along the top and pads along the bottom, each in a random spot.
    const int bn = rint(5, 7), bm = rint(4, 6), bw = (bn - 1) * 14 + 24, bh = (bm - 1) * 14 + 24, dr = rint(58, 72);
    int qa = rint(0, 3), qb = rint(0, 2);
    if (qb >= qa) qb++;
    auto spot = [&](int q, int w, int h, int &x, int &y) {  // a corner quadrant: top 60-300, bottom 500-740
      const int x0 = q & 1 ? 250 : 20, y0 = q & 2 ? 500 : 66, x1 = x0 + 210 - w, y1 = y0 + (q & 2 ? 240 : 230) - h;
      x = rint(x0, x1 > x0 ? x1 : x0); y = rint(y0, y1 > y0 ? y1 : y0);
    };
    int bx, by, dx, dy;
    spot(qa, bw, bh, bx, by);
    spot(qb, 2 * dr + 20, 2 * dr + 20, dx, dy);
    const int hn = rint(10, 18), hx = rint(14, W - 14 - (hn - 1) * 12 - 6);
    const int pn = rint(6, 10), pxx = rint(14, W - 14 - (pn - 1) * 26 - 14);

    // Smaller chips first, clear of the big parts, so traces don't crowd them out.
    res[nres++] = {CHIP_CX - CHIP_W / 2 - 40, CHIP_CY - CHIP_H / 2 - 40, CHIP_W + 80, CHIP_H + 80};
    res[nres++] = {bx - 4, by - 4, bw + 8, bh + 8};
    res[nres++] = {dx - 4, dy - 4, 2 * dr + 28, 2 * dr + 28};
    res[nres++] = {hx - 4, 0, (hn - 1) * 12 + 14, 50};
    res[nres++] = {pxx - 4, 748, (pn - 1) * 26 + 22, 52};
    for (int i = 0; i < nres; i++) mark(res[i].x, res[i].y, res[i].w, res[i].h, 0);  // their traces stay out too
    place([&](int x, int y) { return small_qfp(x, y, 48 + 8 * rint(0, 2)); }, rint(1, 3));
    place([&](int x, int y) { return soic(x, y, rint(3, 6), chance(0.5f)); }, rint(3, 6));
    for (int i = 0; i < nres; i++) {  // give the room back
      const Box &r = res[i];
      for (int cy = fdiv(r.y, CELL); cy <= fdiv(r.y + r.h, CELL); cy++)
        for (int cx = fdiv(r.x, CELL); cx <= fdiv(r.x + r.w, CELL); cx++)
          if (cx >= 0 && cy >= 0 && cx < GW && cy < GH) occ[cy * GW + cx] = 0;
    }
    nres = 0;

    // Every big part's footprint is taken before any trace is drawn, so no trace runs through one drawn later.
    mark(hx - 2, 12, (hn - 1) * 12 + 10, 26, 2);
    mark(CHIP_CX - CHIP_W / 2 - 9, CHIP_CY - CHIP_H / 2 - 9, CHIP_W + 18, CHIP_H + 18, 2);
    mark(bx, by, (bn - 1) * 14 + 24, (bm - 1) * 14 + 24, 2);
    diamond_keep(dx + dr + 10, dy + dr + 10, dr);
    mark(pxx - 2, 758, (pn - 1) * 26 + 18, 18, 2);
    header(hx, 14, hn);
    qfp(CHIP_CX, CHIP_CY, CHIP_W, CHIP_H, 10, 9, true, 0.85f);
    bga(bx + 12, by + 12, bn, bm);
    diamond_qfp(dx + dr + 10, dy + dr + 10, dr);
    pad_row(pxx, 760, pn);
    place([&](int x, int y) { return via_row(x, y, rint(4, 6)); }, rint(1, 2));
    place([&](int x, int y) { return oval_pairs(x, y, 2, rint(1, 2)); }, rint(0, 2));
    place([&](int x, int y) { return crystal(x, y); }, rint(1, 3));
    place([&](int x, int y) { return qfn(x, y, 18 + 4 * rint(0, 3)); }, rint(6, 10));

    // Buses fanning out across open board, then passives, then stray traces wherever there is room.
    for (int i = 0; i < 40; i++) {
      const int x = rstep(20, W - 20, 8), y = rstep(20, H - 20, 8), d = 2 * rint(0, 3), n = rint(4, 9);
      if (free(x - 10, y - 10, 20 + 8 * n, 20 + 8 * n)) fan(x, y, d, n, chance(0.5f) ? 1 : -1, 4);
    }
    for (int i = 0; i < 320; i++) passive(rstep(16, W - 16, 4), rstep(16, H - 16, 4), chance(0.5f));
    for (int i = 0; i < 6000; i++) {
      const int x = rstep(12, W - 12, 8), y = rstep(12, H - 12, 8);
      if (!free(x - 5, y - 5, 10, 10, 1)) continue;
      const Cap k = fit(x, y, CAP_ANY);
      if (k == CAP_ANY) continue;
      cap_add(x, y, cap_r(k));  // the start cap is known before the end cap looks for room
      if (route(x, y, rint(0, 7), rint(30, 260), 4, CAP_ANY, 6, 0.5f, 0, 24)) cap_draw(x, y, k);
      else caps[(y / CAPC) * CW + x / CAPC] = 0;
    }
  }

  template <class F> void place(F fn, int count, int tries = 400) {
    for (int t = 0, placed = 0; t < tries && placed < count; t++)
      if (fn(rstep(40, W - 40, 4), rstep(60, H - 60, 4))) placed++;
  }
};

// Draws a whole board for this seed (the screen should be paper already). False when there wasn't memory for it:
// then only the chip is drawn.
inline bool draw(uint32_t seed, FillFn fill) {
  Gen g;
  g.fill = fill;
  g.s = seed ? seed : 0x9E3779B9u;
  for (int i = 0; i < 4; i++) g.next();
  g.occ = (uint8_t *)calloc(GW * GH, 1);
  g.caps = (uint16_t *)calloc(CW * CH, sizeof(uint16_t));
  const bool ok = g.occ && g.caps;
  if (ok) g.board();
  else g.rrect(CHIP_CX - CHIP_W / 2, CHIP_CY - CHIP_H / 2, CHIP_W, CHIP_H, 6);
  free(g.occ);
  free(g.caps);
  return ok;
}

}  // namespace pcb
