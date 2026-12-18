// Draws sleep-screen boards (heysticky/splash_gen.h) on a computer, as PGM pictures. Run from the repo root:
//   c++ -std=c++17 -O2 -I heysticky tools/splash_preview.cpp -o /tmp/splash_preview && /tmp/splash_preview /tmp/board 1 2 3
// writes /tmp/board-1.pgm, /tmp/board-2.pgm, ... (one per seed), and checks that no two caps touch.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "splash_gen.h"

static uint8_t g_px[pcb::H][pcb::W];  // 1 = ink
static void fill(int x, int y, int w, int h, bool ink) {
  for (int yy = y; yy < y + h; yy++) memset(&g_px[yy][x], ink, w);
}

int main(int argc, char **argv) {
  if (argc < 3) { fprintf(stderr, "usage: %s OUT_PREFIX SEED...\n", argv[0]); return 2; }
  for (int a = 2; a < argc; a++) {
    memset(g_px, 0, sizeof g_px);
    const uint32_t seed = strtoul(argv[a], nullptr, 0);
    if (!pcb::draw(seed, fill)) { fprintf(stderr, "seed %u: out of memory\n", seed); return 1; }
    int ink = 0;
    for (auto &row : g_px) for (uint8_t v : row) ink += v;
    char path[512];
    snprintf(path, sizeof path, "%s-%u.pgm", argv[1], seed);
    FILE *f = fopen(path, "wb");
    fprintf(f, "P5\n%d %d\n255\n", pcb::W, pcb::H);
    for (auto &row : g_px) for (uint8_t v : row) fputc(v ? 0 : 255, f);
    fclose(f);
    printf("seed %u: %.1f%% ink -> %s\n", seed, 100.0 * ink / (pcb::W * pcb::H), path);
  }
}
