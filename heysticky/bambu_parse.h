// Bambu Lab Monitor (09*): Bambu cloud MQTT reports -> what the screen shows, plus the sign-in reply.
// No I/O here, so tools/bambu_test.cpp checks it on the Mac. Field names follow ha-bambulab (pybambu models.py).
// Reports are partial: a key that is missing keeps its last value, so merge every message into one state.
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <algorithm>
#include <string>
#include <vector>
#include <ArduinoJson.h>
#include "lang.h"

constexpr int BAMBU_NONE = -999;  // a temperature not reported yet

struct BambuTray {
  int remain = -1;     // percent left, -1 = unknown (no Bambu RFID, or "Update remaining filament" off)
  char type[10] = "";  // "PLA", "PETG"…; "" = empty slot
};

constexpr size_t BAMBU_HMS_MAX = 64;  // only a guard against a broken report: a printer has a handful at most
struct BambuState {
  char state[10] = "";  // print.gcode_state: IDLE PREPARE SLICING RUNNING PAUSE FINISH FAILED (INIT, OFFLINE)
  int stage = -1;       // print.stg_cur, the step while preparing or paused
  int percent = -1, minutes = -1, layer = -1, layers = -1;
  int nozzle = BAMBU_NONE, nozzleT = 0, bed = BAMBU_NONE, bedT = 0, chamber = BAMBU_NONE;
  char job[64] = "";    // subtask_name
  char task[24] = "";   // task_id: a new one means a new picture
  int amsTemp = BAMBU_NONE, amsHum = -1;  // °C; percent (-1 = this AMS only reports a 1-5 level)
  bool ams = false;     // an AMS reported
  int slot = -1;        // AMS 0 slot feeding the nozzle, -1 none / external spool / another AMS
  BambuTray tray[4];
  int air = -1;         // print.device.airduct.modeCur: 0 cooling, 1 heating (P2S, H2 series)
  uint32_t err = 0;     // print.print_error, 0 = none (0x07008006 is "0700_8006")
  struct Hms { uint32_t attr, code; };
  std::vector<Hms> hms;  // print.hms: every active warning the printer reports (it sends the whole list)
};

// Numbers come as numbers or strings ("humidity": "4", "temp": "26.3").
inline bool bambu_num(JsonVariantConst v, double &out) {
  if (v.is<double>() || v.is<long>()) { out = v.as<double>(); return true; }
  if (v.is<const char *>()) {
    const char *s = v.as<const char *>();
    char *end = nullptr;
    out = strtod(s, &end);
    return end && end != s;
  }
  return false;
}
inline void bambu_int(JsonVariantConst v, int &out) { double d; if (bambu_num(v, d)) out = int(lround(d)); }
inline void bambu_str(JsonVariantConst v, char *out, size_t n) {
  if (!v.is<const char *>()) return;
  snprintf(out, n, "%s", v.as<const char *>());
}
// New firmware packs current | target << 16 into one number.
inline void bambu_packed(JsonVariantConst v, int &cur, int &target) {
  double d;
  if (!bambu_num(v, d)) return;
  const long p = long(d);
  cur = int(p & 0xFFFF);
  target = int((p >> 16) & 0xFFFF);
}

// One "print" object from device/<serial>/report.
inline void bambu_merge(BambuState &s, JsonObjectConst p) {
  bambu_str(p["gcode_state"], s.state, sizeof s.state);
  bambu_int(p["stg_cur"], s.stage);
  bambu_int(p["mc_percent"], s.percent);
  bambu_int(p["mc_remaining_time"], s.minutes);
  bambu_int(p["layer_num"], s.layer);
  bambu_int(p["total_layer_num"], s.layers);
  bambu_str(p["subtask_name"], s.job, sizeof s.job);
  bambu_str(p["task_id"], s.task, sizeof s.task);

  JsonObjectConst dev = p["device"];
  int unused;
  // Nozzle: device.extruder.info[id 0].temp (packed), else nozzle_temper / nozzle_target_temper.
  bool nozzle = false;
  for (JsonObjectConst e : dev["extruder"]["info"].as<JsonArrayConst>())
    if (e["id"].as<int>() == 0 && !e["temp"].isNull()) { bambu_packed(e["temp"], s.nozzle, s.nozzleT); nozzle = true; }
  if (!nozzle) { bambu_int(p["nozzle_temper"], s.nozzle); bambu_int(p["nozzle_target_temper"], s.nozzleT); }
  if (!dev["bed"]["info"]["temp"].isNull()) bambu_packed(dev["bed"]["info"]["temp"], s.bed, s.bedT);
  else { bambu_int(p["bed_temper"], s.bed); bambu_int(p["bed_target_temper"], s.bedT); }
  if (!dev["ctc"]["info"]["temp"].isNull()) bambu_packed(dev["ctc"]["info"]["temp"], s.chamber, unused);
  else bambu_int(p["chamber_temper"], s.chamber);
  bambu_int(dev["airduct"]["modeCur"], s.air);

  double n;
  if (bambu_num(p["print_error"], n)) s.err = uint32_t(n);
  if (p["hms"].is<JsonArrayConst>()) {
    s.hms.clear();
    for (JsonObjectConst h : p["hms"].as<JsonArrayConst>()) {
      double a, c;
      if (s.hms.size() == BAMBU_HMS_MAX || !bambu_num(h["attr"], a) || !bambu_num(h["code"], c)) continue;
      if (uint32_t(a) == 0x0C000300 && uint32_t(c) == 0x0003000B) continue;  // "Inspecting the first layer": progress
      s.hms.push_back({uint32_t(a), uint32_t(c)});
    }
  }

  JsonObjectConst ams = p["ams"];
  JsonObjectConst a0 = ams["ams"][0];
  if (!a0.isNull()) {
    s.ams = true;
    double t;
    if (bambu_num(a0["temp"], t) && t > 0) s.amsTemp = int(lround(t));
    bambu_int(a0["humidity_raw"], s.amsHum);
    for (JsonObjectConst tr : a0["tray"].as<JsonArrayConst>()) {
      int id = -1;
      bambu_int(tr["id"], id);
      if (id < 0 || id > 3) continue;
      BambuTray &b = s.tray[id];
      if (tr.size() <= 1) { b = BambuTray(); continue; }  // {"id":"2"} alone = nothing loaded
      bambu_int(tr["remain"], b.remain);
      bambu_str(tr["tray_type"], b.type, sizeof b.type);
    }
  }
  if (!ams["tray_now"].isNull()) {
    int n = 255;
    bambu_int(ams["tray_now"], n);
    s.slot = n < 4 ? n : -1;  // 0-3 AMS 0; 4-15 other AMS units; 254 external spool; 255 none
  }
}

// ---------- what the screen says ----------
inline bool bambu_is(const BambuState &s, const char *st) { return strcmp(s.state, st) == 0; }

// The pill (top right). "" before the first report.
inline const char *bambu_label(const BambuState &s) {
  if (bambu_is(s, "IDLE")) return TR("Idle", "Đang chờ");
  if (bambu_is(s, "PREPARE")) return TR("Preparing", "Chuẩn bị");
  if (bambu_is(s, "SLICING")) return TR("Slicing", "Cắt lớp");
  if (bambu_is(s, "RUNNING")) return TR("Printing", "Đang in");
  if (bambu_is(s, "PAUSE")) return TR("Paused", "Tạm dừng");
  if (bambu_is(s, "FINISH")) return TR("Finished", "Đã xong");
  if (bambu_is(s, "FAILED")) return TR("Failed", "Lỗi");
  if (bambu_is(s, "OFFLINE")) return TR("Offline", "Ngoại tuyến");
  return TR("Connecting", "Đang kết nối");
}

// The print layout (picture, percent, bar) or the "Not printing" layout.
inline bool bambu_printing(const BambuState &s) {
  return bambu_is(s, "RUNNING") || bambu_is(s, "PREPARE") || bambu_is(s, "PAUSE") || bambu_is(s, "SLICING") ||
         bambu_is(s, "FINISH") || bambu_is(s, "FAILED");
}

// print.stg_cur names for the steps worth showing (ha-bambulab CURRENT_STAGE_IDS); "" = show the file name.
inline const char *bambu_stage(int id) {
  switch (id) {
    case 1: return TR("Auto bed leveling", "Tự cân bàn");
    case 2: return TR("Preheating bed", "Làm nóng bàn in");
    case 3: return TR("Vibration compensation", "Bù rung");
    case 4: return TR("Changing filament", "Đổi sợi nhựa");
    case 6: return TR("Paused: filament ran out", "Dừng: hết sợi");
    case 7: return TR("Heating nozzle", "Làm nóng đầu phun");
    case 8: return TR("Calibrating extrusion", "Hiệu chỉnh đùn");
    case 9: return TR("Scanning bed", "Quét mặt bàn");
    case 10: return TR("Checking first layer", "Kiểm tra lớp đầu");
    case 11: return TR("Identifying plate", "Nhận diện bàn in");
    case 13: return TR("Homing", "Về gốc");
    case 14: return TR("Cleaning nozzle", "Làm sạch đầu phun");
    case 16: return TR("Paused by you", "Bạn đã tạm dừng");
    case 17: return TR("Paused: front cover", "Dừng: nắp trước");
    case 20: return TR("Paused: nozzle temperature", "Dừng: nhiệt đầu phun");
    case 21: return TR("Paused: bed temperature", "Dừng: nhiệt bàn in");
    case 22: return TR("Unloading filament", "Rút sợi nhựa");
    case 24: return TR("Loading filament", "Nạp sợi nhựa");
    case 26: return TR("Paused: AMS lost", "Dừng: mất AMS");
    case 29: return TR("Cooling chamber", "Làm mát buồng in");
    case 34: return TR("Paused: first layer error", "Dừng: lỗi lớp đầu");
    case 35: return TR("Paused: nozzle clog", "Dừng: tắc đầu phun");
    case 49: return TR("Heating chamber", "Làm nóng buồng in");
    case 54: return TR("Waiting for bed temperature", "Chờ nhiệt bàn in");
    case 77: return TR("Preparing AMS", "Chuẩn bị AMS");
    default: return "";
  }
}

// The line under the percent: the step while preparing or paused, otherwise the file name.
inline std::string bambu_detail(const BambuState &s) {
  if (bambu_is(s, "PREPARE") || bambu_is(s, "PAUSE")) {
    const char *st = bambu_stage(s.stage);
    if (*st) return st;
  }
  return s.job;
}

// "1h 52m" / "1g 52p"; under an hour "52m".
inline std::string bambu_duration(int minutes) {
  if (minutes < 0) return "--";
  char b[24];
  if (minutes < 60) snprintf(b, sizeof b, "%d%s", minutes, TR("m", "p"));
  else snprintf(b, sizeof b, "%d%s %d%s", minutes / 60, TR("h", "g"), minutes % 60, TR("m", "p"));
  return b;
}

// ---------- warnings and errors ----------
// print_error (what paused or stopped the print) wins; otherwise the worst HMS entry. The HMS severity is the
// code's top half: 1 fatal, 2 serious = error; 3 common, 4 info = warning.
enum BambuLevel : uint8_t { BB_OK, BB_WARN, BB_ERROR };
struct BambuAlert {
  BambuLevel level = BB_OK;
  uint32_t err = 0;   // the print_error, 0 for an HMS entry
  char code[20] = ""; // "0300_400C" or "0300_0100_0001_0007", as Bambu Handy and the wiki show it
};
// Every alert the printer reports, print_error first, then the HMS list in order.
template <class F> inline void bambu_each(const BambuState &s, F f) {
  if (s.err) {
    BambuAlert a;
    a.level = BB_ERROR;
    a.err = s.err;
    snprintf(a.code, sizeof a.code, "%04X_%04X", unsigned(s.err >> 16), unsigned(s.err & 0xFFFF));
    f(a, 0);
  }
  for (const BambuState::Hms &h : s.hms) {
    const uint32_t at = h.attr, c = h.code;
    int sev = int(c >> 16);
    if (sev < 1 || sev > 4) sev = 3;
    BambuAlert a;
    a.level = sev <= 2 ? BB_ERROR : BB_WARN;
    snprintf(a.code, sizeof a.code, "%04X_%04X_%04X_%04X", unsigned(at >> 16), unsigned(at & 0xFFFF),
             unsigned(c >> 16), unsigned(c & 0xFFFF));
    f(a, sev);
  }
}
// The one to show: the worst alert that skip() doesn't rule out (closed with Done, or no text on Bambu's list),
// so a closed error never hides a newer warning behind it.
template <class Skip> inline BambuAlert bambu_alert(const BambuState &s, Skip skip) {
  BambuAlert best;
  int rank = 9;
  bambu_each(s, [&](const BambuAlert &a, int r) { if (r < rank && !skip(a)) { best = a; rank = r; } });
  return best;
}
inline BambuAlert bambu_alert(const BambuState &s) { return bambu_alert(s, [](const BambuAlert &) { return false; }); }
// 09g / 09h: every alert skip() doesn't rule out, worst first (print_error, then HMS fatal, serious, common, info).
template <class Skip> inline std::vector<BambuAlert> bambu_alerts(const BambuState &s, Skip skip) {
  std::vector<std::pair<int, BambuAlert>> v;
  bambu_each(s, [&](const BambuAlert &a, int r) { if (!skip(a)) v.push_back({r, a}); });
  std::stable_sort(v.begin(), v.end(), [](const auto &x, const auto &y) { return x.first < y.first; });
  std::vector<BambuAlert> out;
  for (const auto &x : v) out.push_back(x.second);
  return out;
}
// 09h pages: the first card of each page, for cards h[] tall stacked from top with gap between. All on one page if
// they reach no lower than bottom; otherwise each page ends above paged (room for the "1/2" counter).
inline std::vector<int> bambu_pages(const std::vector<int> &h, int top, int gap, int bottom, int paged) {
  std::vector<int> starts{0};
  int y = top;
  for (const int x : h) y += x + gap;
  if (y - gap <= bottom) return starts;
  y = top;
  for (int i = 0; i < int(h.size()); i++) {
    if (y + h[i] > paged && i != starts.back()) { starts.push_back(i); y = top; }  // a card always starts a page
    y += h[i] + gap;
  }
  return starts;
}
inline bool bambu_has(const BambuState &s, const char *code) {  // the printer still reports this alert
  bool on = false;
  bambu_each(s, [&](const BambuAlert &a, int) { on |= !strcmp(a.code, code); });
  return on;
}

// The built-in short list: common print_error codes, in English like Bambu's own list in both languages ("" = not
// on it; the full English list can be downloaded to the card). Codes from ha-bambulab's hms_en.json; the wording is shortened to fit the box.
struct BambuText { uint32_t code; const char *text; };
inline constexpr BambuText BAMBU_TEXTS[] = {
  {0x03004000, "Z axis homing failed"},
  {0x03004002, "Auto bed leveling failed"},
  {0x03004005, "Hotend fan speed is abnormal"},
  {0x03004006, "The nozzle is clogged"},
  {0x0300400C, "The print was canceled"},
  {0x0300400D, "Resume failed after power loss"},
  {0x0300404B, "Stopped: door or top cover open"},
  {0x03008000, "Paused for an unknown reason"},
  {0x03008001, "Paused by you"},
  {0x03008002, "First layer defects found"},
  {0x03008003, "Spaghetti detected"},
  {0x03008004, "Filament ran out"},
  {0x03008005, "Toolhead front cover fell off"},
  {0x03008006, "Build plate marker not found"},
  {0x03008007, "Unfinished print after power loss"},
  {0x03008008, "Nozzle temperature problem"},
  {0x03008009, "Heatbed temperature problem"},
  {0x0300800A, "Filament pile-up at the waste chute"},
  {0x0300800B, "The cutter is stuck"},
  {0x0300800C, "Toolhead lost steps"},
  {0x0300800D, "Extruder is not extruding well"},
  {0x0300800F, "Paused: the door is open"},
  {0x03008010, "Hotend fan speed is abnormal"},
  {0x03008011, "Wrong build plate"},
  {0x03008014, "Nozzle covered in filament"},
  {0x03008016, "The nozzle is clogged"},
  {0x03008017, "Something is on the heatbed"},
  {0x03008019, "Build plate not detected"},
  {0x0300801A, "Filament extrusion error"},
  {0x03008042, "Paused: door or top cover open"},
  {0x03008063, "The chamber is too hot"},
  {0x0500400E, "The print was canceled"},
  {0x05008062, "Build plate marker not found"},
  {0x0500806E, "Something is on the heatbed"},
  {0x07008001, "Failed to cut the filament"},
  {0x07008002, "The cutter is stuck"},
  {0x07008003, "Failed to pull out the filament"},
  {0x07008006, "Can't feed filament: tangled or stuck spool"},
  {0x07008007, "Extrusion failed: extruder may be clogged"},
  {0x07008010, "AMS motor overloaded: tangled or stuck spool"},
  {0x07008011, "AMS filament ran out"},
  {0x07008013, "Timed out purging old filament"},
  {0x07FF8011, "External spool ran out"},
};

inline const char *bambu_text(const BambuAlert &a) {
  uint32_t c = a.err;
  if (!c) return "";
  const uint32_t mod = c >> 24, unit = (c >> 16) & 0xFF;
  if ((mod == 0x07 || mod == 0x12 || mod == 0x18) && unit < 0xFE) c = 0x07000000 | (c & 0xFFFF);  // any AMS unit
  for (const BambuText &t : BAMBU_TEXTS)
    if (t.code == c) return t.text;
  return "";
}

// Bambu's own error list for one printer model, the one Bambu Handy and Studio use (e.bambulab.com/query.php):
// JSON entries {"ecode":"0300960000030001","intro":"Front door open. ..."}. An empty text means internal: Bambu's
// apps don't show it. Returns BB_TEXT (text in out), BB_INTERNAL or BB_NOT_LISTED.
enum : int { BB_NOT_LISTED, BB_INTERNAL, BB_TEXT };
inline int bambu_list_text(const char *body, const char *code, std::string &out) {
  std::string key;
  for (const char *p = code; *p; p++) if (*p != '_') key += *p;
  int found = BB_NOT_LISTED;
  for (const char *p = body; (p = strstr(p, "\"ecode\":\"")); ) {
    p += 9;
    if (strncasecmp(p, key.c_str(), key.size()) || p[key.size()] != '"') continue;
    const char *o = p;
    while (o > body && *o != '{') o--;
    JsonDocument d;  // only this entry: parsing stops at its closing brace
    if (deserializeJson(d, o)) continue;
    const char *t = d["intro"] | "";
    if (*t) { out = t; return BB_TEXT; }
    found = BB_INTERNAL;  // the same code may have text in another section
  }
  return found;
}

// The alert pop-up's title (Figma 09f).
inline const char *bambu_alert_title(const BambuAlert &a) {
  return a.level == BB_ERROR ? TR("Error", "Lỗi") : TR("Warning", "Cảnh báo");
}

inline std::string bambu_deg(int c) { return c == BAMBU_NONE ? std::string("--") : std::to_string(c) + "°C"; }

// ---------- Bambu cloud sign-in (api.bambulab.com/v1/user-service/user/login) ----------
enum BambuLogin : uint8_t { BL_TOKEN, BL_CODE, BL_TFA, BL_WRONG, BL_ERROR };

// The login reply: a token, or which code Bambu wants next.
inline BambuLogin bambu_login_reply(int http, const char *body, std::string &token, std::string &tfaKey) {
  JsonDocument d;
  if (deserializeJson(d, body)) return http == 400 && strstr(body, "ncorrect") ? BL_WRONG : BL_ERROR;
  const char *t = d["accessToken"] | "";
  if (*t) { token = t; return BL_TOKEN; }
  const char *type = d["loginType"] | "";
  if (!strcmp(type, "verifyCode")) return BL_CODE;
  if (!strcmp(type, "tfa")) { tfaKey = d["tfaKey"] | ""; return BL_TFA; }
  if (http == 400) return BL_WRONG;  // wrong password, or a wrong / expired code ({"code": 1 or 2})
  return BL_ERROR;
}

// MQTT user name "u_<uid>": the "username" claim in the token's JWT payload. "" if the token is not a JWT.
inline std::string bambu_jwt_user(const std::string &token) {
  const size_t a = token.find('.'), b = token.find('.', a + 1);
  if (a == std::string::npos || b == std::string::npos) return "";
  std::string in = token.substr(a + 1, b - a - 1), out;
  int val = 0, bits = -8;
  for (char c : in) {
    int v;
    if (c >= 'A' && c <= 'Z') v = c - 'A';
    else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
    else if (c >= '0' && c <= '9') v = c - '0' + 52;
    else if (c == '-' || c == '+') v = 62;
    else if (c == '_' || c == '/') v = 63;
    else break;  // padding
    val = (val << 6) | v;
    bits += 6;
    if (bits >= 0) { out += char((val >> bits) & 0xFF); bits -= 8; }
  }
  JsonDocument d;
  if (deserializeJson(d, out)) return "";
  return d["username"] | "";
}
