// Software Update (TASK-13, PLAN §9): latest GitHub Release -> its heysticky-app.bin over HTTPS -> HTTPUpdate writes
// the spare OTA slot -> restart. Rollback: the new image must reach the end of setup() (ota_mark_good) or the
// bootloader goes back to the old one on the next reset.
#pragma once
#include <HTTPUpdate.h>
#include <esp_ota_ops.h>
#include "net.h"
#include "settings.h"

constexpr char OTA_REPO[] = "NichLrx/HeySticky_Worse";  // public repo whose GitHub Releases carry heysticky-app.bin
constexpr char OTA_ASSET[] = "heysticky-app.bin";
constexpr uint32_t OTA_AUTO_GAP_MS = 60UL * 60 * 1000;  // auto checks at most hourly (GitHub: 60 calls/h without a token)

// OTA_USB: newer, but too big for the spare slot of a Sticky installed before v1.3.1 (ota_fits): needs one USB install.
enum OtaState : uint8_t { OTA_IDLE, OTA_CHECKING, OTA_LATEST, OTA_AVAIL, OTA_ERR, OTA_INSTALLING, OTA_FAILED, OTA_USB };
inline OtaState g_ota = OTA_IDLE;
inline String g_otaTag, g_otaUrl;  // latest release and its app .bin
inline int g_otaPct = 0;

inline void ota_mark_good() {
  if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) Serial.printf("[ota] running v%s, marked good\n", FW_VERSION);
}

inline void ota_check() {
  if (!wifi_ensure(10000)) { g_ota = OTA_IDLE; return; }  // Wi-Fi is off until needed
  JsonDocument d;
  if (!http_json(String("https://api.github.com/repos/") + OTA_REPO + "/releases/latest", d)) { g_ota = OTA_ERR; return; }
  g_otaTag = d["tag_name"].as<String>();
  g_otaUrl = "";
  uint32_t size = 0;
  for (JsonObject a : d["assets"].as<JsonArray>())
    if (a["name"] == OTA_ASSET) g_otaUrl = a["browser_download_url"].as<String>(), size = a["size"];
  const bool newer = ver_newer(g_otaTag.c_str(), FW_VERSION);
  const esp_partition_t *next = esp_ota_get_next_update_partition(nullptr);
  const bool fits = next && ota_fits(next->address, next->size, size);
  g_ota = !newer ? OTA_LATEST : !g_otaUrl.length() ? OTA_ERR : fits ? OTA_AVAIL : OTA_USB;  // no app .bin: can't install
  cfg_set("ota_last", String(long(time(nullptr))));
  Serial.printf("[ota] latest %s (running v%s): %s, %u B into 0x%x\n", g_otaTag.c_str(), FW_VERSION,
                newer ? (fits ? "update" : "needs USB install") : "up to date", unsigned(size), next ? unsigned(next->address) : 0);
}

// "Last checked today 9:30 AM" / "Last checked 12/11 9:30 AM"; "" if never (or before the clock was set).
inline String ota_checked_text() {
  const time_t at = cfg_get("ota_last").toInt(), now = time(nullptr);
  if (at < 1700000000) return "";
  struct tm t, n;
  localtime_r(&at, &t);
  localtime_r(&now, &n);
  char d[8];
  strftime(d, sizeof d, "%d/%m", &t);
  const bool today = t.tm_yday == n.tm_yday && t.tm_year == n.tm_year;
  return String(TR("Last checked ", "Kiểm tra lần cuối ")) + (today ? TR("today", "hôm nay") : d) + " " + hm12(t.tm_hour * 60 + t.tm_min);
}

// Downloads and installs g_otaUrl; restarts on success. shown() redraws the screen at each 10% step.
inline void ota_install(void (*shown)()) {
  NetworkClientSecure tls;
  tls.useBuiltinCACertBundle();
  httpUpdate.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);  // GitHub sends the asset from another host
  httpUpdate.rebootOnUpdate(false);
  static int got, size;  // bytes so far, for the failure log
  static uint32_t t0;
  got = size = 0;
  t0 = millis();
  httpUpdate.onProgress([shown](int cur, int total) {
    esp_task_wdt_reset();  // loop watchdog (diag.h): the download takes minutes
    got = cur, size = total;
    const int p = total > 0 ? int(cur * 10LL / total) * 10 : 0;
    if (p != g_otaPct) {
      g_otaPct = p;
      Serial.printf("[ota] %d%% %d/%d B %lu ms heap %u max %u\n", p, cur, total, millis() - t0,
                    heap_caps_get_free_size(MALLOC_CAP_INTERNAL), heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
      shown();
    }
  });
  Serial.printf("[ota] installing %s\n", g_otaTag.c_str());
  if (httpUpdate.update(tls, g_otaUrl) == HTTP_UPDATE_OK) {  // image checked (header + SHA-256) before the slot is switched
    Serial.println("[ota] installed, restarting");
    delay(200);
    ESP.restart();
  }
  // getLastErrorString() always says "Aborted" (runUpdate aborts after any error); getLastError() kept the real code
  // (Update.h UPDATE_ERROR_*, or HTTP_UE_* when < 0).
  Serial.printf("[ota] failed: code %d at %d/%d B after %lu ms, heap %u max %u, wifi %d rssi %d\n", httpUpdate.getLastError(),
                got, size, millis() - t0, heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL), int(WiFi.status()), int(WiFi.RSSI()));
  g_ota = OTA_FAILED;
}

// Checks once each time Wi-Fi comes up (at most hourly). True when the result changed.
inline bool ota_loop() {
  return false;  // no automatic check: it would wake Wi-Fi each time it connects. Settings › Software Update checks on demand.
  static bool was = false;
  static uint32_t last = 0;
  const bool on = WiFi.status() == WL_CONNECTED, up = on && !was;
  was = on;
  if (!up || g_ota == OTA_INSTALLING || (last && millis() - last < OTA_AUTO_GAP_MS)) return false;
  last = millis() | 1;
  ota_check();
  return true;
}
