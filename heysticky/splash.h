// Sleep screen: a made-up circuit board (splash_gen.h), a new one each time the Sticky sleeps.
// Drawn once, just before sleeping; nothing redraws it while asleep.
#pragma once
#include "ui.h"
#include <esp_random.h>
#include "splash_gen.h"

// pct < 0: no reading. plugged: show the charging bolt next to the percentage.
inline void draw_splash(int pct, bool plugged) {
  using namespace pcb;
  display.fillScreen(PAPER);
  const uint32_t t0 = millis(), seed = esp_random();
  draw(seed, [](int x, int y, int w, int h, bool ink) { display.fillRect(x, y, w, h, ink ? INK : PAPER); });
  Serial.printf("[splash] board %08lx in %lu ms\n", (unsigned long)seed, (unsigned long)(millis() - t0));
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
