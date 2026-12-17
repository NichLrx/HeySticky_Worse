// Bambu Lab Monitor screens. Coordinates from Figma: "09 Bambu Lab — Printing" (480x800), its "(horizontal)" copy
// (800x480, picked by the IMU), "09b Idle", "09c Offline", "09a Plug in (on battery)", "09d Not signed in" and
// "09f" (a printer warning or error, in front of the screen until Done).
#pragma once
#include "ui.h"
#include "settings_ui.h"  // set_rotlock
#include "bambu.h"

// ---------- which way up ----------
// Calibration knobs (from the IMU log on the real Sticky): the axis that points down when the Sticky stands on
// its long edge, and the panel rotation for each way round. Portrait stays rotation 1, like every other screen.
constexpr int IMU_LAND_AXIS = 0;          // 0 = x, 1 = y
constexpr uint8_t ROT_LAND_POS = 0, ROT_LAND_NEG = 2;
constexpr float IMU_TILT_RATIO = 1.4f;    // the long-edge axis must beat the other one by this much
inline uint8_t g_bbRot = 1;

// 1 = portrait; 0 / 2 = horizontal. Keeps the last answer while it lies flat or turns. Bambu Lab and AI Usage turn.
inline uint8_t imu_rotation(uint8_t last) {
  if (set_rotlock()) return 1;
  int16_t a[3];
  if (!hw_imu_read(a)) return last;
  const float l = a[IMU_LAND_AXIS], p = a[1 - IMU_LAND_AXIS];
  if (fabsf(l) > fabsf(p) * IMU_TILT_RATIO && fabsf(l) > 8000) return l > 0 ? ROT_LAND_POS : ROT_LAND_NEG;  // 8000 = ~0.5 g
  if (fabsf(p) > fabsf(l) * IMU_TILT_RATIO && fabsf(p) > 8000) return 1;
  return last;
}
inline uint8_t bb_rotation() { return imu_rotation(g_bbRot); }

// ---------- layout ----------
struct BbGeo {
  int w, foot;                                   // screen width, printer name line
  int pic, picX, picY;                           // plate picture
  const Font *pct; int pctX, pctY, pctH, detY, detW;
  int barY, barW, statY, layerX;                 // progress bar, time left and layer
  int tX, tY, tW, tH, colY, valH, divH, rowW;    // temperature card
  const Font *val; int col[3], div[2];
  int aX, aY, aW, aH, aPad, aGap, slotStep, slotW;  // AMS card
};
inline const BbGeo BB_P = {480, 758, BB_PIC, 40, 128, &F_X88, 228, 138, 116, 260, 212, 312, 400, 354, 247,
                           40, 432, 400, 132, 448, 40, 100, 109, &F_X30, {56, 189, 321}, {173, 305},
                           40, 576, 400, 149, 16, 12, 93, 85};
inline const BbGeo BB_L = {800, 444, BB_PIC_H, 40, 130, &F_X64, 196, 142, 84, 232, 192, 286, 348, 328, 221,
                           412, 130, 348, 125, 144, 37, 97, 97, &F_X28, {426, 541, 657}, {527, 643},
                           412, 267, 348, 143, 14, 10, 80, 72};

inline void bb_topbar(int w, const char *title = "Bambu Lab") {
  ui_text(F_X32, title, 40, 54, 42);
  display.fillRect(40, 109, w - 80, 3, INK);
}

// The state pill, top right (outlined while it isn't a printer state yet, or offline).
inline void bb_pill(int w, const char *label, bool outlined) {
  const int tw = ui_width(F_B22, label), pw = tw + 24, x = w - 40 - pw;
  if (outlined) ui_card(x, 56, pw, 37, 8, 2);
  else display.fillRoundRect(x, 56, pw, 37, 8, INK);
  ui_text(F_B22, label, x + 12, 60, 29, AL_LEFT, outlined ? INK : PAPER, outlined ? PAPER : INK);
}

// A bar filled from the left: square right end, like the Figma fill clipped by the rounded outline.
inline void bb_bar(int x, int y, int w, int h, int pct, int stroke) {
  ui_card(x, y, w, h, h / 2, stroke);
  const int f = w * constrain(pct, 0, 100) / 100;
  if (f <= 0) return;
  if (f >= w - h / 2) { display.fillRoundRect(x, y, f, h, h / 2, INK); return; }  // full (or nearly): round both ends
  display.fillRoundRect(x, y, min(f, h), h, h / 2, INK);
  if (f > h / 2) display.fillRect(x + h / 2, y, f - h / 2, h, INK);
}

// Dark grey on a 1-bit panel: three of every four pixels ink.
inline void bb_grey(int x, int y, int w, int h, int r) {
  display.fillRoundRect(x, y, w, h, r, INK);
  for (int yy = y + 1; yy < y + h - 1; yy += 2)
    for (int xx = x + 1; xx < x + w - 1; xx += 2) display.drawPixel(xx, yy, PAPER);
}

inline void bb_picture(const BbGeo &g) {
  const uint8_t *bits = g.pic == BB_PIC ? g_bbPic : g_bbPicH;
  ui_card(g.picX, g.picY, g.pic, g.pic, 12, 2);  // first: the card fills its inside with paper
  if (bits) display.drawBitmap(g.picX, g.picY, bits, g.pic, g.pic, INK);  // ink only, the border stays
  else if (g_bbPicFail) ui_icon(ICON_BAMBU64, g.picX + (g.pic - 64) / 2, g.picY + (g.pic - 64) / 2);  // 09 (no picture)
}

inline void bb_temps(const BambuState &s, const BbGeo &g, int y) {
  const int dy = y - g.tY;
  ui_card(g.tX, y, g.tW, g.tH, 12, 2);
  for (const int x : g.div) display.fillRect(x, g.colY + dy, 2, g.divH, INK);
  const char *names[3] = {TR("Nozzle", "Đầu phun"), TR("Bed", "Bàn in"), TR("Chamber", "Buồng in")};
  const int cur[3] = {s.nozzle, s.bed, s.chamber}, target[2] = {s.nozzleT, s.bedT};
  const int cy = g.colY + dy;
  for (int i = 0; i < 3; i++) {
    ui_text(F_R20, names[i], g.col[i], cy, 26);
    ui_text(*g.val, bambu_deg(cur[i]).c_str(), g.col[i], cy + 26, g.valH);
    if (i < 2 && target[i] > 0) ui_text(F_R20, String(TR("of ", "/ ")) + target[i] + "°C", g.col[i], cy + 26 + g.valH, 26);
  }
  if (s.air < 0) return;  // no air management (P1, X1, A1): no icons
  const int x = g.col[2], iy = cy + 26 + g.valH + 2;  // cooling left, "/", heating right
  if (s.air == 0) bb_grey(x, iy, 32, 32, 8);
  ui_icon(ICON_SNOW24, x + 4, iy + 4, s.air == 0 ? PAPER : INK);
  ui_text(F_B22, "/", x + g.rowW / 2 - 7, iy + 2, 29);
  if (s.air == 1) bb_grey(x + g.rowW - 32, iy, 32, 32, 8);
  ui_icon(ICON_SUN24, x + g.rowW - 28, iy + 4, s.air == 1 ? PAPER : INK);
}

// The alert's message: the built-in short text, else Bambu's list for this printer model (in English, like
// Bambu's own apps), else the code alone with where to look (Figma 09f3).
inline String bb_alert_msg(const BambuAlert &a) {
  if (const char *t = bambu_text(a); *t) return t;
  String text;
  if (bb_lookup(a.code, &text) == BB_TEXT) return text;
  return TR("Not on Bambu’s list. Check Bambu Handy.", "Không có trong danh sách của Bambu. Xem trong Bambu Handy.");
}

inline void bb_ams(const BambuState &s, const BbGeo &g, int y) {
  ui_card(g.aX, y, g.aW, g.aH, 12, 2);
  const int hy = y + g.aPad, right = g.aX + g.aW - 18;
  ui_text(F_B25, "AMS", g.aX + 18, hy, 33);
  int x = right;  // temperature and humidity flow from the right edge
  if (s.amsHum >= 0) {
    x -= ui_width(F_B25, String(s.amsHum) + "%");
    ui_text(F_B25, String(s.amsHum) + "%", x, hy, 33);
    x -= 6 + 24;
    ui_icon(ICON_DROP24, x, hy + 5);
    x -= 14;
  }
  if (s.amsTemp != BAMBU_NONE) {
    const String t = bambu_deg(s.amsTemp).c_str();
    x -= ui_width(F_B25, t);
    ui_text(F_B25, t, x, hy, 33);
    ui_icon(ICON_THERMO24, x - 6 - 24, hy + 5);
  }
  const int by = hy + 33 + g.aGap;
  for (int i = 0; i < 4; i++) {
    const BambuTray &t = s.tray[i];
    const int sx = g.aX + 18 + i * g.slotStep;
    if (!t.type[0]) {  // empty slot
      ui_card_dashed(sx, by + 18, g.slotW, 54, 8, 2);
      continue;
    }
    if (t.remain >= 0) bb_bar(sx, by, g.slotW, 12, t.remain, 2);
    else ui_card_dashed(sx, by, g.slotW, 12, 6, 2);  // unknown: no Bambu RFID, or "Update remaining filament" off
    const bool now = i == s.slot;
    if (now) display.fillRoundRect(sx, by + 18, g.slotW, 54, 8, INK);
    else ui_card(sx, by + 18, g.slotW, 54, 8, 2);
    ui_text(F_B20, ui_fit(F_B20, t.type, g.slotW - 8), sx + g.slotW / 2, by + 32, 26, AL_CENTER, now ? PAPER : INK, now ? INK : PAPER);
  }
}

// 09 / 09 (horizontal) / 09b / 09c, in the rotation already set.
inline void draw_bambu_body(const BambuState &s) {
  const bool land = display.width() > display.height();
  const BbGeo &g = land ? BB_L : BB_P;
  display.fillScreen(PAPER);
  ui_status_bar(ui_battery_pct());
  bb_topbar(g.w);
  const bool offline = bambu_is(s, "OFFLINE") || WiFi.status() != WL_CONNECTED;
  bb_pill(g.w, WiFi.status() != WL_CONNECTED ? TR("Offline", "Ngoại tuyến") : bambu_label(s), offline || !s.state[0]);
  ui_text(F_R20, cfg_get("bb_name"), g.w / 2, g.foot, 26, AL_CENTER);
  if (offline) {  // 09c
    const bool wifi = WiFi.status() == WL_CONNECTED;
    ui_popup(112, g.foot, 40, g.w - 80, wifi ? TR("Printer offline", "Máy in ngoại tuyến") : TR("No Wi-Fi", "Không có Wi-Fi"), "",
             wifi ? String(TR("Bambu cloud can’t reach ", "Bambu cloud không kết nối được ")) + cfg_get("bb_name") +
                        TR(". Check that it’s on and connected to Wi-Fi.", ". Kiểm tra máy in đã bật và có Wi-Fi.")
                  : String(TR("The Sticky needs Wi-Fi to reach Bambu cloud.", "Sticky cần Wi-Fi để kết nối Bambu cloud.")),
             "");
    return;
  }
  if (bambu_printing(s)) {  // 09
    bb_picture(g);
    ui_text(*g.pct, String(max(s.percent, 0)) + "%", g.pctX, g.pctY, g.pctH);
    ui_text(F_R20, ui_fit(F_R20, bambu_detail(s).c_str(), g.detW), g.pctX, g.detY, 26);
    bb_bar(40, g.barY, g.barW, 28, s.percent, 3);
    ui_text(F_X30, bambu_duration(s.minutes).c_str(), 40, g.statY, 40);
    tm t;
    String done = "";
    if (s.minutes > 0 && local_now(t)) {  // finish time from now + time left
      const time_t at = time(nullptr) + s.minutes * 60;
      tm e;
      localtime_r(&at, &e);
      done = String(TR("Done ", "Xong ")) + hm12(e.tm_hour * 60 + e.tm_min);
    }
    ui_text(F_R20, done, 40, g.statY + 40, 26);
    ui_text(F_X30, s.layers > 0 ? String(max(s.layer, 0)) + "/" + s.layers : String("--"), g.layerX, g.statY, 40);
    ui_text(F_R20, TR("Layer", "Lớp"), g.layerX, g.statY + 40, 26);
    bb_temps(s, g, g.tY);
    if (s.ams) bb_ams(s, g, g.aY);
    return;
  }
  // 09b: not printing. The last print's picture where the print's would be, "Not printing" beside it, then the cards.
  bb_picture(g);
  ui_text(F_B28, TR("Not printing", "Không in"), g.pctX, land ? 160 : 165, 37);
  if (s.job[0]) ui_wrap(F_R20, String(TR("Last print: ", "Lần in trước: ")) + s.job, g.pctX, land ? 203 : 208, g.detW, 26, 2);
  bb_temps(s, g, land ? g.tY : 316);
  if (s.ams) bb_ams(s, g, land ? g.aY : 460);
}

inline int g_bbBtnY = 0;      // the notice's or the alert pop-up's button, for its tap
inline BambuAlert g_bbPop;      // the alert in the pop-up: it stays until Done, or until the printer clears it
inline String g_bbAck = " ";   // " code code ": closed with Done, no pop-up again while the printer still reports them
inline bool bb_acked(const char *code) { return g_bbAck.indexOf(String(' ') + code + ' ') >= 0; }
// Not shown (yet): internal on Bambu's list (Bambu Handy hides it), or still being looked up (no flash of a code that
// turns out internal), including the waits between retries. After the last failed fetch the code shows with "Check Bambu Handy".
inline bool bb_hold(const BambuAlert &a) {
  if (*bambu_text(a)) return false;
  const int k = bb_lookup(a.code);
  if (k < 0 && !g_bbTextFail) g_bbListWant = true;
  return k == BB_INTERNAL || (k < 0 && !g_bbTextFail);
}

inline std::vector<BambuAlert> bb_alerts(const BambuState &s) { return bambu_alerts(s, bb_hold); }

// 09g / 09g1: how many alerts are on (closed with Done or not), on the picture's top-right corner like a phone app's.
inline void bb_badge(const BbGeo &g, int n) {
  if (n <= 0) return;
  const int cx = g.picX + g.pic - 4, cy = g.picY + 4;
  display.fillCircle(cx, cy, 22, PAPER);  // the white ring keeps it apart from the picture's border
  display.fillCircle(cx, cy, 19, INK);
  ui_text(F_B22, String(min(n, 9)), cx, cy - 15, 29, AL_CENTER, PAPER, INK);
}
inline bool bb_picture_hit(int x, int y) {
  const BbGeo &g = display.width() > display.height() ? BB_L : BB_P;
  return x >= g.picX && x < g.picX + g.pic + 20 && y >= g.picY - 20 && y < g.picY + g.pic;  // the badge pokes out top right
}
inline void bb_ack_all() {  // 09h seen: these don't pop up again on 09 while they're still on
  for (const BambuAlert &a : bb_alerts(bambu_now())) if (!bb_acked(a.code)) g_bbAck += String(a.code) + ' ';
  g_bbPop = BambuAlert();
}

// 09h / 09h1: the alerts the printer still reports, errors first, as cards; pages turned with up / down (or a drag).
// Always upright, like 09d.
constexpr int BBL_TOP = 128, BBL_GAP = 16, BBL_BOTTOM = 784, BBL_PAGED = 742;  // PAGED: above the "1/2" counter
inline int g_bbListPage = 0;  // opening 09h starts at the first page
struct BbCard { BambuAlert a; String msg; int h; };
inline std::vector<BbCard> bb_cards() {
  std::vector<BbCard> v;
  for (const BambuAlert &a : bb_alerts(bambu_now())) {
    const String msg = bb_alert_msg(a);
    v.push_back({a, msg, 16 + 34 + 10 + 26 * ui_wrap(F_R20, msg, 56, 0, 368, 26, 4, AL_LEFT, false) + 16});
  }
  return v;
}
inline std::vector<int> bb_card_pages(const std::vector<BbCard> &c) {
  std::vector<int> h;
  for (const BbCard &x : c) h.push_back(x.h);
  return bambu_pages(h, BBL_TOP, BBL_GAP, BBL_BOTTOM, BBL_PAGED);
}
inline int bb_list_pages() { return bb_card_pages(bb_cards()).size(); }

inline void draw_bb_list() {
  if (display.getRotation() != 1) display.setRotation(1);
  const std::vector<BbCard> cards = bb_cards();
  const std::vector<int> starts = bb_card_pages(cards);
  const int pages = starts.size();
  g_bbListPage = constrain(g_bbListPage, 0, pages - 1);  // alerts ended: never past the last page
  display.fillScreen(PAPER);
  ui_status_bar(ui_battery_pct());
  ui_topbar(TR("Warnings", "Cảnh báo"), String(cards.size()));
  const int end = g_bbListPage + 1 < pages ? starts[g_bbListPage + 1] : int(cards.size());
  int y = BBL_TOP;
  for (int i = starts[g_bbListPage]; i < end; i++) {
    const BbCard &c = cards[i];
    ui_card(40, y, 400, c.h, 12, 2);
    const bool err = c.a.level == BB_ERROR;
    const char *lv = bambu_alert_title(c.a);
    const int pw = ui_width(F_B20, lv) + 24;
    if (err) display.fillRoundRect(56, y + 16, pw, 34, 8, INK);
    else ui_card(56, y + 16, pw, 34, 8, 2);
    ui_text(F_B20, lv, 68, y + 20, 26, AL_LEFT, err ? PAPER : INK, err ? INK : PAPER);
    ui_text(F_B20, c.a.code, 56 + pw + 10, y + 20, 26);
    ui_wrap(F_R20, c.msg, 56, y + 60, 368, 26, 4);
    y += c.h + BBL_GAP;
  }
  if (pages > 1) ui_page_counter(String(g_bbListPage + 1) + "/" + pages);
}

// 09f / 09f1 / 09f2: a new warning or error pops up in front of the screen until Done or until it ends (door closed).
inline void draw_bambu_live(const BambuState &s) {
  draw_bambu_body(s);
  String still = " ";  // a closed alert that has ended is forgotten: if it comes back, it pops up again
  bambu_each(s, [&](const BambuAlert &x, int) { if (bb_acked(x.code)) still += String(x.code) + ' '; });
  g_bbAck = still;
  if (g_bbPop.level && !bambu_has(s, g_bbPop.code)) g_bbPop = BambuAlert();  // ended: the pop-up goes too
  const BambuAlert a = bambu_alert(s, [](const BambuAlert &x) { return bb_acked(x.code) || bb_hold(x); });
  if (a.level && strcmp(a.code, g_bbPop.code)) g_bbPop = a;  // the newest one
  if (bambu_is(s, "OFFLINE") || WiFi.status() != WL_CONNECTED) return;
  const bool land = display.width() > display.height();
  bb_badge(land ? BB_L : BB_P, bambu_alerts(s, bb_hold).size());
  if (!g_bbPop.level) return;
  g_bbBtnY = ui_popup(land ? 40 : 112, (land ? BB_L : BB_P).foot, 40, display.width() - 80, bambu_alert_title(g_bbPop),
                      g_bbPop.code, bb_alert_msg(g_bbPop), TR("Done", "Xong"));
}

// 09a / 09d / 10f (portrait): the pop-up between the top bar (y 112) and the bottom margin (y 784). Returns the button's y.
inline int draw_bb_popup(const String &head, const String &sub, const String &body, const String &btn,
                         const char *title = "Bambu Lab") {
  display.fillScreen(PAPER);
  ui_status_bar(ui_battery_pct());
  bb_topbar(W, title);
  return ui_popup(112, 784, 40, 400, head, sub, body, btn);
}


inline void draw_bbwarn() {  // 09a: opened on battery
  g_bbBtnY = draw_bb_popup(TR("Plug in USB power", "Cắm nguồn USB"), "",
                           TR("This screen stays on and uses the battery fast.", "Màn hình này luôn bật và tốn pin nhanh."),
                           TR("Continue on battery", "Tiếp tục dùng pin"));
}

inline bool bb_notice_needed() { return !bb_ready() || g_bbAuthFail; }

inline void draw_bambu() {
  if (bb_notice_needed()) {  // 09d, always upright: it has a button
    if (display.getRotation() != 1) display.setRotation(1);
    g_bbBtnY = draw_bb_popup(!bb_signed() || g_bbAuthFail ? TR("Not signed in", "Chưa đăng nhập") : TR("No printer chosen", "Chưa chọn máy in"),
                              TR("Sign in on the phone page", "Đăng nhập trên điện thoại"),
                              TR("Settings › Web setup, then Integrations › Bambu Lab on your phone.",
                                 "Cài đặt › Cài đặt qua web, rồi Tích hợp › Bambu Lab trên điện thoại."),
                              TR("Open Web setup", "Mở Cài đặt qua web"));
    return;
  }
  if (display.getRotation() != g_bbRot) display.setRotation(g_bbRot);
  draw_bambu_live(bambu_now());
}
