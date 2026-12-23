// Sleep battery log (power.h): one line per sleep in /logs/sleep.txt, about the last day kept, so a later wake or a
// restart doesn't wipe last night's figure. No I/O here, so tools/sleeplog_test.cpp checks it on the host.
#pragma once
#include <cstdio>
#include <cstdint>
#include <cstdlib>

constexpr const char *SLEEP_FILE = "/logs/sleep.txt";
constexpr uint32_t SLEEP_KEEP_S = 26 * 3600;  // lines newer than this are kept ("the last day or so")
constexpr int SLEEP_KEEP_MIN = 3;             // the newest few are kept whatever their age (or with no clock)
constexpr int SLEEP_KEEP_MAX = 60;            // and never more than this, so the file stays small
constexpr uint32_t CLOCK_OK = 1700000000;     // unix time below this: the clock was never set

// One sleep. The battery figure covers only the part on battery: from falling asleep to the last check (every half
// hour) that saw no USB. Plugged in during the night, it still gives the hours before that.
struct SleepRec {
  uint32_t end = 0;           // unix time of the wake (0: clock unknown)
  const char *endAt = "";     // the same, local, "12-18 07:12" ("" unknown)
  const char *startAt = "";   // falling asleep, local
  uint32_t secs = 0;          // the whole sleep
  bool usbStart = false;      // on USB when it fell asleep: no figure
  bool usbLater = false;      // USB seen at a check or at the wake
  uint32_t batSecs = 0;       // on battery from the start to the last USB-free reading
  int pct0 = 0, pct1 = 0;     // gauge %, asleep and at that last reading
  int mAh0 = 0, mAh1 = 0;     // remaining mAh, the same
};

// "20s", "45m", "3h12m"
inline void sleep_dur(char *b, size_t n, uint32_t s) {
  if (s >= 3600) snprintf(b, n, "%uh%02um", unsigned(s / 3600), unsigned(s % 3600 / 60));
  else if (s >= 60) snprintf(b, n, "%um", unsigned(s / 60));
  else snprintf(b, n, "%us", unsigned(s));
}

// "1766063520 12-18 07:12 slept 9h20m from 12-17 21:52, on battery: 82%>79% 12 mAh 1.3 mA avg"
// "... on battery 6h30m then USB: 82%>80% 8 mAh 1.2 mA avg" / "... on USB: no battery figure"
inline String sleep_line(const SleepRec &r) {
  char d[16], bd[16], b[200];
  sleep_dur(d, sizeof d, r.secs);
  int n = snprintf(b, sizeof b, "%u %s slept %s", unsigned(r.end), *r.endAt ? r.endAt : "?", d);
  if (*r.startAt) n += snprintf(b + n, sizeof b - n, " from %s", r.startAt);
  if (r.usbStart) { snprintf(b + n, sizeof b - n, ", on USB: no battery figure"); return String(b); }
  if (r.usbLater) { sleep_dur(bd, sizeof bd, r.batSecs); n += snprintf(b + n, sizeof b - n, ", on battery %s then USB", bd); }
  else n += snprintf(b + n, sizeof b - n, ", on battery");
  const int used = r.mAh0 - r.mAh1;
  if (used < 0) snprintf(b + n, sizeof b - n, ": %d%%>%d%% charged, no battery figure", r.pct0, r.pct1);
  else if (r.batSecs < 60) snprintf(b + n, sizeof b - n, ": too short for a figure");
  else snprintf(b + n, sizeof b - n, ": %d%%>%d%% %d mAh %.1f mA avg", r.pct0, r.pct1, used, used * 3600.0 / r.batSecs);
  return String(b);
}

// The file with line added at the end. Kept: the newest SLEEP_KEEP_MIN, and any line from the last SLEEP_KEEP_S
// (when now and the line's time are both known); at most SLEEP_KEEP_MAX. Oldest first.
inline String sleep_keep(const String &file, const String &line, uint32_t now) {
  String all = file;
  if (all.length() && !all.endsWith("\n")) all += "\n";
  all += line + "\n";
  // Walk back from the end; the first line too old (past the minimum) cuts it and everything before.
  int kept = 0;
  int cut = int(all.length()) - 1;  // index of the '\n' ending the last line
  while (cut > 0) {
    int prev = cut - 1;
    while (prev >= 0 && all[prev] != '\n') prev--;  // start of this line is prev + 1
    const String l = all.substring(prev + 1, cut);
    const uint32_t t = uint32_t(atol(l.c_str()));
    const bool recent = now >= CLOCK_OK && t >= CLOCK_OK && now - t <= SLEEP_KEEP_S;
    if (kept >= SLEEP_KEEP_MAX || (kept >= SLEEP_KEEP_MIN && !recent)) return all.substring(cut + 1);
    kept++;
    cut = prev;
  }
  return all;
}

inline String sleep_last(const String &file) {  // the newest line, "" if none
  int e = int(file.length());
  while (e > 0 && (file[e - 1] == '\n' || file[e - 1] == '\r')) e--;
  int a = e;
  while (a > 0 && file[a - 1] != '\n') a--;
  return file.substring(a, e);
}
