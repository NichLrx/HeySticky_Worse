// AI Usage screens. Coordinates from Figma: "10 AI Usage — Claude / Codex" (480x800) and their "(horizontal)" copies
// (800x480, picked by the IMU like Bambu Lab), "10a … (one window)", "10c … not signed in"; per link (Figma rows
// "USB cable (default)" and "Wi-Fi (option)"): cable "10b1 Cable removed" (the rings with a line under them),
// "10b2 Plug into your Mac" (no reading yet), pairing "10g plug in", "10g1 plugged in", "10g2 confirm";
// Wi-Fi "10b Computer not found", pairing "10d plug in", "10d1 plugged in", "10e confirm" (both orientations).
// Ring (component UsageWindow): outlined band = the whole window, black arc = share used, from 12 o'clock clockwise.
#pragma once
#include "ui.h"
#include "bambu_ui.h"  // imu_rotation, bb_pill
#include "usage.h"

inline uint8_t g_usRot = 1;  // 1 portrait, 0 / 2 horizontal
inline int g_usPage = 0;     // which provider page (Claude first)
inline uint8_t g_usGemTab = 0;  // Gemini switch tab: 0 = Gemini, 1 = Claude & GPT
struct UsBtn { int x = 0, y = 0, w = 0, h = 0; };
inline UsBtn g_usBtnA, g_usBtnB;  // the buttons drawn on 10d / 10e, or the Gemini switch tabs on 10i

inline bool us_land() { return display.width() > display.height(); }

inline int us_wrap(const Font &f, const String &s, int x, int y, int w, int lineH) {  // returns the y under the text
  return y + lineH * ui_wrap(f, s, x, y, w, lineH, 8);
}

inline int us_paras(const Font &f, const String &s, int x, int y, int w, int lineH) {  // us_wrap, '\n' starts a new line
  for (int from = 0;;) {
    const int nl = s.indexOf('\n', from);
    y = us_wrap(f, s.substring(from, nl < 0 ? s.length() : nl), x, y, w, lineH);
    if (nl < 0) return y;
    from = nl + 1;
  }
}

// 10d/10g: the three pairing steps on a rail, as on the phone page (06x); returns the y under them
inline int us_steps(int x, int y, int w, bool land, bool wifi) {
  const Font &f = land ? F_R20 : F_R25;
  const int lh = land ? 28 : 33;
  const String s[3] = {TR("Plug into your Mac.", "Cắm vào Mac."),
                       TR("Run the command from AI Usage in Web setup.", "Chạy lệnh từ Mức dùng AI trong Cài đặt qua web."),
                       wifi ? TR("Tap Pair here, then unplug.", "Nhấn Ghép nối ở đây, rồi rút cáp.") : TR("Tap Pair here.", "Nhấn Ghép nối ở đây.")};
  for (int i = 0; i < 3; i++) y = ui_step(i + 1, s[i], x, y, w, f, lh);
  return y;
}

inline void us_frame(const String &title, const char *pill, const Icon *icon = nullptr) {
  display.fillScreen(PAPER);
  ui_status_bar(ui_battery_pct());
  const int w = display.width();
  if (icon) ui_icon(*icon, 40, 59);
  ui_text(F_X32, title, icon ? 84 : 40, 54, 42);
  display.fillRect(40, 109, w - 80, 3, INK);
  if (pill && *pill) bb_pill(w, pill, false);
}

// 10i / 10i1 (Gemini): 1-bit segmented switch (Gemini | Claude & GPT), 3 px outside frame, 8 px active pill.
inline void us_switch(bool land) {
  const int x = 40, y = land ? 128 : 132, w = land ? 720 : 400, h = land ? 48 : 52;
  ui_card(x, y, w, h, 12, 3);
  const int tw = (w - 12) / 2, th = h - 8, ty = y + 4;
  const char *lbl[2] = {"Gemini", "Claude & GPT"};
  for (int i = 0; i < 2; i++) {
    const int tx = x + 4 + i * (tw + 4);
    const bool on = g_usGemTab == i;
    if (on) display.fillRoundRect(tx, ty, tw, th, 8, INK);
    ui_text(on ? F_B20 : F_R20, lbl[i], tx + tw / 2, ty, th, AL_CENTER, on ? PAPER : INK, on ? INK : PAPER);
  }
  g_usBtnA = {x, y, w / 2, h};
  g_usBtnB = {x + w / 2, y, w - w / 2, h};
}

// 10h / 10h1 (Wi-Fi mode): a black square left of the plan pill, white Wi-Fi or plug for the link the reading came over.
inline void us_link(const char *pill, bool cable) {
  const int w = display.width(), x = (pill && *pill ? w - 40 - ui_width(F_B22, pill) - 24 - 12 : w - 40) - 37;
  display.fillRoundRect(x, 56, 37, 37, 8, INK);
  ui_icon(cable ? ICON_CABLE : ICON_WIFI, x + 4, cable ? 60 : 61, PAPER);  // the Wi-Fi glyph sits high in its 28 px box
}

// ---------- the ring ----------
inline void us_ring(int cx, int cy, int r, int band, int pct) {
  display.drawArc(cx, cy, r, r - 3, 0, 360, INK, PAPER, false);                  // band outline, outer edge
  display.drawArc(cx, cy, r - band + 3, r - band, 0, 360, INK, PAPER, false);    // inner edge
  if (pct > 0) display.drawArc(cx, cy, r, r - band, 270, 270 + pct * 360 / 100, INK, PAPER, false);
}

// One window at (x, y): the ring, then window / "Resets in" / countdown / clock time beside it.
inline void us_window(const UsWindow &w, int x, int y) {
  const bool land = us_land();
  const int d = land ? 168 : 200, band = land ? 24 : 26, ix = x + d + (land ? 20 : 24), iy = y + (land ? 11 : 38);
  char name[24], left[24], when[32];
  const time_t now = time(nullptr);
  const bool clock = now > 1600000000L;
  const bool renewed = w.reset && clock && w.reset <= now;  // the window started over after this reading
  us_ring(x + d / 2, y + d / 2, d / 2, band, renewed ? 0 : w.pct);
  ui_text(land ? F_X42 : F_X48, renewed ? String("--") : String(w.pct) + "%", x + d / 2, y + d / 2 - (land ? 29 : 31), land ? 58 : 62, AL_CENTER);
  ui_text(F_B25, us_window_name(w.mins, g_vi, name, sizeof name), ix, iy, 33);
  ui_text(F_R20, renewed ? TR("Renewed", "Đã làm mới") : TR("Resets in", "Làm mới sau"), ix, iy + 51, 26);
  String cd = "--", at = "";
  if (!w.reset) at = TR("not started", "chưa bắt đầu");
  else if (clock && !renewed) {
    tm t;
    const time_t r = w.reset;
    localtime_r(&r, &t);
    cd = us_left(w.reset - now, g_vi, left, sizeof left);
    at = us_when(t, w.reset - now, g_vi, when, sizeof when);
  }
  ui_text(F_X30, cd, ix, iy + 79, 40);
  ui_text(F_R20, at, ix, iy + 121, 26);
}

// ---------- pages ----------
inline int us_pages(const UsReading &u, const UsProvider **list) {
  int n = 0;
  if (u.claude.state != US_MISSING && u.claude.state != US_NONE) list[n++] = &u.claude;
  if (u.codex.state != US_MISSING && u.codex.state != US_NONE) list[n++] = &u.codex;
  if (u.gemini.state != US_MISSING && u.gemini.state != US_NONE) list[n++] = &u.gemini;
  return n;
}

// 10b1: "Cable is removed." in bold, then "Plug in cable to update usage." on the same line as far as it fits.
inline void us_cable_note(int x, int y, int w, bool center) {
  const String lead = TR("Cable is removed.", "Đã rút cáp.");
  String line1, line2 = TR("Plug in cable to update usage.", "Cắm cáp để cập nhật mức dùng.");
  const int lw = ui_width(F_B20, lead), sp = ui_width(F_R20, " ");
  while (line2.length()) {
    const int cut = line2.indexOf(' ');
    const String next = (line1.length() ? line1 + " " : String()) + (cut < 0 ? line2 : line2.substring(0, cut));
    if (lw + sp + ui_width(F_R20, next) > w) break;
    line1 = next;
    line2 = cut < 0 ? String() : line2.substring(cut + 1);
  }
  const int x1 = center ? x + (w - lw - (line1.length() ? sp + ui_width(F_R20, line1) : 0)) / 2 : x;
  ui_text(F_B20, lead, x1, y, 26);
  if (line1.length()) ui_text(F_R20, line1, x1 + lw + sp, y, 26);
  if (line2.length()) ui_text(F_R20, line2, center ? x + w / 2 : x, y + 26, 26, center ? AL_CENTER : AL_LEFT);
}

inline void us_footer(const UsReading &u, bool have, int page, int pages) {
  char b[48];
  const time_t now = time(nullptr);
  const String ago = have && u.at && now > 1600000000L ? String(us_ago(now - u.at, g_vi, b, sizeof b)) : String("");
  const bool unplugged = !us_wifi() && !g_plugged;  // cable mode, cable out: 10b1
  if (us_land()) {
    ui_text(F_R20, ago, 40, unplugged ? 416 : 444, 26);
    if (unplugged) us_cable_note(40, 444, 640, false);
    if (pages > 1) ui_text(F_R20, String(page + 1) + "/" + pages, 760, 444, 26, AL_RIGHT);
  } else {
    ui_text(F_R20, ago, W / 2, unplugged ? 668 : 712, 26, AL_CENTER);
    if (unplugged) us_cable_note(40, 698, 400, true);
    if (pages > 1) ui_page_counter(String(page + 1) + "/" + pages);
  }
}

// Title, bold line, body, small line: 09d / 10b / 10c layout.
inline void us_message(const String &title, const String &sub, const String &body, const String &small) {
  const bool land = us_land();
  const int w = land ? 720 : 400;
  int y = us_wrap(F_X32, title, 40, 144, w, 42) + 8;
  if (sub.length()) y = us_wrap(F_B25, sub, 40, y, w, 33) + 8;
  if (body.length()) y = us_paras(F_R25, body, 40, y, w, 33) + 24;
  if (small.length()) ui_text(F_R20, small, 40, y, 26);
}

inline void draw_usage() {
  if (display.getRotation() != g_usRot) display.setRotation(g_usRot);
  g_usBtnA = g_usBtnB = UsBtn();
  UsReading u;
  bool have;
  UsNet net;
  usage_now(u, have, net);
  // Named Mac: the reading's, else the one read over Wi-Fi, else on the cable the only one ("your Mac" for several)
  const int s = us_sel();
  const String mac = have && u.mac[0] ? String(u.mac)
                     : s < 0          ? String("Mac")
                     : us_wifi() || us_count() == 1 ? String(g_usMacs[s].name)
                                                    : String(TR("your Mac", "Mac của bạn"));
  if (!have) {  // nothing read yet: connecting, or the Mac isn't answering (10b Wi-Fi mode, 10b1 cable mode)
    us_frame(TR("AI Usage", "Mức dùng AI"), nullptr);
    const bool wifi = us_wifi();
    if (wifi && !g_plugged && WiFi.status() != WL_CONNECTED)  // plugged in, the cable may still bring a reading
      us_message(TR("No Wi-Fi", "Không có Wi-Fi"), "", TR("Wi-Fi Mode is on: the Sticky reads your limits from your Mac over Wi-Fi.",
                                                         "Chế độ Wi-Fi đang bật: Sticky đọc giới hạn từ Mac qua Wi-Fi."), "");
    else if (net == USN_NONE)
      us_message(TR("Connecting…", "Đang kết nối…"), "", String(TR("Looking for ", "Đang tìm ")) + mac +
                 (wifi ? TR(" on this Wi-Fi.", " trên Wi-Fi này.") : TR(" on the USB cable.", " qua cáp USB.")), "");
    else if (!wifi)
      us_message(TR("Plug into your Mac", "Cắm vào Mac"), "",
                 String(TR("Readings come from ", "Giới hạn được đọc từ ")) + mac + TR(" over the USB cable.", " qua cáp USB."), "");
    else
      us_message(TR("Computer not found", "Không thấy máy tính"), "",  // what to check, not how the helper works
                 String(TR("On ", "Trên ")) + mac + TR(", check:\n– it's awake\n– it's on this Wi-Fi\n– HeySticky Helper is running",
                                                       ", kiểm tra:\n– Mac đang bật\n– Mac dùng Wi-Fi này\n– HeySticky Helper đang chạy"), "");
    return;
  }
  const UsProvider *list[3];
  const int pages = us_pages(u, list);
  if (!pages) {
    us_frame(TR("AI Usage", "Mức dùng AI"), nullptr);
    us_message(TR("Nothing to show", "Chưa có gì để hiện"), "", String(TR("None of Claude Code, Codex or Gemini is installed on ", "Chưa cài Claude Code, Codex hay Gemini trên ")) + mac + ".", "");
    return;
  }
  g_usPage = constrain(g_usPage, 0, pages - 1);
  const UsProvider &p = *list[g_usPage];
  const bool claude = &p == &u.claude, codex = &p == &u.codex, gemini = &p == &u.gemini;
  us_frame(claude ? "Claude" : codex ? "Codex" : "Gemini", p.state == US_OK ? p.plan : nullptr,
           claude ? &ICON_AI_CLAUDE : codex ? &ICON_AI_CODEX : &ICON_AI_GEMINI);
  if (us_wifi()) us_link(p.state == US_OK ? p.plan : nullptr, u.cable);
  if (p.state == US_OK) {
    const bool land = us_land();
    const UsWindow *wins = gemini && g_usGemTab ? p.w2 : p.w;
    const int wn = gemini && g_usGemTab ? p.n2 : p.n;
    if (gemini) us_switch(land);
    const int y0 = gemini ? (land ? 204 : 208) : (land ? 176 : 144);
    const int step = gemini ? 242 : 276;
    if (!wn) {
      ui_wrap(F_R25, TR("No limit data for this model group yet.", "Chưa có dữ liệu giới hạn cho nhóm mô hình này."),
              40, y0 + 24, land ? 720 : 400, 33, 4);
    } else {
      for (int i = 0; i < wn; i++) us_window(wins[i], land ? (i ? 432 : 40) : 40, land ? y0 : y0 + i * step);
      if (wn > 1) {
        if (land) display.fillRect(409, gemini ? 196 : 160, 2, gemini ? 184 : 200, INK);
        else display.fillRect(40, gemini ? 428 : 382, 400, 2, INK);
      } else if (land) ui_wrap(F_R20, TR("Your plan has one limit.", "Gói của bạn có một giới hạn."), 432, y0 + 71, 328, 26, 2);
      else ui_text(F_R20, TR("Your plan has one limit.", "Gói của bạn có một giới hạn."), 40, gemini ? 426 : 380, 26);
    }
  } else if (p.state == US_SIGNIN) {
    us_message(claude ? TR("Claude Code not signed in", "Claude Code chưa đăng nhập")
                      : codex ? TR("Codex not signed in", "Codex chưa đăng nhập")
                              : TR("Gemini not signed in", "Gemini chưa đăng nhập"),
               TR("Sign in on your Mac", "Đăng nhập trên Mac"),
               claude ? TR("In Terminal, run claude, then type /login.", "Trong Terminal, chạy claude rồi gõ /login.")
                      : codex ? TR("In Terminal, run codex login.", "Trong Terminal, chạy codex login.")
                              : TR("In Terminal, run agy and sign in with Google.", "Trong Terminal, chạy agy rồi đăng nhập Google."), "");
  } else {
    us_message(claude ? TR("Couldn't read Claude Code", "Không đọc được Claude Code")
                      : codex ? TR("Couldn't read Codex", "Không đọc được Codex")
                              : TR("Couldn't read Gemini", "Không đọc được Gemini"), "",
               TR("HeySticky Helper tries again in a minute.", "HeySticky Helper sẽ thử lại sau một phút."), "");
  }
  us_footer(u, have, g_usPage, pages);
}

// ---------- pairing (cable mode 10g, 10g1, 10g2; Wi-Fi mode 10d, 10d1, 10e) ----------
// The bordered box with a small label over a big value ("USB cable: Plugged in", "Computer: MacBook Air").
inline int us_box(int x, int y, int w, const String &label, const String &value) {
  const bool land = us_land();
  const int h = land ? 102 : 115;
  ui_card(x, y, w, h, 12, 2);
  ui_text(F_R20, label, x + 20, y + 16, 26);
  ui_text(land ? F_X30 : F_X40, ui_fit(land ? F_X30 : F_X40, value, w - 40), x + 20, y + 44, land ? 40 : 53);
  return y + h;
}

inline void us_btn(UsBtn &b, int x, int y, int w, bool filled, const String &label) {
  b = {x, y, w, 72};
  ui_button(x, y, w, 72, filled, nullptr, label);
}

// 10e: which Mac, in the middle of the screen, then Pair / Cancel (and, with all slots taken, which Mac it replaces)
inline void draw_usconfirm(bool land) {
  const int H = display.height();
  const String rep = g_usReplace.length() ? String(TR("It replaces ", "Mac này thay cho ")) + g_usReplace +
                                                TR(": the Sticky keeps 3 Macs.", ": Sticky giữ tối đa 3 Mac.")
                                          : String();
  const String pair = TR("Pair", "Ghép nối"), cancel = TR("Cancel", "Hủy");
  const int w = land ? 380 : 400, boxH = land ? 102 : 115;
  const int top = us_wrap(F_X32, TR("Pair with this Mac?", "Ghép nối với Mac này?"), 40, land ? 140 : 144, w, 42);
  const int rl = rep.length() ? ui_wrap(F_R20, rep, 40, 0, w, 26, 4, AL_LEFT, false) : 0;
  const int blockH = boxH + (rl ? 8 + rl * 26 : 0);
  const int btnY = land ? top + (H - 40 - top - 156) / 2 : H - 40 - 156;  // landscape: level with the box; portrait: at the bottom
  const int y = top + ((land ? H - 40 : btnY) - top - blockH) / 2;    // the box between the title and what is under it
  const int under = us_box(40, y, w, TR("Computer", "Máy tính"), g_usAskName);
  if (rl) us_wrap(F_R20, rep, 40, under + 8, w, 26);
  const int bx = land ? 448 : 40, bw = land ? 312 : 400;
  us_btn(g_usBtnA, bx, btnY, bw, true, pair);
  us_btn(g_usBtnB, bx, btnY + 84, bw, false, cancel);
}

inline void draw_uspair(bool confirm) {
  if (display.getRotation() != g_usRot) display.setRotation(g_usRot);
  us_frame(TR("AI Usage", "Mức dùng AI"), nullptr);
  ui_battery_pct();
  const bool land = us_land();
  g_usBtnB = UsBtn();
  if (confirm) return draw_usconfirm(land);
  // 10d/10g: the steps, the cable's state, Open Web setup
  const String title = TR("Pair with your Mac", "Ghép nối với Mac");
  const bool wifi = us_wifi();
  const String label = TR("USB cable", "Cáp USB");
  const String value = g_plugged ? TR("Plugged in", "Đã cắm") : TR("Not plugged in", "Chưa cắm");
  const String hint = g_plugged ? String() : String(TR("Use a data cable.", "Dùng cáp có truyền dữ liệu."));
  const String open = TR("Open Web setup", "Mở Cài đặt qua web");
  if (land) {  // steps left, box and button right
    us_steps(40, us_wrap(F_X32, title, 40, 140, 380, 42) + 12, 380, true, wifi);
    int ry = us_box(448, 140, 312, label, value) + 10;
    if (hint.length()) ry = us_wrap(F_R20, hint, 448, ry, 312, 26) + 10;
    us_btn(g_usBtnA, 448, ry, 312, true, open);
  } else {
    int y = us_steps(40, us_wrap(F_X32, title, 40, 144, 400, 42) + 16, 400, false, wifi) + 12;
    y = us_box(40, y, 400, label, value) + 8;
    y = hint.length() ? us_wrap(F_R20, hint, 40, y, 400, 26) + 16 : y + 16;
    us_btn(g_usBtnA, 40, y, 400, true, open);
  }
}

inline bool us_hit(const UsBtn &b, int x, int y) { return b.w && x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; }

// ---------- 04n Integration (Settings), laid out like the phone page 06x1 / 06x3: Macs, Add a Mac, Wi-Fi Mode, providers ----------
// Figma 04n (one Mac), 04n1 (Wi-Fi Mode info pop-up over it), 04n2 (several Macs, Wi-Fi Mode on: Read from), 04n3 (Remove).
inline UsBtn g_inTrash[US_MACS], g_inAdd, g_inInfo, g_inWifi, g_inRead, g_inOk;
inline int g_inRm = -1;  // the Mac 04n3 asks about

inline String us_provider_word(const UsProvider &p, long at) {  // as on the phone page; "" = not shown (not installed / unread)
  char b[48];
  const time_t now = time(nullptr);
  switch (p.state) {
    case US_OK: return at && now > 1600000000L ? String(us_ago(now - at, g_vi, b, sizeof b)) : String(TR("Updated", "Đã cập nhật"));
    case US_SIGNIN: return TR("Sign in on the Mac", "Đăng nhập trên Mac");
    case US_ERROR: return TR("Couldn't read", "Không đọc được");
    default: return "";
  }
}

inline void draw_integ() {
  display.fillScreen(PAPER);
  ui_status_bar(ui_battery_pct());
  ui_topbar(TR("Integration", "Tích hợp"), "");
  for (UsBtn &b : g_inTrash) b = UsBtn();
  g_inRead = UsBtn();
  const int n = us_count();
  const bool wifi = us_wifi(), pick = wifi && n > 1;
  int y = 124;
  if (!(n == US_MACS && pick)) {  // 3 Macs and Read from: no room for the tag
    const String tag = TR("MAC HELPER", "HELPER CHO MAC");
    ui_card(40, y, ui_width(F_B20, tag) + 20, 30, 12, 2);
    ui_text(F_B20, tag, 50, y + 2, 26);
    y += 40;
  }
  ui_text(F_B22, TR("Macs", "Máy Mac"), 40, y, 29);
  y += 39;
  for (int i = 0; i < US_MACS; i++) {  // a card per Mac, its trash button on the right
    if (!us_used(g_usMacs[i])) continue;
    ui_card(40, y, 400, 64, 10, 2);
    ui_text(F_B25, ui_fit(F_B25, g_usMacs[i].name, 302), 56, y + 15, 33);
    ui_card(386, y + 9, 46, 46, 10, 2);
    ui_icon(ICON_TRASH24, 397, y + 20);
    g_inTrash[i] = {370, y, 70, 64};
    y += 74;
  }
  ui_card(40, y, 400, 58, 12, 2);
  ui_text(F_B25, TR("Add a Mac", "Thêm Mac"), W / 2, y + 12, 33, AL_CENTER);
  g_inAdd = {40, y, 400, 58};
  y += 68;
  ui_card(40, y, 400, pick ? 123 : 66, 10, 2);  // Wi-Fi Mode, and Read from inside the same card
  const String wl = TR("Wi-Fi Mode", "Chế độ Wi-Fi");
  const int lw = ui_width(F_B25, wl);
  ui_text(F_B25, wl, 56, y + 16, 33);
  ui_icon(ICON_INFO22, 64 + lw, y + 22);
  g_inInfo = {40, y, lw + 60, 66};
  ui_toggle(356, y + 14, wifi);
  g_inWifi = {340, y, 100, 66};
  if (pick) {  // tap: the next Mac
    const int ry = y + 64, sx = 68 + ui_width(F_R20, TR("Read from", "Đọc từ"));
    const int s = us_sel();
    ui_text(F_R20, TR("Read from", "Đọc từ"), 56, ry + 9, 26);
    ui_card(sx, ry, 424 - sx, 45, 10, 2);
    ui_text(F_B22, ui_fit(F_B22, s >= 0 ? g_usMacs[s].name : "", 424 - sx - 54), sx + 12, ry + 8, 29);
    ui_icon(ICON_CHEVDOWN22, 390, ry + 11);
    g_inRead = {40, ry, 400, 57};
  }
  y += (pick ? 123 : 66) + 10;
  UsReading u;  // Detected AI providers: from the last reading (AI Usage takes them); none yet, none shown
  bool have;
  UsNet net;
  usage_now(u, have, net);
  const UsProvider *ps[3] = {&u.claude, &u.codex, &u.gemini};
  const char *names[3] = {"Claude", "Codex", "Gemini"};
  String words[3];
  int rows = 0;
  for (int i = 0; have && i < 3; i++) rows += (words[i] = us_provider_word(*ps[i], u.at)).length() > 0;
  if (!rows) return;
  ui_text(F_B22, TR("Detected AI providers", "Dịch vụ AI đã phát hiện"), 40, y, 29);
  y += 39;
  ui_card(40, y, 400, 4 + 52 * rows, 10, 2);
  for (int i = 0, r = 0; i < 3; i++) {
    if (!words[i].length()) continue;
    const int ry = y + 2 + 52 * r++;
    if (r > 1) display.fillRect(42, ry, 396, 2, INK);
    const int nw = ui_text(F_B22, names[i], 56, ry + 12, 29);
    ui_text(F_R20, ui_fit(F_R20, words[i], 424 - 56 - nw - 8), 424, ry + 14, 26, AL_RIGHT);
  }
}

// 04n1: the Wi-Fi Mode tip from the phone page, centred over 04n (text left-aligned), with OK.
inline void draw_integ_info() {
  draw_integ();
  const String head = TR("Wi-Fi Mode", "Chế độ Wi-Fi");
  const String paras[2] = {TR("Sticky automatically switches between the cable and Wi-Fi by itself, and uses the cable whenever it's plugged into the Mac.",
                              "Bật: Sticky dùng cáp khi cắm vào Mac, và dùng Wi-Fi khi không cắm. Tắt: chỉ dùng cáp."),
                           TR("Wi-Fi may not work on office, school or guest networks. Use the cable there.",
                              "Wi-Fi có thể không dùng được trên mạng văn phòng, trường học hoặc mạng khách. Hãy dùng cáp ở đó.")};
  int lines[2];
  for (int i = 0; i < 2; i++) lines[i] = ui_wrap(F_R25, paras[i], 63, 0, 354, 33, 7, AL_LEFT, false);
  const int bodyH = 33 * (lines[0] + 1 + lines[1]);  // a blank line between the two
  const int h = 28 + 42 + 12 + bodyH + 24 + 72 + 20, y = (H - h) / 2;
  ui_card(40, y, 400, h, 16, 3);
  ui_text(F_X32, head, W / 2, y + 28, 42, AL_CENTER);
  int ty = y + 82;
  for (int i = 0; i < 2; i++) ty += 33 * (ui_wrap(F_R25, paras[i], 63, ty, 354, 33, 7) + 1);
  const int by = y + h - 20 - 72;
  ui_button(60, by, 360, 72, true, nullptr, "OK");
  g_inOk = {60, by, 360, 72};
}

// 04n3: Remove this Mac? (badge, title, what happens; Remove | Cancel like 02f)
inline void draw_integ_rm() {
  display.fillScreen(PAPER);
  ui_status_bar(ui_battery_pct());
  const String name = g_inRm >= 0 && g_inRm < US_MACS ? String(g_usMacs[g_inRm].name) : String("Mac");
  const String body = TR(name + " stops sending AI Usage to this Sticky. You can add it again any time.",
                         name + " sẽ ngừng gửi Mức dùng AI tới Sticky này. Bạn có thể thêm lại bất cứ lúc nào.");
  const int bl = ui_wrap(F_R25, body, 40, 0, 400, 33, 4, AL_CENTER, false);
  const int top = 40 + (705 - 40 - (249 + 33 * bl)) / 2;
  display.fillCircle(240, top + 80, 80, INK);  // badge 160, 3 px ring
  display.fillCircle(240, top + 80, 77, PAPER);
  ui_icon(ICON_TRASH64, 208, top + 48);
  ui_text(F_X40, TR("Remove this Mac?", "Gỡ máy Mac này?"), W / 2, top + 178, 53, AL_CENTER);
  ui_wrap(F_R25, body, 40, top + 249, 400, 33, 4, AL_CENTER);
  ui_button(40, 705, 193, 79, false, &ICON_TRASH24, TR("Remove", "Gỡ"));
  ui_button(247, 705, 193, 79, true, &ICON_X24, TR("Cancel", "Huỷ"));
}

inline void draw_uswarn() {  // 10f: opened on battery in Wi-Fi mode
  g_bbBtnY = draw_bb_popup(TR("Plug in USB power", "Cắm nguồn USB"), "",
                           TR("This screen stays on and uses the battery fast.", "Màn hình này luôn bật và tốn pin nhanh."),
                           TR("Continue on battery", "Tiếp tục dùng pin"), TR("AI Usage", "Mức dùng AI"));
}
