// Host check for heysticky/usage_parse.h. Run from the repo root:
//   c++ -std=c++17 -I heysticky -I "$(ls -d ~/Library/Arduino15/internal/ArduinoJson_7.4.3_*/ArduinoJson/src)" \
//       tools/usage_test.cpp -o /tmp/usage_test && /tmp/usage_test
#include <cassert>
#include <cstdio>
#include "usage_parse.h"

static bool eq(const char *a, const char *b) {
  if (strcmp(a, b)) { printf("got \"%s\", want \"%s\"\n", a, b); return false; }
  return true;
}

int main() {
  char b[48];
  // The helper's reply on this Mac (2026-12-02): Codex free plan, one 30-day window; Claude Code needs /login.
  UsReading r;
  assert(us_parse(R"({"v":1,"at":1796178720,"mac":"David's MacBook Air 13",
    "codex":{"state":"ok","plan":"Free","w":[[43200,5,1796290030]]},"claude":{"state":"signin","plan":"Pro"}})", r));
  assert(r.at == 1796178720 && eq(r.mac, "David's MacBook Air 13"));
  assert(r.codex.state == US_OK && r.codex.n == 1 && eq(r.codex.plan, "Free"));
  assert(r.codex.w[0].mins == 43200 && r.codex.w[0].pct == 5 && r.codex.w[0].reset == 1796290030);
  assert(r.claude.state == US_SIGNIN && r.claude.n == 0 && eq(r.claude.plan, "Pro"));

  // Two windows, a percentage out of range, a third window ignored, "ok" with nothing to show = sign in.
  assert(us_parse(R"({"v":1,"at":1,"mac":"M","claude":{"state":"ok","plan":"Max","w":[[300,142,0],[10080,-3,99],[1,1,1]]},
    "codex":{"state":"ok","w":[]}})", r));
  assert(r.claude.n == 2 && r.claude.w[0].pct == 100 && r.claude.w[0].reset == 0 && r.claude.w[1].pct == 0);
  assert(r.codex.state == US_SIGNIN);
  assert(us_parse(R"({"v":1,"claude":{"state":"missing"},"codex":{"state":"error"}})", r));
  assert(r.claude.state == US_MISSING && r.codex.state == US_ERROR && r.gemini.state == US_NONE);  // older helper omits gemini
  assert(us_parse(R"({"v":1,"at":2,"mac":"M","gemini":{"state":"ok","plan":"Pro","w":[[300,28,100],[10080,19,200]],"w2":[[300,64,150],[10080,51,200]]}})", r));
  assert(r.gemini.state == US_OK && eq(r.gemini.plan, "Pro") && r.gemini.n == 2 && r.gemini.n2 == 2);
  assert(r.gemini.w[0].pct == 28 && r.gemini.w[1].pct == 19 && r.gemini.w2[0].pct == 64 && r.gemini.w2[1].pct == 51);
  assert(us_parse(R"({"v":1,"gemini":{"state":"ok","w":[],"w2":[[300,50,100]]}})", r));
  assert(r.gemini.state == US_OK && r.gemini.n == 0 && r.gemini.n2 == 1);
  assert(!us_parse(R"({"v":2})", r) && !us_parse("not json", r));

  // Window names (Figma 10, 10a).
  assert(eq(us_window_name(300, false, b, sizeof b), "5-hour") && eq(us_window_name(300, true, b, sizeof b), "5 giờ"));
  assert(eq(us_window_name(10080, false, b, sizeof b), "Weekly") && eq(us_window_name(10080, true, b, sizeof b), "Hằng tuần"));
  assert(eq(us_window_name(43200, false, b, sizeof b), "30-day") && eq(us_window_name(43200, true, b, sizeof b), "30 ngày"));
  assert(eq(us_window_name(45, false, b, sizeof b), "45-min"));

  // Countdowns: rounded up to the minute.
  assert(eq(us_left(38 * 60, false, b, sizeof b), "38m") && eq(us_left(38 * 60 - 30, true, b, sizeof b), "38p"));
  assert(eq(us_left(2 * 3600 + 14 * 60, false, b, sizeof b), "2h 14m") && eq(us_left(2 * 3600 + 14 * 60, true, b, sizeof b), "2g 14p"));
  assert(eq(us_left((2 * 24 + 17) * 3600, false, b, sizeof b), "2d 17h") && eq(us_left((2 * 24 + 17) * 3600, true, b, sizeof b), "2n 17g"));
  assert(eq(us_left(-5, false, b, sizeof b), "0m"));

  // Reset clock time: same-day form within 24 h, weekday form after.
  tm t = {};
  t.tm_hour = 16; t.tm_min = 10; t.tm_wday = 3;
  assert(eq(us_when(t, 3600, false, b, sizeof b), "at 4:10 PM") && eq(us_when(t, 3600, true, b, sizeof b), "lúc 4:10 PM"));
  t.tm_hour = 7; t.tm_min = 0; t.tm_wday = 6;
  assert(eq(us_when(t, 3 * 86400, false, b, sizeof b), "Sat 7:00 AM") && eq(us_when(t, 3 * 86400, true, b, sizeof b), "T7 7:00 AM"));
  t.tm_hour = 0; t.tm_min = 5; t.tm_wday = 0;
  assert(eq(us_when(t, 2 * 86400, false, b, sizeof b), "Sun 12:05 AM") && eq(us_when(t, 2 * 86400, true, b, sizeof b), "CN 12:05 AM"));

  // "Updated … ago".
  assert(eq(us_ago(20, false, b, sizeof b), "Updated just now") && eq(us_ago(75, false, b, sizeof b), "Updated 1 min ago"));
  assert(eq(us_ago(75, true, b, sizeof b), "Cập nhật 1 phút trước") && eq(us_ago(3 * 3600 + 5, false, b, sizeof b), "Updated 3 h ago"));

  // Pairing line from the helper.
  UsPairReq p;
  const char *k = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
  char line[300];
  snprintf(line, sizeof line, "HEYSTICKY PAIR %s %s 8767 MacBook-Air.local 192.168.0.12 RGF2aWQncyBNYWNCb29r", k, k);
  assert(us_pair_parse(line, p) && p.port == 8767 && eq(p.host, "MacBook-Air.local") && eq(p.ip, "192.168.0.12"));
  snprintf(line, sizeof line, "HEYSTICKY PAIR %.63s %s 8767 h 1.2.3.4 x", k, k);
  assert(!us_pair_parse(line, p));  // key too short
  snprintf(line, sizeof line, "HEYSTICKY PAIR %s %s 0 h 1.2.3.4 x", k, k);
  assert(!us_pair_parse(line, p));  // no port
  snprintf(line, sizeof line, "HEYSTICKY PAIR %s %sZ 8767 h 1.2.3.4 x", k, k);
  assert(!us_pair_parse(line, p));  // fingerprint too long
  snprintf(line, sizeof line, "HEYSTICKY PAIR %s %s 8767 h 1.2.3.4 x be:ab:f8:b8:ef:88", k, k);
  uint8_t hw[6];
  assert(us_pair_parse(line, p) && eq(p.hw, "be:ab:f8:b8:ef:88") && us_hw_parse(p.hw, hw) && hw[0] == 0xbe && hw[5] == 0x88);
  assert(!us_hw_parse("-", hw) && !us_hw_parse("be:ab:f8:b8:ef", hw) && !us_hw_parse("be:ab:f8:b8:ef:zz", hw));

  // Cable link lines.
  UsWant w;
  snprintf(line, sizeof line, "HEYSTICKY WANT? 172.25.1.176 be:ab:f8:b8:ef:88 %s", k);
  assert(us_want_parse(line, w) && eq(w.msg, "172.25.1.176 be:ab:f8:b8:ef:88") && eq(w.sig, k));
  snprintf(line, sizeof line, "HEYSTICKY WANT? - - %s", k);
  assert(us_want_parse(line, w) && eq(w.msg, "- -"));  // no Wi-Fi on the Mac: still signed, nothing saved
  assert(!us_want_parse("HEYSTICKY WANT? 1.2.3.4 - abc", w));
  char sig[65];
  snprintf(line, sizeof line, "HEYSTICKY USAGE %s {\"v\":1}", k);
  const char *js = us_usage_json(line, sig);
  assert(js && eq(js, "{\"v\":1}") && eq(sig, k));
  snprintf(line, sizeof line, "HEYSTICKY USAGE %.63s {\"v\":1}", k);
  assert(!us_usage_json(line, sig));  // short signature

  // Paired Macs: where a pairing goes, and the flash JSON.
  UsMac m[US_MACS];
  auto mac = [&](int i, const char *host, long seq) {
    snprintf(m[i].key, 65, "%s", k); snprintf(m[i].fp, 65, "%s", k); snprintf(m[i].host, 64, "%s", host);
    m[i].port = 8767; m[i].seq = seq;
  };
  assert(us_slot_for(m, "A.local") == 0 && us_next_seq(m) == 1);  // none yet
  mac(0, "A.local", 1);
  assert(us_slot_for(m, "A.local") == 0);   // same Mac again (reinstalled helper): its own slot
  assert(us_slot_for(m, "B.local") == 1);   // another Mac: a free slot
  mac(1, "B.local", 2), mac(2, "C.local", 3);
  assert(us_slot_for(m, "D.local") == 0 && us_next_seq(m) == 4);  // full: the one paired longest ago
  m[0].seq = 4;
  assert(us_slot_for(m, "D.local") == 1);
  assert(us_slot_for(m, "C.local") == 2);
  m[1] = UsMac();
  assert(us_slot_for(m, "D.local") == 1);   // a gap after an unpair is reused
  assert(us_next_mac(m, 0) == 2 && us_next_mac(m, 2) == 0);  // "Read from" skips the gap and goes round
  assert(us_next_mac(m, -1) == 0 && us_next_mac(m, 1) == 2);  // none picked yet / the picked one was unpaired
  UsMac none[US_MACS];
  assert(us_next_mac(none, 0) == -1);
  char js2[512];
  assert(us_mac_json(m[2], js2, sizeof js2) > 0);
  UsMac back;
  assert(us_mac_parse(js2, back) && eq(back.host, "C.local") && eq(back.key, k) && back.port == 8767 && back.seq == 3);
  assert(eq(back.name, "Mac"));             // no name saved: "Mac"
  assert(!us_mac_parse("", back) && !us_mac_parse("{\"key\":\"x\"}", back) && !us_used(back));

  puts("usage_test: all passed");
}
