// HeySticky — personal assistant firmware for the reTerminal Sticky. See PLAN.md.
#include <Seeed_GFX.h>
#include "hw.h"
#include "net.h"

Seeed_GFX display(Seeed_Product::reTerminal_Sticky);

#include "screens.h"
#include "power.h"
#include "diag.h"
#include "phone.h"

extern "C" bool verifyRollbackLater() { return true; }  // a new OTA image confirms itself at the end of setup()

void setup() {
  Serial.setRxBufferSize(2048);  // AI Usage readings arrive as one ~400-byte line, maybe during a screen refresh
  Serial.begin(115200);
  diag_begin();  // before anything that can crash: keeps what the black box holds about the last restart
  power_on_check();  // before anything slow: a start by the button needs the top button held 2 s
  while (!Serial && millis() < 3000) delay(10);
  Serial.printf("[power] reset %d, wake %d\n", esp_reset_reason(), esp_sleep_get_wakeup_cause());
  hw_begin();
  g_sound = cfg_get("sound") == "1";  // Settings › Sound, off by default
  g_vol = cfg_get("vol", "2").toInt();  // Settings › Sound › Volume, High by default
  g_vi = cfg_get("lang") == "vi";     // Settings › Language & Font › System Language
  g_sleepMin = cfg_get("sleep_min", "2").toInt();  // Settings › Configuration › Auto-sleep, 0 = Never
  hw_beep();
  if (!display.begin()) Serial.println(display.lastResult().message);
  display.setRotation(1);  // portrait, confirmed upright on the real panel
  display.fillScreen(TFT_WHITE);  // clear any ghost of the previous image before the first draw
  display.refresh();
  sd_mount();   // after display.begin(): the card shares the panel's SPI bus
  tn_begin();   // To-do and Notes: the Sticky's flash, or the card they were moved to
  todo_load();
  diag_log();   // a crash before this restart -> /logs/crash.txt on the flash
  font_apply(cfg_get("font"));  // user font from the card; built-in if it is missing
  const bool joined = net_begin();
  phone_begin();  // To-do / Notes on the phone page
  // Wi-Fi joins in the background; no saved network -> hotspot + 04j, or 00a Get started on a new Sticky
  const bool first = gs_first();  // every start, so a set-up Sticky gets "gs_done" even when Wi-Fi joins
  show(joined ? SCR_HOME : first ? SCR_GSWELCOME : SCR_WEBSETUP);
  ota_mark_good();  // display, touch and SD came up: keep this image (no rollback)
  diag_wdt_begin();  // from here a frozen loop restarts and is logged
}

void loop() {
  static uint32_t batLog = 0;  // battery state on serial every minute
  if (millis() - batLog > 60000 || !batLog) { batLog = millis() | 1; hw_battery_log(); if (g_sleepReport.length()) Serial.println(g_sleepReport); }
  diag_loop();
  net_loop();
  if (ota_loop() && g_screen == SCR_UPDATE) g_redraw = true;
  screens_loop();
  bambu_loop();
  usage_loop();
  phone_loop();
  power_loop();
  delay(5);
}
