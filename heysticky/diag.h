// Crash and memory log (Figma 04t "Last crash", 06u Download log). A crash saves its reason, code address and call
// chain into memory that survives the restart (RTC_NOINIT); the next start writes one line to /logs/crash.txt
// on the Sticky's flash (report.h formats it). A freeze becomes a crash too: the loop watchdog restarts a loop stuck for LOOP_WDT_S.
// The core dump can't be used: its partition is above 16 MB, which the chip can't map to read back (tested 2026-12-01).
// Decode the addresses with tools/crash.sh <version> <addresses...>.
#pragma once
#include <esp_attr.h>
#include <esp_task_wdt.h>
#include "screens.h"
#include "report.h"

constexpr uint32_t LOOP_WDT_S = 90;  // calibration knob: longest a loop pass may block (a light-sleep tick is up to 61 s)
constexpr int MEM_N = 60;            // minutes of memory samples kept
constexpr uint32_t BB_MAGIC = 0x48534231;
constexpr const char *CRASH_FILE = "/logs/crash.txt";

constexpr const char *SCR_NAME[] = {
    "home", "apps", "apps2", "websetup", "todo", "task", "date", "time", "deltask", "nosd",
    "notes", "note", "delnote", "discard", "tnpop", "sdbad",
    "library", "book", "contents", "bookerr", "rdfont", "rdnosd", "listen", "working", "review", "done", "failed",
    "bambu", "bbwarn", "bblist", "usage", "uspair", "usconfirm", "uswarn",
    "gswelcome", "gslang", "gsscan", "gsdone",
    "settings", "config", "temp", "about", "sdcard", "files", "tnmove", "tnfail", "update",
    "langfont", "syslang", "userfont", "sleep", "sound",
    "bugnew", "buggh", "bugmail", "bugreview"};
static_assert(sizeof SCR_NAME / sizeof SCR_NAME[0] == SCR_BUGREVIEW + 1, "SCR_NAME must follow enum Screen");

struct BlackBox {
  uint32_t magic, up;  // up: seconds since start at the last loop pass
  uint8_t scr;         // the screen open at the last loop pass
  bool crashed;        // the panic handler filled why / pc / bt
  char why[24];
  uint32_t pc, bt[8];
  uint8_t btN;
  uint16_t memAt, memN, mem[MEM_N][4];  // KB each minute: internal free, its lowest, largest block, PSRAM free
};
static RTC_NOINIT_ATTR BlackBox s_bb;
static Crash s_crash;       // the crash found at start, written once the card is up
static bool s_crashNew = false;

static void bb_panic(arduino_panic_info_t *i, void *) {  // runs in the panic handler: no allocation, no locks
  s_bb.crashed = true;
  const char *r = i->reason ? i->reason : "panic";
  size_t n = 0;
  for (; r[n] && n < sizeof s_bb.why - 1; n++) s_bb.why[n] = isalnum(uint8_t(r[n])) ? r[n] : '_';  // one word in the log
  s_bb.why[n] = 0;
  s_bb.pc = uint32_t(i->pc);
  s_bb.btN = 0;
  for (unsigned k = 0; k < i->backtrace_len && k < 8; k++) s_bb.bt[s_bb.btN++] = i->backtrace[k];
}

inline const uint16_t *bb_mem_last() { return s_bb.memN ? s_bb.mem[(s_bb.memAt + MEM_N - 1) % MEM_N] : nullptr; }

// First thing in setup(): keep what the black box holds about a crash, then start a new one.
inline void diag_begin() {
  const esp_reset_reason_t r = esp_reset_reason();
  const char *why = r == ESP_RST_PANIC ? "panic" : r == ESP_RST_TASK_WDT || r == ESP_RST_INT_WDT || r == ESP_RST_WDT ? "watchdog"
                  : r == ESP_RST_BROWNOUT ? "brownout" : r == ESP_RST_CPU_LOCKUP ? "lockup" : nullptr;
  const bool ok = s_bb.magic == BB_MAGIC;
  if (why) {
    s_crashNew = true;
    s_crash.ver = FW_VERSION;
    s_crash.why = r == ESP_RST_PANIC && ok && s_bb.crashed ? String(s_bb.why) : String(why);
    s_crash.scr = ok && s_bb.scr <= SCR_BUGREVIEW ? SCR_NAME[s_bb.scr] : "unknown";
    if (ok) {
      s_crash.up = s_bb.up;
      if (s_bb.crashed) {
        s_crash.pc = s_bb.pc;
        s_crash.btN = min<int>(s_bb.btN, 8);
        memcpy(s_crash.bt, s_bb.bt, sizeof s_crash.bt);
      }
      if (const uint16_t *m = bb_mem_last()) s_crash.heapK = m[0], s_crash.minK = m[1], s_crash.blkK = m[2], s_crash.psramK = m[3];
    }
  }
  memset(&s_bb, 0, sizeof s_bb);
  s_bb.magic = BB_MAGIC;
  set_arduino_panic_handler(bb_panic, nullptr);
}

// After the flash and the clock are up: write the crash found at start, read the newest line.
inline void diag_log() {
  String f;
  if (File r = g_flashOk && LittleFS.exists(CRASH_FILE) ? LittleFS.open(CRASH_FILE) : File()) { f = read_upto(r, 8192); r.close(); }
  if (s_crashNew) {
    const time_t now = time(nullptr);
    s_crash.at = now > 1700000000 ? uint32_t(now) : 0;
    const String line = crash_line(s_crash);
    Serial.printf("[crash] %s\n", line.c_str());
    f = crash_keep(f, line);
    if (g_flashOk) {  // the Sticky's flash: logged with or without a card; crash_keep() holds it to 20 lines
      LittleFS.mkdir("/logs");
      File w = LittleFS.open(CRASH_FILE, FILE_WRITE);
      if (!w || w.print(f) != f.length()) Serial.println("[crash] couldn't write the log");
      if (w) w.close();
    }
  }
  g_lastCrash = crash_last(f);
}

// End of setup(): a loop pass blocked for LOOP_WDT_S (a freeze) panics, so it restarts and is logged.
inline void diag_wdt_begin() {
  const esp_task_wdt_config_t c = {.timeout_ms = LOOP_WDT_S * 1000, .idle_core_mask = 1 << 0, .trigger_panic = true};
  if (esp_task_wdt_reconfigure(&c) != ESP_OK) Serial.println("[crash] watchdog not set");
  enableLoopWDT();
}

// Every loop pass: where the loop is; each minute: a memory sample.
inline void diag_loop() {
  static uint32_t at = 0;
  s_bb.up = millis() / 1000;
  s_bb.scr = g_screen;
  if (at && millis() - at < 60000) return;
  at = millis() | 1;
  uint16_t *m = s_bb.mem[s_bb.memAt];
  m[0] = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
  m[1] = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024;
  m[2] = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024;
  m[3] = min<size_t>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024, 65535);
  s_bb.memAt = (s_bb.memAt + 1) % MEM_N;
  if (s_bb.memN < MEM_N) s_bb.memN++;
  Serial.printf("[mem] heap %uK min %uK blk %uK psram %uK\n", m[0], m[1], m[2], m[3]);
}

// What a report carries now (report.h diag_text): short for the Sticky's QR, full for the phone and the log.
inline String diag_now(bool full) {
  const time_t now = time(nullptr);
  return diag_text(millis() / 1000, heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024,
                   heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024, heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024,
                   heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024, g_lastCrash, now > 0 ? uint32_t(now) : 0, full);
}

// 06u Download log: the diagnostics, every logged crash and the memory samples, as a .txt to attach.
inline String diag_file() {
  String s = "HeySticky log\n\n" + diag_now(true) + "\n\nCrashes (" + CRASH_FILE + ", newest last):\n";
  if (File r = g_flashOk && LittleFS.exists(CRASH_FILE) ? LittleFS.open(CRASH_FILE) : File()) { s += read_upto(r, 8192); r.close(); }
  else s += "none\n";
  s += "\nMemory, one line a minute, oldest first (KB: free, lowest, largest block, PSRAM free):\n";
  for (int i = 0; i < s_bb.memN; i++) {
    const uint16_t *m = s_bb.mem[(s_bb.memAt + MEM_N - s_bb.memN + i) % MEM_N];
    char b[48];
    snprintf(b, sizeof b, "%u %u %u %u\n", m[0], m[1], m[2], m[3]);
    s += b;
  }
  return s;
}
