// Host check for heysticky/sleeplog.h. Run from the repo root:
//   c++ -std=c++17 -I heysticky tools/sleeplog_test.cpp -o /tmp/sleeplog_test && /tmp/sleeplog_test
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>

// Just enough of Arduino's String for sleeplog.h.
struct String : std::string {
  String() {}
  String(const char *s) : std::string(s) {}
  String(const std::string &s) : std::string(s) {}
  unsigned length() const { return unsigned(size()); }
  String substring(size_t a, size_t b = npos) const { return a >= size() ? "" : String(substr(a, b == npos ? npos : b - a)); }
  bool endsWith(const char *s) const { std::string t(s); return size() >= t.size() && compare(size() - t.size(), t.size(), t) == 0; }
};
inline String operator+(const String &a, const char *b) { return String(static_cast<const std::string &>(a) + b); }

#include "sleeplog.h"

static int lines(const String &f) { int n = 0; for (char c : f) n += c == '\n'; return n; }

int main() {
  // Whole night on battery.
  SleepRec r;
  r.end = 1766063520; r.endAt = "12-18 07:12"; r.startAt = "12-17 21:52";
  r.secs = r.batSecs = 9 * 3600 + 20 * 60;
  r.pct0 = 82; r.pct1 = 79; r.mAh0 = 1180; r.mAh1 = 1168;
  assert(sleep_line(r) == "1766063520 12-18 07:12 slept 9h20m from 12-17 21:52, on battery: 82%>79% 12 mAh 1.3 mA avg");

  // Plugged in partway: the battery part only.
  r.usbLater = true; r.batSecs = 6 * 3600 + 30 * 60; r.pct1 = 80; r.mAh1 = 1172;
  assert(sleep_line(r) == "1766063520 12-18 07:12 slept 9h20m from 12-17 21:52, on battery 6h30m then USB: 82%>80% 8 mAh 1.2 mA avg");

  // Plugged in before the first check: no time on battery measured.
  r.batSecs = 0; r.pct1 = 82; r.mAh1 = 1180;
  assert(sleep_line(r).endsWith("on battery 0s then USB: too short for a figure"));

  // Gauge went up (charged between two checks).
  r.batSecs = 3600; r.mAh1 = 1190; r.pct1 = 83;
  assert(sleep_line(r).endsWith(": 82%>83% charged, no battery figure"));

  // Asleep on USB.
  SleepRec u; u.end = 0; u.secs = 1800; u.usbStart = true;
  assert(sleep_line(u) == "0 ? slept 30m, on USB: no battery figure");

  // Keep: lines from the last 26 h, at least the newest 3.
  const uint32_t now = 1766063520;
  String f;
  for (int h = 48; h >= 0; h -= 6) f = sleep_keep(f, String(std::to_string(now - h * 3600) + " x"), now);
  // 48,42,36,30 dropped; 24,18,12,6,0 kept
  assert(lines(f) == 5);
  assert(f.substr(0, 10) == std::to_string(now - 24 * 3600));
  assert(sleep_last(f) == std::to_string(now) + " x");

  // No clock: only the newest 3.
  String g;
  for (int i = 0; i < 6; i++) g = sleep_keep(g, String("0 n" + std::to_string(i)), 0);
  assert(g == "0 n3\n0 n4\n0 n5\n");

  // Old lines kept as the minimum even when all are old.
  String o = sleep_keep("", "100 a", now);
  o = sleep_keep(o, "200 b", now);
  assert(o == "100 a\n200 b\n");

  // A file without a trailing newline, and the cap.
  assert(sleep_keep("5 a", "6 b", 0) == "5 a\n6 b\n");
  String m;
  for (int i = 0; i < 70; i++) m = sleep_keep(m, String(std::to_string(now) + " m"), now);
  assert(lines(m) == SLEEP_KEEP_MAX);

  assert(sleep_last("") == "");
  assert(sleep_last("a\nb\n") == "b");
  puts("sleeplog ok");
}
