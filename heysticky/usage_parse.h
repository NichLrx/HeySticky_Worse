// AI Usage (Figma 10*): HeySticky Helper's JSON -> what the ring screens show, and the words for windows and times.
// No I/O here, so tools/usage_test.cpp checks it on the Mac.
// JSON (helper/heysticky_helper.py): {"v":1,"at":epoch,"mac":"…","claude":{"state":"ok","plan":"Pro","w":[[mins,pct,reset]…]},"codex":{…},"gemini":{"state":"ok","plan":"Pro","w":[…],"w2":[…]}}
#pragma once
#include <cstdio>
#include <cstring>
#include <ctime>
#include <ArduinoJson.h>

enum UsState : uint8_t { US_NONE, US_OK, US_SIGNIN, US_MISSING, US_ERROR };

struct UsWindow { int mins = 0, pct = 0; long reset = 0; };  // reset 0 = the window hasn't started
struct UsProvider { UsState state = US_NONE; char plan[16] = ""; UsWindow w[2], w2[2]; int n = 0, n2 = 0; };  // w2: optional second pool (Gemini's Claude & GPT tab)
struct UsReading { long at = 0; char mac[48] = ""; UsProvider claude, codex, gemini; bool cable = false; };  // cable: the link it came over (set by usage.h)

inline UsState us_state(const char *s) {
  if (!s) return US_NONE;
  if (!strcmp(s, "ok")) return US_OK;
  if (!strcmp(s, "signin")) return US_SIGNIN;
  if (!strcmp(s, "missing")) return US_MISSING;
  return US_ERROR;
}

inline void us_windows(JsonArrayConst arr, UsWindow out[2], int &n) {
  n = 0;
  for (JsonArrayConst w : arr) {
    if (n == 2 || w.size() < 3) break;
    const int pct = w[1] | 0;
    out[n++] = {w[0] | 0, pct < 0 ? 0 : pct > 100 ? 100 : pct, w[2] | 0L};
  }
}

inline void us_provider(JsonObjectConst o, UsProvider &p) {
  p = UsProvider();
  p.state = us_state(o["state"] | (const char *)nullptr);
  snprintf(p.plan, sizeof p.plan, "%s", o["plan"] | "");
  us_windows(o["w"].as<JsonArrayConst>(), p.w, p.n);
  us_windows(o["w2"].as<JsonArrayConst>(), p.w2, p.n2);
  if (p.state == US_OK && !p.n && !p.n2) p.state = US_SIGNIN;  // no figures to show
}

inline bool us_parse(const char *json, UsReading &r) {
  JsonDocument d;
  if (deserializeJson(d, json) || (d["v"] | 0) != 1) return false;
  r = UsReading();
  r.at = d["at"] | 0L;
  snprintf(r.mac, sizeof r.mac, "%s", d["mac"] | "");
  us_provider(d["claude"], r.claude);
  us_provider(d["codex"], r.codex);
  us_provider(d["gemini"], r.gemini);
  return true;
}

// "5-hour", "Weekly", "30-day" (Figma 10, 10a).
inline const char *us_window_name(int mins, bool vi, char *buf, size_t n) {
  if (mins == 10080) return vi ? "Hằng tuần" : "Weekly";
  if (mins >= 1440 && mins % 1440 == 0) snprintf(buf, n, vi ? "%d ngày" : "%d-day", mins / 1440);
  else if (mins >= 60 && mins % 60 == 0) snprintf(buf, n, vi ? "%d giờ" : "%d-hour", mins / 60);
  else snprintf(buf, n, vi ? "%d phút" : "%d-min", mins);
  return buf;
}

// Time to the reset: "38m", "2h 14m", "2d 17h" (VI "38p", "2g 14p", "2n 17g"). Rounded up to the minute.
inline const char *us_left(long secs, bool vi, char *buf, size_t n) {
  const long m = secs <= 0 ? 0 : (secs + 59) / 60;
  if (m < 60) snprintf(buf, n, vi ? "%ldp" : "%ldm", m);
  else if (m < 24 * 60) snprintf(buf, n, vi ? "%ldg %ldp" : "%ldh %ldm", m / 60, m % 60);
  else snprintf(buf, n, vi ? "%ldn %ldg" : "%ldd %ldh", m / 1440, m % 1440 / 60);
  return buf;
}

// The reset as a clock time: "at 4:10 PM" within the next 24 h, else "Sat 7:00 AM" (VI "lúc 4:10 PM", "T7 7:00 AM").
inline const char *us_when(const tm &reset, long secsLeft, bool vi, char *buf, size_t n) {
  static const char *EN[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  static const char *VI[] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};
  const int h = reset.tm_hour % 12 ? reset.tm_hour % 12 : 12;
  const char *ap = reset.tm_hour < 12 ? "AM" : "PM";
  if (secsLeft < 24 * 3600) snprintf(buf, n, vi ? "lúc %d:%02d %s" : "at %d:%02d %s", h, reset.tm_min, ap);
  else snprintf(buf, n, "%s %d:%02d %s", (vi ? VI : EN)[reset.tm_wday], h, reset.tm_min, ap);
  return buf;
}

// "Updated 1 min ago" (VI "Cập nhật 1 phút trước").
inline const char *us_ago(long secs, bool vi, char *buf, size_t n) {
  if (secs < 60) snprintf(buf, n, vi ? "Cập nhật vừa xong" : "Updated just now");
  else if (secs < 3600) snprintf(buf, n, vi ? "Cập nhật %ld phút trước" : "Updated %ld min ago", secs / 60);
  else if (secs < 86400) snprintf(buf, n, vi ? "Cập nhật %ld giờ trước" : "Updated %ld h ago", secs / 3600);
  else snprintf(buf, n, vi ? "Cập nhật %ld ngày trước" : "Updated %ld d ago", secs / 86400);
  return buf;
}

// Pairing line from the helper over USB:
// "HEYSTICKY PAIR <key hex64> <cert sha256 hex64> <port> <host> <ip> <name b64> [<Wi-Fi hardware address>]".
struct UsPairReq { char key[65] = "", fp[65] = "", host[64] = "", ip[16] = "", name64[96] = "", hw[18] = ""; int port = 0; };

inline bool us_hex64(const char *s) {
  if (strlen(s) != 64) return false;
  for (const char *c = s; *c; c++)
    if (!((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'f'))) return false;
  return true;
}

inline bool us_pair_parse(const char *line, UsPairReq &p) {
  p = UsPairReq();
  const int got = sscanf(line, "HEYSTICKY PAIR %64s %64s %d %63s %15s %95s %17s", p.key, p.fp, &p.port, p.host, p.ip, p.name64, p.hw);
  return got >= 6 && us_hex64(p.key) && us_hex64(p.fp) && p.port > 0 && p.port < 65536;  // helpers before 1.4 send no address
}

// "aa:bb:cc:dd:ee:ff" -> 6 bytes ("-" or anything else: false).
inline bool us_hw_parse(const char *s, uint8_t out[6]) {
  unsigned v[6];
  if (strlen(s) != 17 || sscanf(s, "%2x:%2x:%2x:%2x:%2x:%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
  for (int i = 0; i < 6; i++) out[i] = uint8_t(v[i]);
  return true;
}

// ---------- paired Macs: up to US_MACS, flash us_m0..us_m2 (one JSON each), us_sel = the one read over Wi-Fi ----------
constexpr int US_MACS = 3;
struct UsMac { char key[65] = "", fp[65] = "", host[64] = "", ip[16] = "", hw[18] = "", name[72] = ""; int port = 0; long seq = 0; };

inline bool us_used(const UsMac &m) { return us_hex64(m.key) && us_hex64(m.fp); }

// Where a pairing from `host` goes: that Mac's own slot (paired again: a reinstalled helper), else a free one,
// else the Mac paired longest ago (lowest seq).
inline int us_slot_for(const UsMac m[US_MACS], const char *host) {
  int free = -1, oldest = 0;
  for (int i = 0; i < US_MACS; i++) {
    if (!us_used(m[i])) { if (free < 0) free = i; continue; }
    if (host[0] && !strcmp(m[i].host, host)) return i;
    if (m[i].seq < m[oldest].seq) oldest = i;
  }
  return free >= 0 ? free : oldest;
}

inline int us_next_mac(const UsMac m[US_MACS], int cur) {  // 04n2 "Read from" tap: the next paired Mac after cur, round; -1 none
  for (int k = 1; k <= US_MACS; k++) {
    const int i = ((cur + k) % US_MACS + US_MACS) % US_MACS;
    if (us_used(m[i])) return i;
  }
  return -1;
}

inline long us_next_seq(const UsMac m[US_MACS]) {
  long s = 0;
  for (int i = 0; i < US_MACS; i++) if (us_used(m[i]) && m[i].seq > s) s = m[i].seq;
  return s + 1;
}

inline size_t us_mac_json(const UsMac &m, char *out, size_t n) {
  JsonDocument d;
  d["key"] = m.key; d["fp"] = m.fp; d["host"] = m.host; d["ip"] = m.ip; d["hw"] = m.hw; d["name"] = m.name;
  d["port"] = m.port; d["seq"] = m.seq;
  return serializeJson(d, out, n);
}

inline bool us_mac_parse(const char *json, UsMac &m) {  // false (and m empty) for anything that isn't a whole pairing
  m = UsMac();
  JsonDocument d;
  if (!json || !*json || deserializeJson(d, json)) return false;
  snprintf(m.key, sizeof m.key, "%s", d["key"] | "");
  snprintf(m.fp, sizeof m.fp, "%s", d["fp"] | "");
  snprintf(m.host, sizeof m.host, "%s", d["host"] | "");
  snprintf(m.ip, sizeof m.ip, "%s", d["ip"] | "");
  snprintf(m.hw, sizeof m.hw, "%s", d["hw"] | "");
  snprintf(m.name, sizeof m.name, "%s", d["name"] | "");
  if (!m.name[0]) snprintf(m.name, sizeof m.name, "Mac");
  m.port = d["port"] | 0;
  m.seq = d["seq"] | 0L;
  if (us_used(m) && m.port > 0 && m.port < 65536) return true;
  m = UsMac();
  return false;
}

// Cable link (the default). "HEYSTICKY?" gets "HEYSTICKY HELLO <version> <chip id>" (12 hex digits; the helper keeps
// one key per chip ID). Then lines from the helper, each signed with HMAC-SHA256 under the pairing key:
//   "HEYSTICKY WANT? <ip> <hw> <sig of "<ip> <hw>">"   every few seconds: does the Sticky want a reading?
//                                                     ("HEYSTICKY WANT 0 UNKNOWN": not signed with its key)
//   "HEYSTICKY USAGE <sig of json> <json>"            the reading, after the Sticky said "HEYSTICKY WANT 1";
//                                                     the Sticky answers "HEYSTICKY GOT" (or "HEYSTICKY BAD")
struct UsWant { char ip[16] = "", hw[18] = "", sig[65] = "", msg[34] = ""; };

inline bool us_want_parse(const char *line, UsWant &w) {
  w = UsWant();
  if (sscanf(line, "HEYSTICKY WANT? %15s %17s %64s", w.ip, w.hw, w.sig) != 3 || !us_hex64(w.sig)) return false;
  snprintf(w.msg, sizeof w.msg, "%s %s", w.ip, w.hw);
  return true;
}

inline const char *us_usage_json(const char *line, char sig[65]) {  // the JSON in a USAGE line, or nullptr
  if (strncmp(line, "HEYSTICKY USAGE ", 16) || strlen(line) < 16 + 64 + 3 || line[80] != ' ') return nullptr;
  memcpy(sig, line + 16, 64);
  sig[64] = 0;
  return us_hex64(sig) ? line + 81 : nullptr;
}
