// AI Usage (ROADMAP "AI Usage", Figma 10*, 06x): Claude Code and Codex plan limits read by HeySticky Helper on a Mac.
// Pairing runs once over the USB cable (helper/heysticky_helper.py pair): the helper sends a 256-bit key, the SHA-256
// of its TLS certificate and the Mac's name; the Sticky keeps them only after a tap on Pair (10e).
// Links, picked in Web setup (06x / 06x1 "Wi-Fi Mode", flash us_wifi):
//   off (default): the USB cable only. The helper asks "HEYSTICKY WANT?" every few seconds; while a reading is due the
//     Sticky says yes and the helper sends it, signed with HMAC-SHA256 under the pairing key. Works with Wi-Fi off.
//   on: the cable while the Sticky is plugged in and the helper is asking on it, otherwise Wi-Fi, chosen per reading.
//   Over Wi-Fi the Sticky connects over TLS, checks the helper's certificate against that fingerprint before it sends
//     anything, then sends the key. The Mac is found by its own .local name (mDNS query only: the Sticky announces
//     nothing), falling back to the last address the helper gave over the cable.
// Up to US_MACS Macs (usage_parse.h): the cable takes a reading from whichever paired Mac signs it; Wi-Fi reads the
//   one picked on the phone page (us_sel). Pairing again from a known Mac (same host) replaces its key.
// Flash: us_m0..us_m2 (each Mac's key, fingerprint, port, host, ip, name, Wi-Fi hardware address), us_sel, us_wifi.
//   Firmware before multi-Mac kept one Mac in us_key, us_fp, us_port, us_host, us_ip, us_mac, us_hw: moved on first use.
// Only while 10 is open: a worker task fetches every minute.
#pragma once
#include <NetworkClientSecure.h>
#include <lwip/etharp.h>
#include <lwip/tcpip.h>
#include <mbedtls/base64.h>
#include <mbedtls/md.h>
#include <mdns.h>
#include "net.h"
#include "settings.h"
#include "usage_parse.h"

constexpr uint32_t US_EVERY_MS = 60000;      // calibration knob: how often the open screen asks the Mac
constexpr uint32_t US_RETRY_MS = 5000;       // calibration knob: a failed fetch tries again this soon
constexpr uint8_t US_FAILS_SHOWN = 3;        // failures in a row before 10b (Computer not found) shows
constexpr uint32_t US_PAIR_WAIT_MS = 85000;  // the helper waits 90 s for the tap
constexpr uint16_t US_CONNECT_MS = 6000;
constexpr uint32_t US_READ_MS = 35000;       // the helper may take ~30 s for its first reading
constexpr uint32_t US_USB_GAP_MS = 12000;    // the helper asks every 2 s: nothing this long = no helper on the cable

inline UsMac g_usMacs[US_MACS];      // main loop writes; the worker copies a slot before using it
inline bool g_usMacsUp = false;

inline void us_mac_save(int i) {  // slot i to flash; an empty slot is removed
  char k[] = "us_m0";
  k[4] = char('0' + i);
  if (!us_used(g_usMacs[i])) { cfg_del(k); return; }
  char js[512];
  us_mac_json(g_usMacs[i], js, sizeof js);
  cfg_set(k, js);
}

inline void us_macs_load() {
  if (g_usMacsUp) return;
  g_usMacsUp = true;
  for (int i = 0; i < US_MACS; i++) {
    char k[] = "us_m0";
    k[4] = char('0' + i);
    us_mac_parse(cfg_get(k).c_str(), g_usMacs[i]);
  }
  if (cfg_get("us_key").length() != 64) return;
  UsMac m;  // the one Mac of older firmware: keep it, so an update doesn't ask to pair again
  snprintf(m.key, sizeof m.key, "%s", cfg_get("us_key").c_str());
  snprintf(m.fp, sizeof m.fp, "%s", cfg_get("us_fp").c_str());
  snprintf(m.host, sizeof m.host, "%s", cfg_get("us_host").c_str());
  snprintf(m.ip, sizeof m.ip, "%s", cfg_get("us_ip").c_str());
  snprintf(m.hw, sizeof m.hw, "%s", cfg_get("us_hw").c_str());
  snprintf(m.name, sizeof m.name, "%s", cfg_get("us_mac", "Mac").c_str());
  m.port = cfg_get("us_port").toInt();
  m.seq = us_next_seq(g_usMacs);
  if (us_used(m)) {
    const int i = us_slot_for(g_usMacs, m.host);
    g_usMacs[i] = m;
    us_mac_save(i);
    Serial.printf("[usage] pairing with %s moved to slot %d\n", m.name, i);
  }
  for (const char *k : {"us_key", "us_fp", "us_port", "us_host", "us_ip", "us_mac", "us_hw"}) cfg_del(k);
}

inline int us_count() {
  us_macs_load();
  int n = 0;
  for (const UsMac &m : g_usMacs) n += us_used(m);
  return n;
}
inline bool us_paired() { return us_count() > 0; }
inline bool us_wifi() { return cfg_get("us_wifi") == "1"; }  // "Wi-Fi Mode"; off = the USB cable

inline int us_sel() {  // the Mac read over Wi-Fi: the one picked on the phone page, else the first; -1: none
  us_macs_load();
  const int s = cfg_get("us_sel", "0").toInt();
  if (s >= 0 && s < US_MACS && us_used(g_usMacs[s])) return s;
  for (int i = 0; i < US_MACS; i++) if (us_used(g_usMacs[i])) return i;
  return -1;
}

inline bool us_signed(const char *key, const char *text, const char *sig) {  // HMAC-SHA256(key, text) == sig (hex)
  uint8_t mac[32];
  if (strlen(key) != 64 || mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), (const uint8_t *)key,
                                           64, (const uint8_t *)text, strlen(text), mac)) return false;
  char hex[65];
  for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", mac[i]);
  uint8_t diff = 0;
  for (int i = 0; i < 64; i++) diff |= hex[i] ^ sig[i];
  return !diff;
}

// ---------- pairing over USB serial ----------
inline UsPairReq g_usReq;            // the helper's offer, waiting for Pair / Cancel on 10e
inline String g_usAskName;           // the Mac's name in that offer
inline String g_usReplace;           // the other Mac that offer would drop (all slots taken), shown on 10e; "" = none
inline volatile bool g_usAsk = false;
inline uint32_t g_usAskAt = 0;
inline bool g_usPairOpen = false;    // 10d or 10 is on screen: only then is an offer taken
inline bool g_usReopened = false;    // AI Usage opened since the last offer was answered: the helper skips its 10-min wait

// Cable link: the worker sets g_usWant and waits; the helper's next WANT? gets a yes, then its USAGE line lands here.
inline SemaphoreHandle_t g_usLock = nullptr;
inline volatile bool g_usWant = false, g_usSaidYes = false, g_usUsbGot = false;
inline volatile uint32_t g_usUsbAt = 0;  // the helper's last signed ask on the cable
inline volatile int8_t g_usCable = -1;   // the slot of the Mac that asked: its key signs the USAGE line
inline String g_usUsbBody;           // guarded by g_usLock

inline int us_signer(const char *text, const char *sig) {  // the paired Mac whose key signed it, or -1
  us_macs_load();
  for (int i = 0; i < US_MACS; i++)
    if (us_used(g_usMacs[i]) && us_signed(g_usMacs[i].key, text, sig)) return i;
  return -1;
}

inline void us_want_line(const char *line) {
  UsWant w;
  if (!us_want_parse(line, w)) { Serial.println("HEYSTICKY WANT 0"); return; }
  // Not our key (helper reinstalled, Sticky wiped or paired elsewhere): the helper says so instead of going quiet.
  // Older helpers match only "HEYSTICKY WANT 1", so the extra word is still a no to them.
  const int i = us_signer(w.msg, w.sig);
  if (i < 0) { Serial.println("HEYSTICKY WANT 0 UNKNOWN"); return; }
  UsMac &m = g_usMacs[i];
  uint8_t hw[6];
  bool changed = false;  // fresh addresses for Wi-Fi mode
  if (strcmp(w.ip, "-") && strcmp(m.ip, w.ip)) { snprintf(m.ip, sizeof m.ip, "%s", w.ip); changed = true; }
  if (us_hw_parse(w.hw, hw) && strcmp(m.hw, w.hw)) { snprintf(m.hw, sizeof m.hw, "%s", w.hw); changed = true; }
  if (changed) us_mac_save(i);
  g_usCable = int8_t(i);
  g_usUsbAt = millis();
  if (g_usWant) g_usSaidYes = true;
  Serial.println(g_usSaidYes && g_usWant ? "HEYSTICKY WANT 1" : "HEYSTICKY WANT 0");
}

inline void us_usage_line(const char *line) {
  char sig[65];
  const char *js = us_usage_json(line, sig);
  if (!g_usWant) return;  // nobody asked: a late line
  const int i = g_usCable;
  if (!js || i < 0 || !us_signed(g_usMacs[i].key, js, sig)) {
    Serial.printf("[usage] cable reading rejected (%u bytes, %s)\n", strlen(line), js ? "signature" : "format");
    Serial.println("HEYSTICKY BAD");
    return;
  }
  Serial.println("HEYSTICKY GOT");  // the helper keeps the port open until this: closing early can drop the line
  xSemaphoreTake(g_usLock, portMAX_DELAY);
  g_usUsbBody = js;
  g_usUsbGot = true;
  xSemaphoreGive(g_usLock);
}

inline void us_serial_line(const char *line) {
  if (!strcmp(line, "HEYSTICKY?")) {  // the chip ID lets one Mac's helper keep a key per Sticky
    Serial.printf("HEYSTICKY HELLO %s %012llx\n", FW_VERSION, (unsigned long long)ESP.getEfuseMac());
    return;
  }
  if (!strcmp(line, "HEYSTICKY REOPENED?")) {  // asked during the helper's wait after Cancel / no tap
    Serial.println(g_usReopened ? "HEYSTICKY REOPENED 1" : "HEYSTICKY REOPENED 0");
    return;
  }
  if (!strncmp(line, "HEYSTICKY WANT? ", 16)) return us_want_line(line);
  if (!strncmp(line, "HEYSTICKY USAGE ", 16)) return us_usage_line(line);
  if (strncmp(line, "HEYSTICKY PAIR ", 15)) return;
  UsPairReq r;
  if (!g_usPairOpen || g_usAsk) { Serial.println("HEYSTICKY NOTOPEN"); return; }
  if (!us_pair_parse(line, r)) { Serial.println("HEYSTICKY BAD"); return; }
  unsigned char name[72];
  size_t n = 0;
  if (mbedtls_base64_decode(name, sizeof name - 1, &n, (const unsigned char *)r.name64, strlen(r.name64))) n = 0;
  name[n] = 0;
  g_usReq = r;
  g_usAskName = n ? String((const char *)name) : String("Mac");
  us_macs_load();
  const UsMac &old = g_usMacs[us_slot_for(g_usMacs, r.host)];
  g_usReplace = us_used(old) && strcmp(old.host, r.host) ? String(old.name) : String();
  g_usAskAt = millis();
  g_usAsk = true;
}

inline void us_serial_loop() {  // the helper's lines among anything else typed at the port
  static char buf[1536];  // a USAGE line is ~400 bytes
  static size_t len = 0;
  while (Serial.available()) {
    const int c = Serial.read();
    if (c == '\n' || c == '\r') {
      if (len) { buf[len] = 0; us_serial_line(buf); len = 0; }
    } else if (len < sizeof buf - 1) buf[len++] = char(c);
    else len = 0;  // longer than any helper line: drop it
  }
}

// ---------- readings ----------
enum UsNet : uint8_t { USN_NONE, USN_OK, USN_NOTFOUND, USN_CERT, USN_FORGOT };
inline UsReading g_us;               // guarded by g_usLock (the worker writes it)
inline bool g_usHave = false;        // g_us holds a reading
inline UsNet g_usNet = USN_NONE;     // how the last fetch went
inline volatile bool g_usRun = false, g_usDirty = false, g_usNow = false;
inline TaskHandle_t g_usTask = nullptr;
inline volatile int8_t g_usLost = -1;  // the Mac whose helper said it doesn't know this Sticky (USN_FORGOT)

inline void us_clear_reading() {  // a pairing changed: show nothing until the next reading
  g_usRun = false;
  if (g_usLock) xSemaphoreTake(g_usLock, portMAX_DELAY);
  g_us = UsReading();
  g_usHave = false;
  g_usNet = USN_NONE;
  if (g_usLock) xSemaphoreGive(g_usLock);
}

inline void us_drop(int i) {  // forget one Mac
  if (i < 0 || i >= US_MACS) return;
  us_macs_load();
  g_usMacs[i] = UsMac();
  us_mac_save(i);
  if (g_usCable == i) g_usCable = -1;
  us_clear_reading();
}

inline void us_pair_answer(bool yes) {
  if (yes) {
    us_macs_load();
    UsMac m;
    snprintf(m.key, sizeof m.key, "%s", g_usReq.key);
    snprintf(m.fp, sizeof m.fp, "%s", g_usReq.fp);
    snprintf(m.host, sizeof m.host, "%s", g_usReq.host);
    snprintf(m.ip, sizeof m.ip, "%s", g_usReq.ip);
    snprintf(m.name, sizeof m.name, "%s", g_usAskName.c_str());
    uint8_t hw[6];
    if (us_hw_parse(g_usReq.hw, hw)) snprintf(m.hw, sizeof m.hw, "%s", g_usReq.hw);
    m.port = g_usReq.port;
    m.seq = us_next_seq(g_usMacs);
    const int i = us_slot_for(g_usMacs, m.host);  // same Mac: its slot; new: a free one, else the oldest
    if (g_usCable == i) g_usCable = -1;
    g_usMacs[i] = m;
    us_mac_save(i);
    us_clear_reading();
    Serial.printf("[usage] paired with %s in slot %d\n", m.name, i);
  }
  Serial.println(yes ? "HEYSTICKY PAIRED" : "HEYSTICKY CANCELLED");
  g_usAsk = false;
  g_usReopened = false;
}

// m: a copy of slot i (the worker's); a fresh address is written back to the slot if it still holds that Mac.
inline IPAddress us_resolve(const UsMac &m, int i) {
  static bool mdnsUp = false;
  if (!mdnsUp) { const esp_err_t e = mdns_init(); mdnsUp = e == ESP_OK || e == ESP_ERR_INVALID_STATE; }
  String host = m.host;
  if (host.endsWith(".local")) host.remove(host.length() - 6);
  esp_ip4_addr_t a = {};
  if (mdnsUp && host.length() && mdns_query_a(host.c_str(), 2000, &a) == ESP_OK && a.addr) {
    const IPAddress ip(a.addr);
    UsMac &now = g_usMacs[i];
    if (ip.toString() != m.ip && !strcmp(now.key, m.key)) {
      snprintf(now.ip, sizeof now.ip, "%s", ip.toString().c_str());
      us_mac_save(i);
    }
    return ip;
  }
  IPAddress ip;
  ip.fromString(m.ip);
  Serial.printf("[usage] %s.local not answered (mdns %d), saved ip %s\n", host.c_str(), mdnsUp, ip.toString().c_str());
  return ip;
}

// Some networks drop the Mac's ARP replies to the Sticky while unicast gets through (an office Wi-Fi, 2026-12-02):
// the Sticky then reaches the Mac only after it happens to hear a Mac broadcast. With the hardware address the
// helper gave over the cable, a static entry for one request's length skips ARP. Added only when lwIP has no entry
// of its own and removed after, so a stale address (a rotated private Wi-Fi address) costs one try.
inline bool us_arp_pin(const IPAddress &ip, const UsMac &mac) {
  uint8_t hw[6];
  if (!us_hw_parse(mac.hw, hw)) return false;
  ip4_addr_t a;
  a.addr = uint32_t(ip);
  eth_addr m;
  memcpy(m.addr, hw, 6);
  struct eth_addr *had;
  const ip4_addr_t *hadIp;
  LOCK_TCPIP_CORE();
  const bool pinned = etharp_find_addr(nullptr, &a, &had, &hadIp) < 0 && etharp_add_static_entry(&a, &m) == ERR_OK;
  UNLOCK_TCPIP_CORE();
  return pinned;
}

inline void us_arp_unpin(const IPAddress &ip) {
  ip4_addr_t a;
  a.addr = uint32_t(ip);
  LOCK_TCPIP_CORE();
  etharp_remove_static_entry(&a);
  UNLOCK_TCPIP_CORE();
}

inline UsNet us_request_to(const IPAddress &ip, const UsMac &m, const char *method, const char *path, String *body);

// One request to paired Mac i's helper over Wi-Fi. The key goes out only after the certificate matched the pinned
// fingerprint.
inline UsNet us_request(int i, const char *method, const char *path, String *body) {
  if (i < 0 || i >= US_MACS) return USN_NOTFOUND;
  const UsMac m = g_usMacs[i];  // a copy: the phone page may unpair it meanwhile
  if (!us_used(m)) return USN_NOTFOUND;
  const IPAddress ip = us_resolve(m, i);
  if (ip == IPAddress()) return USN_NOTFOUND;
  const bool pinned = us_arp_pin(ip, m);
  const UsNet r = us_request_to(ip, m, method, path, body);
  if (pinned) us_arp_unpin(ip);
  return r;
}

inline UsNet us_request_to(const IPAddress &ip, const UsMac &m, const char *method, const char *path, String *body) {
  NetworkClientSecure c;
  c.setInsecure();  // no CA for a self-signed certificate: the fingerprint below is the check
  c.setTimeout(US_READ_MS);
  if (!c.connect(ip, m.port, US_CONNECT_MS)) {
    Serial.printf("[usage] connect %s:%d failed\n", ip.toString().c_str(), m.port);
    return USN_NOTFOUND;
  }
  uint8_t fp[32];
  char hex[65];
  if (!c.getFingerprintSHA256(fp)) { c.stop(); return USN_CERT; }
  for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", fp[i]);
  if (strcmp(m.fp, hex)) { c.stop(); Serial.println("[usage] certificate doesn't match: key not sent"); return USN_CERT; }
  c.printf("%s %s HTTP/1.0\r\nHost: heysticky-helper\r\nAuthorization: Bearer %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
           method, path, m.key);
  const String status = c.readStringUntil('\n');
  while (c.connected() || c.available()) {
    const String h = c.readStringUntil('\n');
    if (h.length() <= 1) break;  // blank line: headers done
  }
  if (body) *body = c.readString();
  c.stop();
  const int code = status.substring(9, 12).toInt();
  if (code != 200) Serial.printf("[usage] reply \"%s\"\n", status.c_str());
  return code == 200 ? USN_OK : code == 404 ? USN_FORGOT : USN_NOTFOUND;
}

// One reading over the cable: wait for the helper's next WANT? (yes), then its signed USAGE line.
inline UsNet us_usb_fetch(String &body) {
  const uint32_t t0 = millis();
  g_usUsbGot = g_usSaidYes = false;
  g_usWant = true;
  while (g_usRun && !g_usUsbGot) {
    const uint32_t gone = millis() - t0;
    if ((!g_usSaidYes && gone > US_USB_GAP_MS) || gone > US_USB_GAP_MS + US_READ_MS) break;  // no helper / no reading
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  g_usWant = false;
  if (!g_usUsbGot) {
    Serial.printf("[usage] %s on the cable\n", g_usSaidYes ? "no reading" : "no helper");
    return USN_NOTFOUND;
  }
  xSemaphoreTake(g_usLock, portMAX_DELAY);
  body = g_usUsbBody;
  g_usUsbBody = String();
  xSemaphoreGive(g_usLock);
  return USN_OK;
}

inline void us_task(void *) {
  uint32_t last = 0;
  bool first = true;
  uint8_t fails = 0;
  bool gone = false;  // the last cable fetch heard no helper at all
  while (g_usRun) {
    // gone + a WANT? since: the helper is back (Mac woke, service restarted), so don't sit out US_EVERY_MS
    if (first || g_usNow || (gone && int32_t(g_usUsbAt - last) > 0) ||
        millis() - last >= (fails && fails < US_FAILS_SHOWN ? US_RETRY_MS : US_EVERY_MS)) {
      first = false;
      g_usNow = false;
      last = millis();
      String body;
      UsReading u;
      const bool cable = !us_wifi() || (g_plugged && g_usUsbAt && millis() - g_usUsbAt < US_USB_GAP_MS);
      const int wi = us_sel();
      UsNet r = cable ? us_usb_fetch(body) : us_request(wi, "GET", "/usage", &body);
      if (r == USN_FORGOT) g_usLost = int8_t(wi);  // the main loop drops that Mac
      gone = cable && r == USN_NOTFOUND && !g_usSaidYes;
      if (r == USN_OK && !us_parse(body.c_str(), u)) { r = USN_NOTFOUND; Serial.printf("[usage] unreadable reply (%u bytes)\n", body.length()); }
      fails = r == USN_NOTFOUND ? min<uint8_t>(fails + 1, US_FAILS_SHOWN) : 0;  // a slip right after Wi-Fi joins: retry soon, keep "Connecting…"
      xSemaphoreTake(g_usLock, portMAX_DELAY);
      if (r != USN_NOTFOUND || fails == US_FAILS_SHOWN) g_usNet = r;
      if (r == USN_OK) { u.cable = cable; g_us = u; g_usHave = true; }
      xSemaphoreGive(g_usLock);
      g_usDirty = true;
      Serial.printf("[usage] fetch %d over %s, claude %d, codex %d, gemini %d\n", r, cable ? "cable" : "Wi-Fi",
                    u.claude.state, u.codex.state, u.gemini.state);
    }
    vTaskDelay(pdMS_TO_TICKS(250));
  }
  Serial.println("[usage] stopped");
  g_usTask = nullptr;
  vTaskDelete(nullptr);
}

// Runs while 10 is open and paired; stops when it closes.
inline void usage_run(bool want) {
  if (!g_usLock) g_usLock = xSemaphoreCreateMutex();
  want = want && us_paired();
  if (want) {
    g_usRun = true;
    if (!g_usTask) xTaskCreatePinnedToCore(us_task, "usage", 8192, nullptr, 1, &g_usTask, 0);
  } else g_usRun = false;
}

inline void usage_now(UsReading &u, bool &have, UsNet &net) {  // a copy for drawing
  if (!g_usLock) { have = false; net = USN_NONE; return; }
  xSemaphoreTake(g_usLock, portMAX_DELAY);
  u = g_us;
  have = g_usHave;
  net = g_usNet;
  xSemaphoreGive(g_usLock);
}

// ---------- phone page (06x, 06x1) ----------
inline const char *us_state_word(UsState s) {
  return s == US_OK ? "ok" : s == US_SIGNIN ? "signin" : s == US_MISSING ? "missing" : s == US_ERROR ? "error" : "";
}

inline void api_usage() {
  JsonDocument d;
  d["paired"] = us_paired();
  const int s = us_sel();
  d["sel"] = s;  // the Mac read over Wi-Fi
  JsonArray macs = d["macs"].to<JsonArray>();
  for (int i = 0; i < US_MACS; i++) {
    if (!us_used(g_usMacs[i])) continue;
    JsonObject o = macs.add<JsonObject>();
    o["i"] = i;
    o["name"] = g_usMacs[i].name;
  }
  UsReading u;
  bool have;
  UsNet net;
  usage_now(u, have, net);
  d["at"] = have ? u.at : 0;
  d["claude"] = us_state_word(u.claude.state);
  d["codex"] = us_state_word(u.codex.state);
  d["gemini"] = us_state_word(u.gemini.state);
  d["reached"] = net == USN_OK;
  d["wifi"] = us_wifi();
  String out;
  serializeJson(d, out);
  g_web.send(200, "application/json", out);
}

inline void api_usage_unpair() {  // a Mac's bin on 06x1 (i): tell its helper, then forget it here either way
  const int i = g_web.hasArg("i") ? g_web.arg("i").toInt() : us_sel();
  if (i < 0 || i >= US_MACS || !us_used(g_usMacs[i])) return api_reply(400, "No such Mac");
  if (WiFi.status() == WL_CONNECTED) us_request(i, "POST", "/unpair", nullptr);
  us_drop(i);
  api_reply(200, "OK");
}

inline void api_usage_wifi() {  // 06x1 "Wi-Fi Mode" (on) and the Mac it reads from (mac), saved as they change
  if (g_web.hasArg("mac")) {
    const int i = g_web.arg("mac").toInt();
    if (i < 0 || i >= US_MACS || !us_used(g_usMacs[i])) return api_reply(400, "No such Mac");
    cfg_set("us_sel", String(i));
  }
  if (g_web.hasArg("on")) cfg_set("us_wifi", g_web.arg("on") == "1" ? "1" : "0");
  g_usNow = true;  // try the new link at once
  api_reply(200, "OK");
}

inline volatile bool g_usOpenReq = false;  // Add a Mac on 06x1: the main loop opens AI Usage, ready for a pairing offer

inline void api_usage_open() {
  g_usOpenReq = true;
  api_reply(200, "OK");
}

inline void usage_routes() {
  g_web.on("/api/usage/open", HTTP_POST, api_usage_open);
  g_web.on("/api/usage/wifi", HTTP_POST, api_usage_wifi);
  g_web.on("/api/usage", HTTP_GET, api_usage);
  g_web.on("/api/usage/unpair", HTTP_POST, api_usage_unpair);
}
