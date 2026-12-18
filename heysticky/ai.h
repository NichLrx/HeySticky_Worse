// AI calls on the Sticky (PLAN_AI.md): speech-to-text, then sorting into to-dos or a note.
// Both are OpenAI-style POSTs over HTTPS, certificates checked with the core's root CA bundle.
// They run in their own task (ai_start) so 05a can animate; settings and the card are read before it starts,
// so the task touches neither flash nor the SD/panel SPI bus.
#pragma once
#include <NetworkClientSecure.h>
#include <HTTPClient.h>
#include "net.h"
#include "mic.h"
#include "ai_parse.h"

constexpr uint32_t AI_TIMEOUT_MS = 30000;  // calibration knob: a 60 s clip takes a few seconds to upload and transcribe

enum AiFail : uint8_t { AF_NONE, AF_SHORT, AF_NONET, AF_NOKEY, AF_STT, AF_EMPTY, AF_AI, AF_REPLY, AF_NOMATCH };

struct AiCfg {
  String sttUrl, sttModel, sttKey, url, model, key, instr;
  Route sttRoute, route;  // OpenRouter only: zdr + the 06h1 / 06h2 provider choice
  bool plain = false;  // 06h Plain text: a note keeps the exact transcript, the AI only picks to-do or note
};

inline AiCfg ai_cfg() {  // an empty AI URL or key means the speech-to-text one
  AiCfg c{cfg_get("stt_url", AI_URL_DEF), cfg_get("stt_model", STT_MODEL_DEF), cfg_get("stt_key"),
          cfg_get("ai_url"), cfg_get("ai_model"), cfg_get("ai_key"), ""};
  if (c.url.isEmpty()) c.url = c.sttUrl;
  if (c.key.isEmpty()) c.key = c.sttKey;
  if (c.model.isEmpty()) c.key = "";  // AI not added on 06h2 (or deleted): 05d "AI key missing"
  c.sttRoute = {is_openrouter(c.sttUrl), "", cfg_get("stt_order")};
  const String order = cfg_get("ai_order");  // 06h2 Advanced: a Provider list wins over Mode
  c.route = {is_openrouter(c.url), order.isEmpty() ? cfg_get("ai_sort") : String(), order, cfg_get("ai_zdr", "1") != "0"};
  c.plain = cfg_get("ai_plain") == "1";
  if (g_sdOk && !c.plain && cfg_get("ai_instr", "1") == "1") {  // 06h Note instructions toggle
    File f = SD.open(NOTE_INSTR_PATH);
    if (f) { c.instr = read_upto(f, NOTE_INSTR_MAX * 4); f.close(); }
  }
  return c;
}

// POST body (n bytes) to url; reply holds the answer. Returns the HTTP status, or < 0 when there was no answer.
inline int ai_post(const String &url, const String &key, const String &ctype, const uint8_t *body, size_t n, String &reply) {
  NetworkClientSecure tls;
  NetworkClient plain;  // http:// for a self-hosted server on the home network
  tls.useBuiltinCACertBundle();
  HTTPClient http;
  http.setTimeout(AI_TIMEOUT_MS);
  http.setConnectTimeout(10000);
  if (!http.begin(url.startsWith("https://") ? (NetworkClient &)tls : plain, url)) return -1;
  http.addHeader("Authorization", "Bearer " + key);
  http.addHeader("Content-Type", ctype);
  const uint32_t t0 = millis();
  const int code = http.sendRequest("POST", (uint8_t *)body, n);
  reply = code > 0 ? http.getString() : String();
  http.end();
  Serial.printf("[ai] POST %s: %d in %lu ms, %u bytes up, %u down\n", url.c_str(), code, millis() - t0, unsigned(n), reply.length());
  if (code != 200) Serial.printf("[ai] reply: %.300s\n", reply.c_str());
  return code;
}

// The take in g_wav (wavSize bytes) -> text. The multipart head and tail are written into the room mic.h keeps around it.
inline int ai_transcribe(const AiCfg &c, size_t wavSize, String &text) {
  const String b = "HeySticky" + String(esp_random(), HEX);
  const String head = mp_head(b, c.sttModel, c.sttRoute), tail = mp_tail(b);
  if (head.length() > MIC_PRE || tail.length() > MIC_POST) return -2;
  uint8_t *start = g_wav - head.length();
  memcpy(start, head.c_str(), head.length());
  memcpy(g_wav + wavSize, tail.c_str(), tail.length());
  String reply;
  const int code = ai_post(c.sttUrl + "/audio/transcriptions", c.sttKey, "multipart/form-data; boundary=" + b, start,
                           head.length() + wavSize + tail.length(), reply);
  if (code == 200) text = ai_text(reply.c_str());
  return code;
}

// Transcript -> to-dos / note / unsure, or (bug: 04t Tell the AI) a bug report.
inline int ai_sort(const AiCfg &c, const String &transcript, const String &now, AiResult &r, bool bug = false, const std::vector<String> *open = nullptr) {
  const String body = ai_body(c.model, c.route, g_vi, now, c.instr, transcript, bug, open);
  String reply;
  const int code = ai_post(c.url + "/chat/completions", c.key, "application/json", (const uint8_t *)body.c_str(), body.length(), reply);
  if (code == 200) {
    const String content = ai_content(reply.c_str());
    r = ai_parse(content);
    Serial.printf("[ai] sorted as %d: %.300s\n", r.kind, content.c_str());
  }
  return code;
}

// ---------- 06h1/06h2 Save: test one service with a tiny request; save it only on a 200 ----------
// Runs inside the web handler, so the page waits on "Testing…" (up to AI_TIMEOUT_MS).
// Reply: {"code": HTTP status or < 0, "msg": the service's error text} or {"why": "stt"|"wifi"} when nothing was sent.
// 06h2 with ZDR on (zdr != "0") and OpenRouter refusing: one more test without ZDR; if that answers, "nozdr": true
// (06h5: the model has no zero-retention host). Nothing is saved then.
inline void api_ai_test() {
  if (!web_ok()) return;
  const bool stt = g_web.arg("svc") == "stt";
  String url = g_web.arg("url"), model = g_web.arg("model"), key = g_web.arg("key"), order = g_web.arg("order"), sort = g_web.arg("sort");
  for (String *s : {&url, &model, &key, &order}) s->trim();
  while (url.endsWith("/")) url.remove(url.length() - 1);
  if (!stt && model.isEmpty()) model = AI_MODEL_DEF;  // 06h2 Model is optional
  if ((stt && url.isEmpty()) || model.isEmpty() || !url_ok(url) || !text_ok(model, 100) || !text_ok(key, 200) || !hosts_ok(order) ||
      (sort.length() && sort != "throughput" && sort != "price"))
    return api_reply(400, "Invalid input");
  String u = url, k = key.length() ? key : cfg_get(stt ? "stt_key" : "ai_key");  // empty key field = keep the saved one
  if (!stt && u.isEmpty()) u = cfg_get("stt_url", AI_URL_DEF);  // the AI's empty URL / key = speech-to-text's
  if (!stt && k.isEmpty()) k = cfg_get("stt_key");
  const bool zdr = stt || g_web.arg("zdr") != "0";  // speech-to-text always asks for zero retention
  Route r = stt ? Route{is_openrouter(u), "", order} : Route{is_openrouter(u), order.isEmpty() ? sort : String(), order, zdr};
  JsonDocument d;
  if (k.isEmpty()) d["why"] = "stt";
  else if (WiFi.status() != WL_CONNECTED) d["why"] = "wifi";
  else {
    String reply;
    int code;
    if (stt) {  // 0.5 s of silence
      const size_t pcm = MIC_RATE;
      const String b = "HeySticky" + String(esp_random(), HEX), head = mp_head(b, model, r), tail = mp_tail(b);
      const size_t n = head.length() + PCM_WAV_HEADER_SIZE + pcm + tail.length();
      uint8_t *buf = (uint8_t *)ps_calloc(1, n);
      if (!buf) return api_reply(500, "No memory");
      const pcm_wav_header_t h = PCM_WAV_HEADER_DEFAULT(pcm, 16, MIC_RATE, 1);
      memcpy(buf, head.c_str(), head.length());
      memcpy(buf + head.length(), &h, PCM_WAV_HEADER_SIZE);
      memcpy(buf + n - tail.length(), tail.c_str(), tail.length());
      code = ai_post(u + "/audio/transcriptions", k, "multipart/form-data; boundary=" + b, buf, n, reply);
      free(buf);
    } else {
      auto chat = [&](const Route &rt, String &out) {
        JsonDocument q;
        q["model"] = model;
        q["max_tokens"] = 16;
        q["messages"][0]["role"] = "user";
        q["messages"][0]["content"] = "Hi";
        route_chat(q, rt);
        String body;
        serializeJson(q, body);
        return ai_post(u + "/chat/completions", k, "application/json", (const uint8_t *)body.c_str(), body.length(), out);
      };
      code = chat(r, reply);
      esp_task_wdt_reset();  // loop watchdog (diag.h): the retry below is a second request of up to 30 s
      if (r.on && r.zdr && code > 0 && code != 200 && code != 401 && code != 403) {
        r.zdr = false;
        String again;
        if (chat(r, again) == 200) d["nozdr"] = true;
      }
    }
    d["code"] = code;
    if (code == 200) {
      const String p = stt ? "stt_" : "ai_";
      cfg_set((p + "url").c_str(), url);
      cfg_set((p + "model").c_str(), model);
      if (key.length()) cfg_set((p + "key").c_str(), key);
      cfg_set((p + "order").c_str(), order);
      if (!stt) {
        cfg_set("ai_sort", sort);
        cfg_set("ai_zdr", zdr ? "1" : "0");
      }
    } else {
      JsonDocument e;
      if (!deserializeJson(e, reply)) {
        JsonVariantConst er = e["error"];
        const char *m = er.is<const char *>() ? er.as<const char *>() : (er["message"] | "");
        d["msg"] = String(m).substring(0, 160);
      }
    }
  }
  send_json(d);
}

// ---------- the job: both calls in a task; the loop polls g_job.done ----------
struct AiJob {
  AiCfg cfg;
  size_t wav = 0;
  String now, text;
  AiResult r;
  int code = 0;
  AiFail fail = AF_NONE;
  bool bug = false;  // 04t Tell the AI: the take is a bug report
  std::vector<String> open;  // the open tasks as sent for a "completed:" memo (texts), and where each sits in g_tasks
  std::vector<int> openIdx;
  volatile bool done = true;
};
inline AiJob g_job;

inline void ai_task(void *) {
  AiJob &j = g_job;
  j.code = ai_transcribe(j.cfg, j.wav, j.text);
  if (j.code != 200) j.fail = AF_STT;
  else if (j.text.isEmpty()) j.fail = AF_EMPTY;
  else {
    Serial.printf("[ai] heard: %s\n", j.text.c_str());
    j.code = ai_sort(j.cfg, j.text, j.now, j.r, j.bug, &j.open);
    if (j.code != 200) j.fail = AF_AI;
    else if (j.r.kind == AI_BAD || ((j.r.kind == AI_BUG) != j.bug && j.r.kind != AI_UNCLEAR)) j.fail = AF_REPLY;
    else if (j.r.kind == AI_UNCLEAR) j.fail = AF_EMPTY;  // mumbling, noise: 05d, not 05b
  }
  j.done = true;
  vTaskDelete(nullptr);
}

// Checks what can be checked without the network; on AF_NONE the task is running.
inline AiFail ai_start(size_t wav, bool bug = false) {
  g_job = AiJob();
  g_job.bug = bug;
  if (!wav || mic_seconds() < 0.5f) return g_job.fail = AF_SHORT;
  if (!wifi_ensure(15000)) return g_job.fail = AF_NONET;  // Wi-Fi is off between uses: joining began when recording did
  g_job.cfg = ai_cfg();
  if (g_job.cfg.sttKey.isEmpty() || g_job.cfg.key.isEmpty()) return g_job.fail = AF_NOKEY;
  for (int i = 0; i < int(g_tasks.size()) && g_job.open.size() < 60; i++)  // snapshot now: the task code is not thread-safe
    if (g_tasks[i].task && !g_tasks[i].done) { g_job.open.push_back(utf8_cut(g_tasks[i].text, 120)); g_job.openIdx.push_back(i); }
  g_job.wav = wav;
  g_job.now = now_key();
  g_job.done = false;
  if (xTaskCreatePinnedToCore(ai_task, "ai", 12288, nullptr, 1, nullptr, 0) != pdPASS) {
    g_job.done = true;
    g_job.code = -3;
    return g_job.fail = AF_AI;
  }
  return AF_NONE;
}
