// TASK-11 Power. Auto-sleep (04l): idle -> Home with the moon (01b/01d), then light sleep.
// Asleep: Wi-Fi and touch off, CPU at 80 MHz, nothing redraws the screen. Only the top button wakes it (to Home); a timer wakes it
// briefly every half hour to check the battery. No clock, weather or Wi-Fi while asleep. Awake, Wi-Fi is on demand (net.h).
#pragma once
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <esp_sntp.h>
#include <driver/rtc_io.h>
#include "screens.h"
#include "splash.h"
#include "sleeplog.h"

constexpr uint32_t WIFI_KEEP_MS = 60 * 1000;  // Wi-Fi stays on this long after the last use
inline String g_sleepReport;  // last sleep's battery use, repeated in the minute log (read it after plugging USB back in)

// ---------- sleep log (sleeplog.h): /logs/sleep.txt, one line per sleep, about the last day ----------
inline void local_stamp(char *b, size_t n, time_t t) {  // "12-18 07:12", "" when the clock was never set
  struct tm tm;
  if (t < time_t(CLOCK_OK) || !localtime_r(&t, &tm)) { *b = 0; return; }
  strftime(b, n, "%m-%d %H:%M", &tm);
}
inline String sleeplog_read() {
  String f;
  if (File r = g_sdOk ? SD.open(SLEEP_FILE) : File()) { f = read_upto(r, 16384); r.close(); }
  return f;
}
// At start (after the card and the clock): every kept line on serial, the newest repeated each minute.
inline void sleeplog_begin() {
  const String f = sleeplog_read();
  for (int a = 0; a < int(f.length());) {
    int e = f.indexOf('\n', a);
    if (e < 0) e = f.length();
    if (e > a) Serial.printf("[sleeplog] %s\n", f.substring(a, e).c_str());
    a = e + 1;
  }
  const String last = sleep_last(f);
  if (last.length()) g_sleepReport = "[sleep] last: " + last;
}
inline void sleeplog_add(const String &line) {
  if (!g_sdOk) { Serial.println("[sleeplog] no card, not saved"); return; }
  const String f = sleep_keep(sleeplog_read(), line, uint32_t(time(nullptr)));
  SD.mkdir("/logs");
  File w = SD.open(SLEEP_FILE, FILE_WRITE);
  if (!w || w.print(f) != f.length()) Serial.println("[sleeplog] couldn't write the card");
  if (w) w.close();
}

constexpr uint32_t WEB_IDLE_MS = 5UL * 60 * 1000;  // Web setup turns off after this long with no phone page request and no touch

inline bool may_sleep() {
  if (!g_sleepMin || g_webOn || g_ota == OTA_CHECKING || g_ota == OTA_INSTALLING) return false;
  if (g_screen == SCR_LISTEN || g_screen == SCR_WORKING) return false;  // they end by themselves
  if (g_screen == SCR_BAMBU || g_screen == SCR_BBWARN) return false;  // Bambu Lab stays live (09a warns on battery)
  if (g_screen == SCR_USPAIR || g_screen == SCR_USCONFIRM) return false;  // asleep, the Sticky can't hear the helper on USB
  // AI Usage stays live (10f warns on battery in Wi-Fi mode); in cable mode on battery nothing can update, so it sleeps.
  if ((g_screen == SCR_USAGE && (g_plugged || us_wifi())) || g_screen == SCR_USWARN) return false;
  return millis() - g_lastInput >= g_sleepMin * 60000UL;
}

// Manual sleep (double-press on the top button). Auto-sleep's "stays live" screens (Bambu Lab, AI Usage) and Auto-sleep Off
// do not block it, but anything that must not be cut off does: updates, web setup, listening, the AI job, USB pairing.
inline bool may_sleep_manual() {
  if (g_webOn || g_ota == OTA_CHECKING || g_ota == OTA_INSTALLING) return false;
  if (g_screen == SCR_LISTEN || g_screen == SCR_WORKING) return false;
  if (g_screen == SCR_USPAIR || g_screen == SCR_USCONFIRM) return false;
  return true;
}

// Editors sleep on their own screen (no Home, no moon): light sleep keeps the typing, the top button comes back to it.
// A book page (07d) sleeps on the page too, with the moon in its status bar.
inline bool editor_screen() {
  return g_screen == SCR_TASK || g_screen == SCR_DATE || g_screen == SCR_TIME || g_screen == SCR_DISCARD || g_screen == SCR_BOOK;
}

inline void touch_power(bool on) {
  g_touchOff = !on;
  for (uint32_t t0 = millis(); g_touchParked == on && millis() - t0 < 1000;) delay(10);
  xQueueReset(g_touchQ);
}

inline bool top_pressed() { return digitalRead(PIN_BTN_TOP) != g_btn[0].idle; }

// Wi-Fi on demand: on while web setup, an update, listening or the AI job need it, and for WIFI_KEEP_MS after; off otherwise
// (the radio is the biggest drain when awake). Called every loop pass.
inline bool wifi_busy() {
  return g_webOn || g_ota == OTA_CHECKING || g_ota == OTA_INSTALLING || g_screen == SCR_UPDATE || g_screen == SCR_LISTEN || g_screen == SCR_WORKING;
}
inline void wifi_manage() {
  if (wifi_busy()) g_wifiUseAt = millis();
  g_wifiWanted = !g_asleep && millis() - g_wifiUseAt < WIFI_KEEP_MS;
  if (g_wifiWanted) wifi_radio_on();
  else if (!g_webOn && WiFi.getMode() != WIFI_OFF) { Serial.println("[net] Wi-Fi off (idle)"); wifi_off(); }
}
inline bool g_tzCheck = true;  // once per start and per wake: is the time zone (DST) stale? Then Wi-Fi comes on for a moment

// Awake: 240 MHz while something is happening, 80 MHz once it sits idle (roughly half the current). A touch or a
// button press brings 240 back at once; a page turn or redraw in the first moments after it runs at full speed.
constexpr uint32_t CPU_IDLE_MS = 5000;  // calibration knob: idle this long before slowing down
inline bool cpu_busy() {
  return wifi_busy() || g_screen == SCR_LISTEN || g_screen == SCR_WORKING || g_screen == SCR_BOOK ||
         g_screen == SCR_LIBRARY || g_screen == SCR_CONTENTS || millis() - g_lastInput < CPU_IDLE_MS;
}
inline void cpu_manage() {
  const uint32_t want = cpu_busy() ? 240 : 80;
  if (getCpuFrequencyMhz() != want) { setCpuFrequencyMhz(want); Serial.printf("[cpu] %lu MHz\n", (unsigned long)want); }
}

constexpr uint64_t SLEEP_CHECK_US = 30ULL * 60 * 1000000;  // asleep: a short wake this often, to check the battery (nothing is redrawn)

constexpr uint32_t SLEEP_OFF_MS = 24UL * 3600 * 1000;  // calibration knob: asleep this long on battery, it turns itself off (2 s top hold to turn on)

// ---------- shutdown (01e Turned off / 01f Battery empty), like Seeed's: hold UP + DOWN, or battery empty ----------
constexpr uint32_t OFF_HOLD_MS = 3000;
constexpr int BATTERY_EMPTY_PCT = 3;  // calibration knob: gauge % at which it turns itself off (on battery only)

constexpr uint32_t ON_HOLD_MS = 2000;  // calibration knob: top-button hold (from boot) that turns it on
constexpr int OFF_LOW_PINS[] = {PIN_CHG_EN, PIN_TP_EN, PIN_TP_INT, PIN_TP_RST, PIN_TP_SDA, PIN_TP_SCL};

// Off, no screen change. On battery the power goes here. On USB it can't, so deep sleep instead: touch pins and
// CHG_EN (low = keeps charging) held low, woken by the top button, then power_on_check() wants the 2 s hold.
[[noreturn]] inline void power_cut() {
  Serial.flush();
  pinMode(PIN_POWER_HOLD, OUTPUT);
  digitalWrite(PIN_POWER_HOLD, LOW);
  delay(1000);
  Serial.println("[power] on USB: deep sleep until the top button");
  Serial.flush();
  for (const int p : OFF_LOW_PINS) { pinMode(p, OUTPUT); digitalWrite(p, LOW); gpio_hold_en(gpio_num_t(p)); }
  gpio_deep_sleep_hold_en();
  const gpio_num_t top = gpio_num_t(PIN_BTN_TOP);
  rtc_gpio_pullup_en(top);
  rtc_gpio_pulldown_dis(top);
  esp_sleep_enable_ext0_wakeup(top, 0);
  esp_deep_sleep_start();
}

// First thing in setup(). Started by the button (on battery, or woken from USB off): only a 2 s top hold
// turns it on; a tap, a touch or another button goes straight back off. USB plug-in, reset, flashing: on.
inline void power_on_check() {
  for (const int p : OFF_LOW_PINS) gpio_hold_dis(gpio_num_t(p));
  pinMode(PIN_POWER_HOLD, OUTPUT);
  digitalWrite(PIN_POWER_HOLD, HIGH);
  rtc_gpio_deinit(gpio_num_t(PIN_BTN_TOP));
  pinMode(PIN_BTN_TOP, INPUT_PULLUP);
  pinMode(PIN_USB_PRESENT, INPUT);
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT0 &&
      !(esp_reset_reason() == ESP_RST_POWERON && !digitalRead(PIN_USB_PRESENT))) return;
  while (millis() < ON_HOLD_MS) { if (digitalRead(PIN_BTN_TOP)) power_cut(); delay(10); }
  g_vol = cfg_get("vol", "2").toInt();  // setup() has not loaded it yet
  hw_tune(TUNE_ON);
  while (!digitalRead(PIN_BTN_TOP) && millis() < ON_HOLD_MS + 3000) delay(10);  // this hold only turns it on
}

// The message stays on the e-paper after the power is cut.
[[noreturn]] inline void power_off(bool empty, bool longSleep = false) {
  Serial.printf("[power] off: %s\n", empty ? "battery empty" : longSleep ? "long sleep" : "UP+DOWN held");
  if (!longSleep) hw_tune(TUNE_OFF);  // nobody is there to hear it
  display.fillScreen(PAPER);
  ui_icon(empty ? ICON_BAT_EMPTY96 : ICON_POWER96, 192, 232);
  ui_text(F_X40, empty ? TR("Battery empty", "Hết pin") : TR("Turned off", "Đã tắt"), W / 2, 360, 52, AL_CENTER);
  ui_text(F_R30, empty ? TR("Charge the Sticky", "Sạc Sticky") : TR("Hold the top button", "Giữ nút trên"), W / 2, 428, 40, AL_CENTER);
  ui_text(F_R30, empty ? TR("to turn it on.", "để bật lại.") : TR("to turn on.", "để bật."), W / 2, 468, 40, AL_CENTER);
  ui_full();
  touch_power(false);
  wifi_off();
  power_cut();
}

// Call about once a minute: two low readings in a row, on battery.
inline bool battery_empty() {
  static int low = 0;
  Battery b;
  if (!hw_battery_read(b) || b.usb || b.percent > BATTERY_EMPTY_PCT) { low = 0; return false; }
  Serial.printf("[power] battery low %d%% %d mV (%d)\n", b.percent, b.mV, low + 1);
  return ++low >= 2;
}

inline void power_sleep() {
  Battery b0;
  hw_battery_read(b0);
  const uint32_t t0 = millis();
  char startAt[16];
  local_stamp(startAt, sizeof startAt, time(nullptr));
  Battery bLast = b0;        // the last reading on battery (USB not seen yet), for the log
  uint32_t lastAt = t0;
  bool sawUsb = b0.usb;
  Serial.printf("[sleep] in after %d min idle\n", g_sleepMin);
  const bool stay = editor_screen();
  const bool mayOff = !stay || g_screen == SCR_BOOK;  // never with typing that isn't saved yet
  g_asleep = true;
  if (!stay) {  // the board drawing, one full refresh; nothing redraws it until the top button wakes the Sticky
    const int pct = ui_battery_pct();
    draw_splash(pct, g_plugged);
    ui_full();
  }
  else if (g_screen == SCR_BOOK) { g_menu = false; show(SCR_BOOK); }  // the page stays, with the moon
  touch_power(false);
  wifi_off();
  // The microSD card draws about as much as the sleeping chip: its power goes off, except under an open book
  // (the Reader keeps the book's file open).
  const bool sdOff = g_sdOk && g_screen != SCR_BOOK;
  if (sdOff) sd_power_off();
  const auto logSleep = [&] {  // the card back on, then this sleep's line; at the wake or before turning off
    if (sdOff) sd_mount();  // (and g_sdOk, before Home counts the to-dos)
    hw_rtc_to_clock();  // light sleep's own clock drifts: take the RTC's time again
    Battery b1;
    if (hw_battery_read(b1) && !sawUsb) {
      if (b1.usb) sawUsb = true;
      else bLast = b1, lastAt = millis();
    }
    char endAt[16];
    const time_t now = time(nullptr);
    local_stamp(endAt, sizeof endAt, now);
    SleepRec r;
    r.end = now >= time_t(CLOCK_OK) ? uint32_t(now) : 0;
    r.endAt = endAt;
    r.startAt = startAt;
    r.secs = (millis() - t0) / 1000;
    r.usbStart = b0.usb;
    r.usbLater = sawUsb && !b0.usb;
    r.batSecs = (lastAt - t0) / 1000;
    r.pct0 = b0.percent, r.pct1 = bLast.percent, r.mAh0 = b0.mAh, r.mAh1 = bLast.mAh;
    const String line = sleep_line(r);
    g_sleepReport = "[sleep] last: " + line;
    Serial.println(g_sleepReport);
    sleeplog_add(line);
  };
  setCpuFrequencyMhz(80);
  // Keep these pins as they are while asleep (power hold above all: low = the Sticky turns off on battery).
  for (const int p : {PIN_POWER_HOLD, PIN_CHG_EN, PIN_TP_EN, PIN_BTN_TOP, PIN_SD_EN, PIN_SD_CS, PIN_MIC_PWR, PIN_MIC_CLK, PIN_MIC_DATA}) hw_sleep_keep(p);
  for (const int p : TP_LINES) hw_sleep_keep(p);  // as hw_touch_park() left them
  // Card off: its SPI lines (shared with the panel, which is in deep sleep) must not feed it, and the card-detect
  // switch, closed with a card in, must not drain a pull-up.
  for (const int p : {PIN_SPI_MISO, PIN_SPI_SCK, PIN_SPI_MOSI}) { if (sdOff) hw_sleep_park(p, GPIO_PULLDOWN_ONLY); else hw_sleep_keep(p); }
  if (sdOff) hw_sleep_park(PIN_SD_DETECT, GPIO_FLOATING); else hw_sleep_keep(PIN_SD_DETECT);
  gpio_wakeup_enable(gpio_num_t(PIN_BTN_TOP), g_btn[0].idle ? GPIO_INTR_LOW_LEVEL : GPIO_INTR_HIGH_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  // Only the top button wakes it fully. The timer wakes the CPU for a moment: battery check, then back to sleep.
  uint32_t offFrom = t0;  // on battery and asleep since
  while (!top_pressed()) {
    Battery bc;
    const bool ok = hw_battery_read(bc), usb = ok && bc.usb;
    if (usb) sawUsb = true, offFrom = millis();
    else if (ok && !sawUsb) bLast = bc, lastAt = millis();
    // The USB bridge chip has no power on battery: the serial lines must not feed it.
    for (const int p : {PIN_UART_TX, PIN_UART_RX}) { if (usb) hw_sleep_keep(p); else hw_sleep_park(p, GPIO_PULLDOWN_ONLY); }
    if (battery_empty()) { logSleep(); power_off(true); }
    if (mayOff && millis() - offFrom >= SLEEP_OFF_MS) { logSleep(); power_off(false, true); }
    Serial.println("[sleep] check");
    Serial.flush();
    esp_sleep_enable_timer_wakeup(SLEEP_CHECK_US);
    esp_task_wdt_reset();
    esp_light_sleep_start();
    esp_task_wdt_reset();  // loop watchdog (diag.h): asleep for hours inside one loop pass
  }
  gpio_wakeup_disable(gpio_num_t(PIN_BTN_TOP));
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  setCpuFrequencyMhz(240);
  logSleep();
  for (const uint32_t t = millis(); top_pressed() && millis() - t < 3000;) delay(10);  // this press only wakes
  g_btn[0].down = false;
  g_topTap = g_topSecond = false;  // the wake press is not the first tap of a double-press
  g_tzCheck = true;  // Wi-Fi stays off until something needs it
  touch_power(true);
  g_asleep = false;
  g_lastInput = millis();
  if (!stay) show(SCR_HOME);
  else if (g_screen == SCR_BOOK) show(SCR_BOOK);  // moon gone
}

inline void power_loop() {
  static uint32_t both = 0, batAt = 0;  // UP + DOWN held since (0 = not held); last battery check
  const bool held = digitalRead(PIN_BTN_UP) != g_btn[1].idle && digitalRead(PIN_BTN_DOWN) != g_btn[2].idle;
  if (!held) both = 0;
  else if (!both) both = millis() | 1;
  else if (millis() - both >= OFF_HOLD_MS) power_off(false);
  wifi_manage();
  cpu_manage();
  if (g_tzCheck && !g_asleep && millis() > 5000) { g_tzCheck = false; if (tz_due() && g_wifiOn && g_wifi.count) wifi_want(); }
  if (millis() - batAt >= 60000 && g_ota != OTA_INSTALLING) { batAt = millis(); if (battery_empty()) power_off(true); }
  if (g_webOn && millis() - g_webSeen >= WEB_IDLE_MS && millis() - g_lastInput >= WEB_IDLE_MS) {  // phone gone: web setup off (either mode)
    Serial.println("[net] no phone for 5 min");
    net_web(false);
    if (g_screen == SCR_WEBSETUP) g_redraw = true;
  }
  if (g_sleepNow) {
    g_sleepNow = false;
    if (may_sleep_manual()) power_sleep();
    else hw_beep(BEEP_MS, 1200);  // not now (update, listening, ...): low beep
  } else if (may_sleep()) power_sleep();
}
