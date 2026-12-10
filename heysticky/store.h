// HeySticky settings in device flash (Preferences / NVS). Keys: PLAN.md §8.
// Never in source, never in the .bin.
#pragma once
#include <LittleFS.h>
#include <Preferences.h>

inline String cfg_get(const char *key, const char *def = "") {
  Preferences p;
  p.begin("heysticky", true);
  String v = p.isKey(key) ? p.getString(key, def) : String(def);
  p.end();
  return v;
}

inline void cfg_set(const char *key, const String &value) {
  Preferences p;
  p.begin("heysticky", false);
  p.putString(key, value);
  p.end();
}

inline void cfg_del(const char *key) {
  Preferences p;
  p.begin("heysticky", false);
  if (p.isKey(key)) p.remove(key);
  p.end();
}

// ---------- On-Sticky files: LittleFS on the 6.75 MB "spiffs" partition (0x1910000, above 16 MB) ----------
// To-do, Notes, AI note instructions and the crash log live here unless the owner moves To-do and Notes to the card.
inline bool g_flashOk = false;

// Formats only the very first time (NVS "fs_fmt" unset). A later mount failure is reported, never formatted over:
// that would wipe the owner's to-dos and notes.
inline bool flash_mount() {
  if (g_flashOk) return true;
  if (LittleFS.begin(false, "/flash", 10, "spiffs")) return g_flashOk = true;
  if (cfg_get("fs_fmt") == "1") { Serial.println("[flash] mount failed"); return false; }
  Serial.println("[flash] first use: formatting");
  if (!LittleFS.begin(true, "/flash", 10, "spiffs")) { Serial.println("[flash] format failed"); return false; }
  cfg_set("fs_fmt", "1");
  return g_flashOk = true;
}
