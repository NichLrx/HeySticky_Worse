// Bambu Lab Monitor (ROADMAP "Bambu Lab Monitor", Figma 09*, 06w*): Bambu cloud sign-in from the phone page,
// the chosen printer's live status over Bambu cloud MQTT, and the print's plate picture.
// Global Bambu accounts only (api.bambulab.com, us.mqtt.bambulab.com). Endpoints and fields follow ha-bambulab.
// The password is used once to sign in and never stored; flash keeps the token (bb_tok), the MQTT user (bb_user),
// the account email (bb_mail) and the printer (bb_sn, bb_name).
// Only while the 09 screen is open: a worker task checks the printer is online, runs MQTT and fetches the picture.
#pragma once
#include <mqtt_client.h>
#include <esp_crt_bundle.h>
#include <PNGdec.h>
#include <JPEGDEC.h>
#include <dither/Dither.h>
#include "net.h"
#include "bambu_parse.h"

constexpr const char *BB_API = "https://api.bambulab.com";
constexpr const char *BB_MQTT = "mqtts://us.mqtt.bambulab.com:8883";
constexpr uint32_t BB_PUSHALL_MS = 5UL * 60 * 1000;   // ask for the full status again (cloud sends changes only)
constexpr uint32_t BB_SILENT_MS = 6UL * 60 * 1000;    // nothing for this long after asking = offline
constexpr int BB_PIC = 168, BB_PIC_H = 140;            // picture sizes: portrait, horizontal (Figma 09)
constexpr size_t BB_PIC_MAX = 3 * 1024 * 1024;         // largest plate picture downloaded
constexpr const char *BB_HMS = "https://e.bambulab.com/query.php?lang=en&d=";  // Bambu's error list for one printer model
constexpr size_t BB_HMS_MAX = 2 * 1024 * 1024;          // largest error list downloaded (about 350-650 KB)
constexpr int BB_PAPER = 245;                          // calibration knob: grays this light or lighter print as paper

inline BambuState g_bb;                  // guarded by g_bbLock (the MQTT task writes it)
inline SemaphoreHandle_t g_bbLock = nullptr;
inline volatile bool g_bbDirty = false;  // a report changed something on screen
inline volatile bool g_bbAuthFail = false;  // the token was refused: sign in again
inline volatile bool g_bbRun = false;    // the worker should run (09 is open)
inline volatile bool g_bbPicWant = false;
inline volatile bool g_bbPicNew = false;  // a fetch just ended: show its picture (or the logo) now, not at the next minute
inline volatile bool g_bbPicFail = false;  // the last fetch failed: the logo; until then the square stays blank (a logo under the picture ghosts)
inline volatile uint32_t g_bbSeen = 0;   // millis() of the last report
inline uint8_t *g_bbPic = nullptr, *g_bbPicH = nullptr;  // 1-bit plate pictures (MSB first), null = no picture (logo)
inline String g_bbPicTask;               // the task the picture belongs to

inline bool bb_signed() { return cfg_get("bb_tok").length() && cfg_get("bb_user").length(); }
inline bool bb_ready() { return bb_signed() && cfg_get("bb_sn").length(); }

// ---------- HTTPS ----------
// One request to Bambu. body empty = GET. auth = send the saved token. Returns the HTTP code (<0 = no connection).
inline int bb_http(const String &url, const String &body, String &out, bool auth, const char *hdrName = nullptr,
                   String *hdrOut = nullptr, const String &cookie = "", const String &csrf = "") {
  NetworkClientSecure tls;
  tls.useBuiltinCACertBundle();
  HTTPClient http;
  http.setTimeout(12000);
  http.useHTTP10(true);  // no chunked replies: they arrive whole
  if (!http.begin(tls, url)) return -1;
  http.setUserAgent("HeySticky");  // Bambu's Cloudflare answers 403 to the default "ESP32HTTPClient" (addHeader can't set it)
  http.addHeader("Content-Type", "application/json");
  if (auth) http.addHeader("Authorization", "Bearer " + cfg_get("bb_tok"));
  if (cookie.length()) http.addHeader("Cookie", cookie);
  if (csrf.length()) http.addHeader("x-bbl-csrf-token", csrf);
  const char *keys[] = {hdrName ? hdrName : "Date"};
  http.collectHeaders(keys, 1);
  const int code = body.length() ? http.POST(body) : http.GET();
  if (code > 0) out = http.getString();
  if (hdrOut) *hdrOut = http.header(keys[0]);
  http.end();
  if (code != 200) Serial.printf("[bambu] %d %s\n", code, url.c_str());
  return code;
}

// "name=value" out of a Set-Cookie header (the client joins repeated headers).
inline String bb_cookie(const String &h, const char *name) {
  const int a = h.indexOf(String(name) + "=");
  if (a < 0) return "";
  const int s = a + strlen(name) + 1, e = h.indexOf(';', s);
  return h.substring(s, e < 0 ? h.length() : e);
}

// ---------- sign-in (06w, 06w1) ----------
inline String g_bbMail, g_bbTfaKey;  // between the password and the code step

// The token works: keep it and the MQTT user name.
inline bool bb_keep_token(const std::string &token) {
  std::string user = bambu_jwt_user(token);
  if (user.empty()) {  // not a JWT: ask for the user id
    cfg_set("bb_tok", token.c_str());
    String out;
    JsonDocument d;
    if (bb_http(String(BB_API) + "/v1/design-user-service/my/preference", "", out, true) == 200 && !deserializeJson(d, out) &&
        !d["uid"].isNull())
      user = "u_" + std::string(d["uid"].as<String>().c_str());
  }
  if (user.empty()) return false;
  cfg_set("bb_tok", token.c_str());
  cfg_set("bb_user", user.c_str());
  cfg_set("bb_mail", g_bbMail);
  g_bbAuthFail = false;
  return true;
}

// Reply to the phone: {"r":"ok"} signed in, "code" / "tfa" a code is needed, "wrong", "err" (+ code).
inline void bb_answer(JsonDocument &a, BambuLogin r, int code, const std::string &token) {
  if (r == BL_TOKEN) a["r"] = bb_keep_token(token) ? "ok" : "err";
  else if (r == BL_CODE) a["r"] = "code";  // the password login already emailed it: asking again sends a second one
  else if (r == BL_TFA) a["r"] = "tfa";
  else if (r == BL_WRONG) a["r"] = "wrong";
  else { a["r"] = "err"; a["code"] = code; }
}

inline void api_bb_login() {  // email, password
  JsonDocument a;
  if (WiFi.status() != WL_CONNECTED) { a["r"] = "wifi"; return send_json(a); }
  g_bbMail = g_web.arg("email");
  g_bbMail.trim();
  JsonDocument req;
  req["account"] = g_bbMail;
  req["password"] = g_web.arg("password");
  req["apiError"] = "";
  String body, out;
  serializeJson(req, body);
  const int code = bb_http(String(BB_API) + "/v1/user-service/user/login", body, out, false);
  std::string token, tfa;
  const BambuLogin r = bambu_login_reply(code, out.c_str(), token, tfa);
  g_bbTfaKey = tfa.c_str();
  bb_answer(a, r, code, token);
  send_json(a);
}

inline void api_bb_code() {  // code: the emailed code, or the 2-step verification code
  JsonDocument a;
  if (WiFi.status() != WL_CONNECTED) { a["r"] = "wifi"; return send_json(a); }
  const String code = g_web.arg("code");
  String out;
  if (g_bbTfaKey.length()) {  // 2-step verification goes through the website, which wants its CSRF cookie
    String setCookie, dummy;
    bb_http("https://bambulab.com/api/csrf", "", dummy, false, "Set-Cookie", &setCookie);
    const String csrf = bb_cookie(setCookie, "bbl_csrf_token");
    JsonDocument req;
    req["tfaKey"] = g_bbTfaKey;
    req["tfaCode"] = code;
    String body;
    serializeJson(req, body);
    const int http = bb_http("https://bambulab.com/api/sign-in/tfa", body, out, false, "Set-Cookie", &setCookie,
                             "bbl_csrf_token=" + csrf, csrf);
    const String token = bb_cookie(setCookie, "token");
    if (http == 200 && token.length()) bb_answer(a, BL_TOKEN, http, token.c_str());
    else bb_answer(a, http == 400 ? BL_WRONG : BL_ERROR, http, "");
  } else {
    JsonDocument req;
    req["account"] = g_bbMail;
    req["code"] = code;
    String body;
    serializeJson(req, body);
    const int http = bb_http(String(BB_API) + "/v1/user-service/user/login", body, out, false);
    std::string token, tfa;
    bb_answer(a, bambu_login_reply(http, out.c_str(), token, tfa), http, token);
  }
  send_json(a);
}

// 06w2: the account's printers, from the cloud bind list.
inline void api_bb_printers() {
  JsonDocument a;
  if (!bb_signed()) { a["r"] = "out"; return send_json(a); }
  String out;
  JsonDocument filter, d;
  filter["devices"][0]["dev_id"] = filter["devices"][0]["name"] = filter["devices"][0]["online"] = filter["devices"][0]["dev_product_name"] = true;
  const int code = bb_http(String(BB_API) + "/v1/iot-service/api/user/bind", "", out, true);
  if (code == 401) g_bbAuthFail = true;
  if (code != 200 || deserializeJson(d, out, DeserializationOption::Filter(filter))) { a["r"] = code == 401 ? "out" : "err"; a["code"] = code; return send_json(a); }
  a["r"] = "ok";
  JsonArray list = a["printers"].to<JsonArray>();
  for (JsonObject p : d["devices"].as<JsonArray>()) {
    JsonObject o = list.add<JsonObject>();
    o["sn"] = p["dev_id"];
    o["name"] = p["name"];
    o["model"] = p["dev_product_name"];
    o["online"] = p["online"];
  }
  a["sn"] = cfg_get("bb_sn");
  send_json(a);
}

inline void api_bambu() {  // 06w / 06w3 state
  JsonDocument a;
  a["signed"] = bb_signed() && !g_bbAuthFail;
  a["mail"] = cfg_get("bb_mail");
  a["sn"] = cfg_get("bb_sn");
  a["name"] = cfg_get("bb_name");
  send_json(a);
}

inline void api_bb_printer() {  // sn, name
  const String sn = g_web.arg("sn"), name = g_web.arg("name");
  if (!bb_signed() || !text_ok(sn, 40) || !text_ok(name, 60)) return api_reply(400, "Bad printer");
  cfg_set("bb_sn", sn);
  cfg_set("bb_name", name);
  g_bbPicTask = "";
  g_bbRun = false;  // a running worker restarts with the new printer (bambu_loop)
  api_reply(200, "OK");
}

inline void api_bb_out() {  // sign out
  for (const char *k : {"bb_tok", "bb_user", "bb_mail", "bb_sn", "bb_name"}) cfg_del(k);
  g_bbRun = false;
  api_reply(200, "OK");
}

inline void bambu_routes() {
  g_web.on("/api/bambu", HTTP_GET, api_bambu);
  g_web.on("/api/bambu/login", HTTP_POST, api_bb_login);
  g_web.on("/api/bambu/code", HTTP_POST, api_bb_code);
  g_web.on("/api/bambu/printers", HTTP_GET, api_bb_printers);
  g_web.on("/api/bambu/printer", HTTP_POST, api_bb_printer);
  g_web.on("/api/bambu/out", HTTP_POST, api_bb_out);
}

// ---------- MQTT ----------
inline esp_mqtt_client_handle_t g_bbMqtt = nullptr;
inline char *g_bbBuf = nullptr;  // one report, put back together from its fragments
inline String g_bbTopic;

inline void bb_set_state(const char *st) {
  xSemaphoreTake(g_bbLock, portMAX_DELAY);
  snprintf(g_bb.state, sizeof g_bb.state, "%s", st);
  xSemaphoreGive(g_bbLock);
  g_bbDirty = true;
}

inline void bb_report(const char *json, size_t n) {
  static JsonDocument filter;
  if (filter.isNull()) {
    JsonObject p = filter["print"].to<JsonObject>();
    for (const char *k : {"gcode_state", "stg_cur", "mc_percent", "mc_remaining_time", "layer_num", "total_layer_num", "subtask_name",
                          "task_id", "nozzle_temper", "nozzle_target_temper", "bed_temper", "bed_target_temper", "chamber_temper"})
      p[k] = true;
    p["device"]["extruder"]["info"][0]["id"] = p["device"]["extruder"]["info"][0]["temp"] = true;
    p["device"]["bed"]["info"]["temp"] = p["device"]["ctc"]["info"]["temp"] = p["device"]["airduct"]["modeCur"] = true;
    p["ams"]["tray_now"] = true;
    p["print_error"] = true;
    p["hms"][0]["attr"] = p["hms"][0]["code"] = true;
    JsonObject a = p["ams"]["ams"][0].to<JsonObject>();
    a["temp"] = a["humidity_raw"] = true;
    a["tray"][0]["id"] = a["tray"][0]["remain"] = a["tray"][0]["tray_type"] = true;
  }
  JsonDocument d;
  if (deserializeJson(d, json, n, DeserializationOption::Filter(filter)) || !d["print"].is<JsonObject>()) return;
  xSemaphoreTake(g_bbLock, portMAX_DELAY);
  bambu_merge(g_bb, d["print"].as<JsonObjectConst>());
  const String task = g_bb.task;
  xSemaphoreGive(g_bbLock);
  g_bbSeen = millis();
  g_bbDirty = true;
  if (task.length() && task != "0" && task != g_bbPicTask) g_bbPicWant = true;
}

inline void bb_pushall() {
  if (g_bbMqtt) esp_mqtt_client_publish(g_bbMqtt, ("device/" + cfg_get("bb_sn") + "/request").c_str(),
                                        "{\"pushing\":{\"sequence_id\":\"0\",\"command\":\"pushall\",\"version\":1,\"push_target\":1}}", 0, 0, 0);
}

inline void bb_event(void *, esp_event_base_t, int32_t id, void *data) {
  auto *e = static_cast<esp_mqtt_event_handle_t>(data);
  if (id == MQTT_EVENT_CONNECTED) {
    Serial.println("[bambu] MQTT connected");
    esp_mqtt_client_subscribe(g_bbMqtt, g_bbTopic.c_str(), 0);
    bb_pushall();
  } else if (id == MQTT_EVENT_DATA) {
    if (e->current_data_offset == 0) {
      free(g_bbBuf);
      g_bbBuf = static_cast<char *>(ps_malloc(e->total_data_len + 1));
    }
    if (!g_bbBuf || e->current_data_offset + e->data_len > e->total_data_len) return;
    memcpy(g_bbBuf + e->current_data_offset, e->data, e->data_len);
    if (e->current_data_offset + e->data_len == e->total_data_len) {
      bb_report(g_bbBuf, e->total_data_len);
      free(g_bbBuf);
      g_bbBuf = nullptr;
    }
  } else if (id == MQTT_EVENT_ERROR && e->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
    const auto rc = e->error_handle->connect_return_code;
    Serial.printf("[bambu] MQTT refused %d\n", rc);
    if (rc == MQTT_CONNECTION_REFUSE_NOT_AUTHORIZED || rc == MQTT_CONNECTION_REFUSE_BAD_USERNAME) g_bbAuthFail = true;
  }
}

// ---------- plate picture ----------
struct BbPic { uint32_t *sum; uint16_t *cnt; int w, h, n; uint16_t *line; };

// Gray box-average of the source into n x n (the picture is square; a wider one is fitted, centred).
inline void bb_pixel(BbPic &b, int x, int y, uint16_t c) {
  const int side = b.w > b.h ? b.w : b.h;
  const int i = ((y + (side - b.h) / 2) * b.n / side) * b.n + (x + (side - b.w) / 2) * b.n / side;
  b.sum[i] += (((c >> 11) & 31) * 8 * 77 + ((c >> 5) & 63) * 4 * 150 + (c & 31) * 8 * 29) >> 8;
  b.cnt[i]++;
}

inline PNG *g_bbPng = nullptr;
inline BbPic g_bbAcc[2];

inline int bb_png_draw(PNGDRAW *p) {
  g_bbPng->getLineAsRGB565(p, g_bbAcc[0].line, PNG_RGB565_LITTLE_ENDIAN, 0x00ffffff);  // blend transparency over white (0xffffffff would ignore alpha: black)
  for (BbPic &b : g_bbAcc) for (int x = 0; x < p->iWidth; x++) bb_pixel(b, x, p->y, g_bbAcc[0].line[x]);
  return 1;
}

inline int g_bbJpgScale = 1;  // JPEGDEC draws a reduced image; positions are in the reduced size
inline int bb_jpg_draw(JPEGDRAW *d) {
  for (BbPic &b : g_bbAcc)
    for (int y = 0; y < d->iHeight; y++)
      for (int x = 0; x < d->iWidth; x++)
        if (d->x + x < b.w && d->y + y < b.h) bb_pixel(b, d->x + x, d->y + y, d->pPixels[y * d->iWidth + x]);
  return 1;
}

// n x n gray -> 1-bit (Atkinson, like the Reader's pictures), rows padded to whole bytes, MSB first, 1 = ink.
inline uint8_t *bb_dither(const BbPic &b) {
  const int n = b.n, row = (n + 7) / 8;
  uint8_t *rgb = static_cast<uint8_t *>(ps_malloc(n * n * 3)), *idx = static_cast<uint8_t *>(ps_malloc(n * n));
  uint8_t *bits = static_cast<uint8_t *>(ps_calloc(row * n, 1));
  bool ok = rgb && idx && bits;
  if (ok) {
    // Plate renders are light (white filament, pale grey plate): stretch the model's darkest..BB_PAPER grays over the
    // full range so it keeps its shading; paper stays white.
    int lo = 255;
    for (int i = 0; i < n * n; i++) if (b.cnt[i]) lo = min<int>(lo, b.sum[i] / b.cnt[i]);
    for (int i = 0; i < n * n; i++) {
      const int g = b.cnt[i] ? b.sum[i] / b.cnt[i] : 255;
      const int v = g >= BB_PAPER || lo >= BB_PAPER ? 255 : (g - lo) * 255 / (BB_PAPER - lo);
      rgb[3 * i] = rgb[3 * i + 1] = rgb[3 * i + 2] = uint8_t(v);
    }
    ok = SeeedDither::dither_image(rgb, n, n, SeeedDither::PAL_BW, SeeedDither::DITHER_FS, 1.0f, false, idx);
    Serial.printf("[bambu] picture %dpx: darkest gray %d\n", n, lo);
  }
  int ink = 0;
  if (ok) for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) if (idx[y * n + x] == 0) { bits[y * row + x / 8] |= 0x80 >> (x % 8); ink++; }
  if (ok) Serial.printf("[bambu] picture %dpx: %d%% ink\n", n, ink * 100 / (n * n));
  free(rgb);
  free(idx);
  if (!ok) { free(bits); return nullptr; }
  return bits;
}

// One GET into PSRAM: at most cap bytes, plus a closing 0. Returns the bytes (free() them) and their count, or null.
inline uint8_t *bb_get(const String &url, size_t cap, int &len, const char *what) {
  NetworkClientSecure tls;
  tls.useBuiltinCACertBundle();
  HTTPClient http;
  http.setTimeout(15000);
  http.useHTTP10(true);
  http.setUserAgent("HeySticky");
  const int code = http.begin(tls, url) ? http.GET() : -1;
  len = code == 200 ? http.getSize() : -1;
  uint8_t *buf = nullptr;
  int got = 0;
  if (code == 200 && len <= int(cap)) {  // -1 = size not announced: read until the connection closes
    const int want = len > 0 ? len : int(cap);
    buf = static_cast<uint8_t *>(ps_malloc(want + 1));
    NetworkClient &st = http.getStream();
    for (uint32_t t = millis(); buf && got < want && millis() - t < 20000;) {
      const int r = st.readBytes(buf + got, want - got);
      if (r > 0) { got += r; t = millis(); } else if (!st.connected()) break;
    }
    if (len < 0) len = got;
  }
  http.end();
  Serial.printf("[bambu] %s HTTP %d, %d of %d bytes\n", what, code, got, len);
  if (buf && (got != len || len <= 8)) { free(buf); buf = nullptr; }
  if (buf) buf[len] = 0;
  return buf;
}

// ---------- error texts (Figma 09f, 09h): Bambu's own list for this printer model, as Bambu Handy shows them ----------
// The model is the serial's first 3 characters (22E = P2S). The whole list (about 350-650 KB, in PSRAM) stays while a
// print runs or the printer reports an alert, so every lookup is instant; it goes once the print is over and all is clear.
inline char *g_bbList = nullptr;              // guarded by g_bbLock
inline String g_bbListModel;
inline volatile bool g_bbListWant = false;    // 09 met an alert while the list isn't loaded
inline volatile bool g_bbTextFail = false;    // the fetch failed BB_LIST_TRIES times on this visit: codes show with "Check Bambu Handy"
constexpr int BB_LIST_TRIES = 3;               // a failed fetch is tried again BB_LIST_WAIT later, up to this many times in all
constexpr uint32_t BB_LIST_WAIT = 30000;
inline int g_bbListTries = 0;                 // failed fetches on this visit
inline uint32_t g_bbListAt = 0;               // millis() before which no fetch is tried
inline volatile bool g_bbTextNew = false;     // the list just arrived (or failed): redraw now

inline String bb_model() { return cfg_get("bb_sn").substring(0, 3); }
inline bool bb_busy(const BambuState &s) {  // a print is on (FINISH / FAILED still show the last one, but it's over)
  return bambu_is(s, "RUNNING") || bambu_is(s, "PREPARE") || bambu_is(s, "PAUSE") || bambu_is(s, "SLICING");
}
// BB_TEXT (text set), BB_INTERNAL or BB_NOT_LISTED; -1 while the list isn't loaded.
// ponytail: each lookup scans the list (a few ms in PSRAM); index it if a redraw ever feels slow.
inline int bb_lookup(const char *code, String *text = nullptr) {
  if (!g_bbLock) return -1;
  xSemaphoreTake(g_bbLock, portMAX_DELAY);
  int k = -1;
  if (g_bbList) {
    std::string t;
    k = bambu_list_text(g_bbList, code, t);
    if (text) *text = t.c_str();
  }
  xSemaphoreGive(g_bbLock);
  return k;
}
inline void bb_list_set(char *list, const String &model) {  // swap in a list, or drop it (null)
  xSemaphoreTake(g_bbLock, portMAX_DELAY);
  free(g_bbList);
  g_bbList = list;
  g_bbListModel = model;
  xSemaphoreGive(g_bbLock);
}
// The worker, every 250 ms: fetch when 09 asks or a print runs, drop when the print is over and nothing is reported.
inline void bb_list_tend() {
  xSemaphoreTake(g_bbLock, portMAX_DELAY);
  const bool busy = bb_busy(g_bb), alerts = g_bb.err || !g_bb.hms.empty(), loaded = g_bbList, other = loaded && g_bbListModel != bb_model();
  xSemaphoreGive(g_bbLock);
  if (other) bb_list_set(nullptr, "");  // another printer was chosen
  if (!g_bbList && !g_bbTextFail && (g_bbListWant || (g_bbSeen && busy))) {
    if (int32_t(millis() - g_bbListAt) < 0) { g_bbListWant = false; return; }  // waiting to try again
    int len = 0;
    const String model = bb_model();
    char *body = reinterpret_cast<char *>(bb_get(BB_HMS + model, BB_HMS_MAX, len, "error list"));
    if (body) {
      bb_list_set(body, model);
      g_bbListTries = 0;
    } else if (++g_bbListTries < BB_LIST_TRIES) {  // alerts stay held, as while loading: no redraw yet
      g_bbListAt = millis() + BB_LIST_WAIT;
      Serial.printf("[bambu] error list: try %d of %d failed, again in %u s\n", g_bbListTries, BB_LIST_TRIES, BB_LIST_WAIT / 1000);
      g_bbListWant = false;
      return;
    } else g_bbTextFail = true;
    g_bbTextNew = true;
    g_bbDirty = true;
  } else if (g_bbList && g_bbSeen && !busy && !alerts) {
    bb_list_set(nullptr, "");
    Serial.println("[bambu] error list dropped: print over, nothing reported");
  }
  g_bbListWant = false;
}

// The newest cloud task for this printer (or the one with this id): its plate picture, decoded and dithered.
inline bool bb_fetch_picture(const String &task) {
  const String sn = cfg_get("bb_sn");
  JsonDocument filter, d;
  filter["hits"][0]["id"] = filter["hits"][0]["deviceId"] = filter["hits"][0]["cover"] = true;
  String out;
  const int code0 = bb_http(String(BB_API) + "/v1/user-service/my/tasks", "", out, true);
  const DeserializationError err = deserializeJson(d, out, DeserializationOption::Filter(filter));
  Serial.printf("[bambu] tasks HTTP %d, %u bytes, %s, %u hits\n", code0, out.length(), err.c_str(), d["hits"].size());
  if (code0 != 200 || err) return false;
  out = String();
  String cover;
  for (JsonObject h : d["hits"].as<JsonArray>()) {
    if (h["deviceId"].as<String>() != sn) continue;
    if (!cover.length()) cover = h["cover"].as<String>();  // newest first
    if (h["id"].as<String>() == task) { cover = h["cover"].as<String>(); break; }
  }
  if (!cover.startsWith("https://")) { Serial.printf("[bambu] no cover for this printer (%s)\n", cover.c_str()); return false; }

  Serial.printf("[bambu] cover %s\n", cover.substring(0, cover.indexOf('?') < 0 ? 80 : min(cover.indexOf('?'), 80)).c_str());
  int len = 0;
  uint8_t *png = bb_get(cover, BB_PIC_MAX, len, "cover");
  bool ok = png;
  if (ok) {
    const bool jpeg = png[0] == 0xFF && png[1] == 0xD8;
    int w = 0, h = 0;
    JPEGDEC *jpg = nullptr;
    if (jpeg) {
      jpg = new JPEGDEC();
      ok = jpg && jpg->openRAM(png, len, bb_jpg_draw);
      if (ok) {
        int opt = 0;
        w = jpg->getWidth(); h = jpg->getHeight();
        if (w > 1600) { opt = JPEG_SCALE_QUARTER; w /= 4; h /= 4; }
        else if (w > 800) { opt = JPEG_SCALE_HALF; w /= 2; h /= 2; }
        jpg->setPixelType(RGB565_LITTLE_ENDIAN);
        g_bbJpgScale = opt;
      }
    } else {
      g_bbPng = new PNG();
      const int rc = g_bbPng ? g_bbPng->openRAM(png, len, bb_png_draw) : -1;
      ok = rc == PNG_SUCCESS;
      if (ok) { w = g_bbPng->getWidth(); h = g_bbPng->getHeight(); }
      else Serial.printf("[bambu] PNG open %d (first bytes %02x %02x %02x %02x)\n", rc, png[0], png[1], png[2], png[3]);
    }
    if (ok) {
      Serial.printf("[bambu] %s %dx%d\n", jpeg ? "JPEG" : "PNG", w, h);
      uint16_t *line = static_cast<uint16_t *>(ps_malloc(w * 2));
      for (int i = 0; i < 2; i++) {
        const int n = i ? BB_PIC_H : BB_PIC;
        g_bbAcc[i] = {static_cast<uint32_t *>(ps_calloc(n * n, 4)), static_cast<uint16_t *>(ps_calloc(n * n, 2)), w, h, n, line};
      }
      ok = line && g_bbAcc[0].sum && g_bbAcc[0].cnt && g_bbAcc[1].sum && g_bbAcc[1].cnt;
      if (ok) ok = jpeg ? jpg->decode(0, 0, g_bbJpgScale) == 1 : g_bbPng->decode(nullptr, 0) == PNG_SUCCESS;
      if (!ok) Serial.println("[bambu] decode failed");
      uint8_t *p = ok ? bb_dither(g_bbAcc[0]) : nullptr, *q = ok ? bb_dither(g_bbAcc[1]) : nullptr;
      if (p && q) {
        uint8_t *o1 = g_bbPic, *o2 = g_bbPicH;
        g_bbPic = p;
        g_bbPicH = q;
        free(o1);
        free(o2);
      } else { free(p); free(q); ok = false; }
      for (BbPic &b : g_bbAcc) { free(b.sum); free(b.cnt); }
      free(line);
    }
    if (jpg) { jpg->close(); delete jpg; }
    if (g_bbPng) { g_bbPng->close(); delete g_bbPng; g_bbPng = nullptr; }
  }
  free(png);
  Serial.printf("[bambu] picture %s\n", ok ? "ready" : "failed (logo)");
  return ok;
}

// ---------- worker (runs while 09 is open) ----------
inline void bb_online_check() {  // the bind list says whether the printer is on Bambu cloud
  String out;
  JsonDocument filter, d;
  filter["devices"][0]["dev_id"] = filter["devices"][0]["online"] = filter["devices"][0]["name"] = true;
  const int code = bb_http(String(BB_API) + "/v1/iot-service/api/user/bind", "", out, true);
  if (code == 401) { g_bbAuthFail = true; g_bbDirty = true; return; }
  if (code != 200 || deserializeJson(d, out, DeserializationOption::Filter(filter))) return;
  for (JsonObject p : d["devices"].as<JsonArray>())
    if (p["dev_id"].as<String>() == cfg_get("bb_sn")) {
      if (p["name"].is<const char *>() && p["name"].as<String>() != cfg_get("bb_name")) cfg_set("bb_name", p["name"].as<String>());
      if (!p["online"].as<bool>()) bb_set_state("OFFLINE");
    }
}

inline TaskHandle_t g_bbTask = nullptr;

inline void bb_task(void *) {
  static String user, pass, id;
  user = cfg_get("bb_user");
  pass = cfg_get("bb_tok");
  id = "heysticky-" + String(uint32_t(ESP.getEfuseMac()), HEX);
  g_bbTopic = "device/" + cfg_get("bb_sn") + "/report";
  bb_online_check();
  esp_mqtt_client_config_t c = {};
  c.broker.address.uri = BB_MQTT;
  c.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
  c.credentials.username = user.c_str();
  c.credentials.client_id = id.c_str();
  c.credentials.authentication.password = pass.c_str();
  c.buffer.size = 4096;
  c.network.reconnect_timeout_ms = 10000;
  c.session.keepalive = 60;
  g_bbMqtt = esp_mqtt_client_init(&c);
  esp_mqtt_client_register_event(g_bbMqtt, MQTT_EVENT_ANY, bb_event, nullptr);
  esp_mqtt_client_start(g_bbMqtt);
  if (!g_bbPic) g_bbPicWant = true;  // the newest print's picture, also when the printer is idle
  uint32_t pushed = millis();
  while (g_bbRun && !g_bbAuthFail) {
    if (g_bbPicWant) {
      g_bbPicWant = false;
      xSemaphoreTake(g_bbLock, portMAX_DELAY);
      const String task = g_bb.task;
      xSemaphoreGive(g_bbLock);
      g_bbPicTask = task;
      g_bbPicFail = false;  // blank while it loads
      g_bbPicFail = !bb_fetch_picture(task);
      g_bbPicNew = true;
      g_bbDirty = true;
    }
    bb_list_tend();
    if (millis() - pushed >= BB_PUSHALL_MS) {
      pushed = millis();
      bb_pushall();
      if (g_bbSeen && millis() - g_bbSeen > BB_SILENT_MS) bb_set_state("OFFLINE");
    }
    vTaskDelay(pdMS_TO_TICKS(250));
  }
  esp_mqtt_client_stop(g_bbMqtt);
  esp_mqtt_client_destroy(g_bbMqtt);
  g_bbMqtt = nullptr;
  free(g_bbBuf);
  g_bbBuf = nullptr;
  Serial.println("[bambu] stopped");
  g_bbTask = nullptr;
  vTaskDelete(nullptr);
}

// Start when 09 opens (with Wi-Fi), stop when it closes. A new printer from the phone restarts it.
inline void bambu_run(bool want) {
  if (!g_bbLock) g_bbLock = xSemaphoreCreateMutex();
  want = want && bb_ready() && !g_bbAuthFail && WiFi.status() == WL_CONNECTED;
  if (want && !g_bbTask) {
    xSemaphoreTake(g_bbLock, portMAX_DELAY);
    g_bb = BambuState();
    xSemaphoreGive(g_bbLock);
    g_bbSeen = 0;
    g_bbTextFail = false;  // a new visit tries again, at once
    g_bbListTries = 0;
    g_bbListAt = millis();
    g_bbRun = true;
    xTaskCreatePinnedToCore(bb_task, "bambu", 12288, nullptr, 1, &g_bbTask, 0);
  } else if (!want) g_bbRun = false;
}

inline BambuState bambu_now() {  // a copy for drawing
  if (!g_bbLock) return BambuState();
  xSemaphoreTake(g_bbLock, portMAX_DELAY);
  BambuState s = g_bb;
  xSemaphoreGive(g_bbLock);
  return s;
}
