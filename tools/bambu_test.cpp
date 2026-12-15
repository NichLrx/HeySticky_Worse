// Host check for heysticky/bambu_parse.h. Run from the repo root (ArduinoJson comes from the pinned Arduino profile):
//   c++ -std=c++17 -I heysticky -I "$(ls -d ~/Library/Arduino15/internal/ArduinoJson_7.4.3_*/ArduinoJson/src)" \
//       tools/bambu_test.cpp -o /tmp/bambu_test && /tmp/bambu_test
#include <cassert>
#include <cstdio>
#include "bambu_parse.h"

static void merge(BambuState &s, const char *json) {
  JsonDocument d;
  assert(!deserializeJson(d, json));
  bambu_merge(s, d["print"].as<JsonObjectConst>());
}

int main() {
  BambuState s;
  assert(!strcmp(bambu_label(s), "Connecting"));
  assert(!bambu_printing(s));

  // pushall from new firmware: packed temps under "device", AMS 2 Pro with humidity_raw
  merge(s, R"({"print":{"gcode_state":"RUNNING","stg_cur":0,"mc_percent":64,"mc_remaining_time":112,
    "layer_num":142,"total_layer_num":386,"subtask_name":"fox_lowpoly","task_id":"123456",
    "device":{"extruder":{"info":[{"id":0,"temp":14418139}]},"bed":{"info":{"temp":4259905}},
              "ctc":{"info":{"temp":38}},"airduct":{"modeCur":0}},
    "ams":{"tray_now":"1","ams":[{"id":"0","humidity":"4","humidity_raw":"21","temp":"26.3",
      "tray":[{"id":"0","remain":82,"tray_type":"PLA"},{"id":"1","remain":47,"tray_type":"PETG"},
              {"id":"2","remain":12,"tray_type":"PLA"},{"id":"3","remain":-1,"tray_type":"TPU"}]}]}}})");
  assert(!strcmp(bambu_label(s), "Printing") && bambu_printing(s));
  assert(s.percent == 64 && s.minutes == 112 && s.layer == 142 && s.layers == 386);
  assert(s.nozzle == 219 && s.nozzleT == 220);  // 14418139 = 220 << 16 | 219
  assert(s.bed == 65 && s.bedT == 65 && s.chamber == 38 && s.air == 0);
  assert(s.ams && s.amsTemp == 26 && s.amsHum == 21 && s.slot == 1);
  assert(s.tray[0].remain == 82 && !strcmp(s.tray[1].type, "PETG") && s.tray[3].remain == -1);
  assert(bambu_detail(s) == "fox_lowpoly");
  assert(bambu_duration(s.minutes) == "1h 52m" && bambu_duration(52) == "52m" && bambu_duration(-1) == "--");
  assert(bambu_deg(s.nozzle) == "219°C" && bambu_deg(BAMBU_NONE) == "--");

  // a partial update keeps everything it doesn't mention
  merge(s, R"({"print":{"mc_percent":65,"layer_num":143}})");
  assert(s.percent == 65 && s.layer == 143 && s.nozzle == 219 && s.tray[1].remain == 47 && !strcmp(s.job, "fox_lowpoly"));

  // old firmware: plain temperature keys
  BambuState old;
  merge(old, R"({"print":{"gcode_state":"PREPARE","stg_cur":7,"nozzle_temper":180.4,"nozzle_target_temper":220,
    "bed_temper":59.6,"bed_target_temper":60,"chamber_temper":31,"subtask_name":"cube"}})");
  assert(old.nozzle == 180 && old.nozzleT == 220 && old.bed == 60 && old.bedT == 60 && old.chamber == 31);
  assert(bambu_detail(old) == "Heating nozzle");  // the step, not the file, while preparing
  assert(!strcmp(bambu_label(old), "Preparing"));
  merge(old, R"({"print":{"gcode_state":"PAUSE","stg_cur":999}})");
  assert(bambu_detail(old) == "cube");  // unknown step: the file name

  // empty slot, external spool, the 1-5 humidity level only
  merge(s, R"({"print":{"ams":{"tray_now":"254","ams":[{"id":"0","humidity":"3","temp":"0.0","tray":[{"id":"2"}]}]}}})");
  assert(s.slot == -1 && s.tray[2].type[0] == 0 && s.tray[2].remain == -1 && s.amsTemp == 26);

  merge(s, R"({"print":{"gcode_state":"IDLE"}})");
  assert(!bambu_printing(s) && !strcmp(bambu_label(s), "Idle"));

  // warnings and errors
  assert(bambu_alert(s).level == BB_OK);
  merge(s, R"({"print":{"hms":[{"attr":50331904,"code":196615},{"attr":201327360,"code":196619}]}})");  // common + "inspecting"
  BambuAlert a = bambu_alert(s);
  assert(s.hms.size() == 1 && a.level == BB_WARN && !strcmp(a.code, "0300_0100_0003_0007") && !*bambu_text(a));
  assert(!strcmp(bambu_alert_title(a), "Warning"));
  merge(s, R"({"print":{"hms":[{"attr":50331904,"code":196615},{"attr":"117440768","code":"65543"}]}})");  // + fatal
  a = bambu_alert(s);
  assert(a.level == BB_ERROR && !strcmp(a.code, "0700_0100_0001_0007"));
  merge(s, R"({"print":{"print_error":117538833}})");  // 0x07018011: AMS B ran out -> the AMS A text
  a = bambu_alert(s);
  assert(a.level == BB_ERROR && !strcmp(a.code, "0701_8011") && !strcmp(bambu_text(a), "AMS filament ran out"));
  merge(s, R"({"print":{"print_error":134184977}})");  // 0x07FF8011: external spool
  assert(!strcmp(bambu_text(bambu_alert(s)), "External spool ran out"));
  merge(s, R"({"print":{"mc_percent":66}})");  // a partial report keeps the error
  assert(bambu_alert(s).err == 0x07FF8011);
  merge(s, R"({"print":{"print_error":0,"hms":[]}})");
  assert(bambu_alert(s).level == BB_OK && s.hms.empty());
  // a closed (or hidden) error must not hide the warning behind it: the P2S's 0500_0500_0002_0023 and the open door
  merge(s, R"({"print":{"hms":[{"attr":83887360,"code":131107},{"attr":50370048,"code":196609}]}})");
  assert(!strcmp(bambu_alert(s).code, "0500_0500_0002_0023"));
  a = bambu_alert(s, [](const BambuAlert &x) { return !strcmp(x.code, "0500_0500_0002_0023"); });
  assert(a.level == BB_WARN && !strcmp(a.code, "0300_9600_0003_0001"));
  assert(bambu_alert(s, [](const BambuAlert &) { return true; }).level == BB_OK);
  int n = 0;
  bambu_each(s, [&](const BambuAlert &, int) { n++; });
  assert(n == 2);
  assert(bambu_has(s, "0300_9600_0003_0001") && !bambu_has(s, "0300_400C"));
  merge(s, R"({"print":{"hms":[{"attr":83887360,"code":131107}]}})");  // the door closed
  assert(!bambu_has(s, "0300_9600_0003_0001") && bambu_has(s, "0500_0500_0002_0023"));
  // 09g / 09h: the count and the list, worst first, internal ones left out
  merge(s, R"({"print":{"print_error":50348044,"hms":[{"attr":50370048,"code":196609},{"attr":117609984,"code":131074},{"attr":83887360,"code":131107}]}})");
  {
    const auto internal = [](const BambuAlert &x) { return !strcmp(x.code, "0500_0500_0002_0023"); };
    const std::vector<BambuAlert> v = bambu_alerts(s, internal);
    assert(v.size() == 3);
    assert(!strcmp(v[0].code, "0300_400C") && v[0].level == BB_ERROR);           // print_error first
    assert(!strcmp(v[1].code, "0702_9600_0002_0002") && v[1].level == BB_ERROR); // then serious
    assert(!strcmp(v[2].code, "0300_9600_0003_0001") && v[2].level == BB_WARN);  // then common
    assert(bambu_alerts(s, [](const BambuAlert &) { return false; }).size() == 4);
    assert(bambu_alerts(s, [](const BambuAlert &) { return true; }).empty());
  }
  merge(s, R"({"print":{"print_error":0,"hms":[]}})");
  merge(s, R"({"print":{"hms":[]}})");

  // every warning is kept (no fixed 4), so the badge and 09h show them all
  merge(s, R"({"print":{"hms":[{"attr":1,"code":196609},{"attr":2,"code":196609},{"attr":3,"code":196609},)"
           R"({"attr":4,"code":196609},{"attr":5,"code":196609},{"attr":6,"code":65537}]}})");
  assert(s.hms.size() == 6 && bambu_alerts(s, [](const BambuAlert &) { return false; }).size() == 6);
  assert(bambu_alerts(s, [](const BambuAlert &) { return false; })[0].level == BB_ERROR);  // the fatal one first
  merge(s, R"({"print":{"hms":[]}})");

  // 09h pages: top 128, gap 16, all on one page down to 784, else each page ends above 742
  using P = std::vector<int>;
  assert(bambu_pages({}, 128, 16, 784, 742) == P{0});
  assert(bambu_pages({102, 102, 102, 102, 102}, 128, 16, 784, 742) == P{0});  // 5 short cards fit (ends at 718)
  assert(bambu_pages({180, 180, 180}, 128, 16, 784, 742) == P{0});            // ends at 716
  assert(bambu_pages({180, 180, 180, 180}, 128, 16, 784, 742) == (P{0, 3}));  // 4th starts page 2
  assert(bambu_pages({180, 180, 180, 102}, 128, 16, 784, 742) == (P{0, 3}));  // 716 + 16 + 102 = 834 is past 784
  assert(bambu_pages({180, 180, 180, 180, 180, 180, 180}, 128, 16, 784, 742) == (P{0, 3, 6}));
  assert(bambu_pages({900, 900}, 128, 16, 784, 742) == (P{0, 1}));  // a card taller than a page still gets one

  // Bambu's list for one printer model (e.bambulab.com/query.php), in its own format
  {
    const char *body = R"({"result":0,"data":{"device_hms":{"ver":1,"en":[{"ecode":"0500050000020023","intro":""},)"
                       R"({"ecode":"0300960000030001","intro":"Front door open. Please stay safe while printing."},)"
                       R"({"ecode":"0300960000030002","intro":"Use \"Settings\" > Print Options \/ door {ok}"}]},)"
                       R"("device_error":{"ver":1,"en":[{"ecode":"0300400c","intro":"The task was canceled."},)"
                       R"({"ecode":"03004056","intro":""},{"ecode":"03004056","intro":"Shown in another section"}]}}})";
    std::string t;
    assert(bambu_list_text(body, "0300_9600_0003_0001", t) == BB_TEXT && t == "Front door open. Please stay safe while printing.");
    assert(bambu_list_text(body, "0500_0500_0002_0023", t) == BB_INTERNAL);  // empty text: Bambu Handy hides it
    assert(bambu_list_text(body, "0300_9600_0003_0002", t) == BB_TEXT && t == "Use \"Settings\" > Print Options / door {ok}");
    assert(bambu_list_text(body, "0300_400C", t) == BB_TEXT && t == "The task was canceled.");  // lower-case hex
    assert(bambu_list_text(body, "0300_4056", t) == BB_TEXT && t == "Shown in another section");
    assert(bambu_list_text(body, "0300_9600", t) == BB_NOT_LISTED);  // a prefix of a longer code is not a match
    assert(bambu_list_text(body, "0300_9600_0003_000", t) == BB_NOT_LISTED);
    assert(bambu_list_text("", "0300_400C", t) == BB_NOT_LISTED);
  }

  // Vietnamese
  g_vi = true;
  merge(s, R"({"print":{"print_error":50364420}})");  // 0x03008004
  assert(!strcmp(bambu_text(bambu_alert(s)), "Filament ran out"));  // English in both languages
  assert(!strcmp(bambu_alert_title(bambu_alert(s)), "Lỗi"));
  merge(s, R"({"print":{"print_error":0}})");
  assert(!strcmp(bambu_label(s), "Đang chờ") && bambu_duration(112) == "1g 52p");
  g_vi = false;

  // sign-in replies
  std::string tok, tfa;
  assert(bambu_login_reply(200, R"({"accessToken":"abc","refreshToken":"r"})", tok, tfa) == BL_TOKEN && tok == "abc");
  assert(bambu_login_reply(200, R"({"accessToken":"","loginType":"verifyCode"})", tok, tfa) == BL_CODE);
  assert(bambu_login_reply(200, R"({"accessToken":"","loginType":"tfa","tfaKey":"k1"})", tok, tfa) == BL_TFA && tfa == "k1");
  assert(bambu_login_reply(400, R"({"code":2,"error":"Incorrect code"})", tok, tfa) == BL_WRONG);
  assert(bambu_login_reply(400, "Incorrect password", tok, tfa) == BL_WRONG);
  assert(bambu_login_reply(500, "oops", tok, tfa) == BL_ERROR);

  // {"username":"u_1234567890"} base64url, no padding
  assert(bambu_jwt_user("eyJhbGciOiJIUzI1NiJ9.eyJ1c2VybmFtZSI6InVfMTIzNDU2Nzg5MCJ9.sig") == "u_1234567890");
  assert(bambu_jwt_user("not-a-jwt") == "");

  puts("bambu_test: all passed");
}
