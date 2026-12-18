// Report a bug (Figma 04p-04t, 06u): the report ID and the GitHub and email links, pre-filled.
// No I/O here, so tools/report_test.cpp checks it on the Mac. The Sticky side is in settings_ui.h / screens.h,
// the phone side in phone.h. Email goes to REPORT_MAIL from the phone's mail app (a Gmail filter sends the auto reply).
#pragma once
#include <cctype>
#include "settings.h"

constexpr const char *REPORT_REPO = "NichLrx/heysticky";
constexpr const char *REPORT_MAIL = "heystickyreport@gmail.com";

// The report being sent: its ID, and the AI's title ("" when written on the phone).
struct Report {
  String id, title;
};

// "HS-7K2P": 4 characters with no 0/O, 1/I/L look-alikes, so it can be read off the screen.
constexpr char REPORT_ABC[] = "23456789ABCDEFGHJKMNPQRSTUVWXYZ";
inline String report_id(uint32_t r) {
  String s = "HS-";
  for (int i = 0; i < 4; i++, r /= 31) s += REPORT_ABC[r % 31];
  return s;
}

// Query-string value: spaces as "+" (shorter than %20, so the QR stays coarse), the rest of anything but
// A-Z a-z 0-9 - _ . ~ as %XX. mail: spaces as %20, since a mail app keeps "+" as a plus sign.
inline String q_enc(const String &s, bool mail = false) {
  String o;
  for (unsigned i = 0; i < s.length(); i++) {
    const uint8_t c = s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += char(c);
    else if (c == ' ' && !mail) o += '+';
    else { char b[4]; snprintf(b, sizeof b, "%%%02X", c); o += b; }
  }
  return o;
}

// What a blank report (no AI text) starts with, in the Sticky's language.
inline String report_guide(bool vi) {
  return vi ? "Lỗi gì đã xảy ra:\n\nCác bước để gặp lại lỗi:\n\nBạn mong đợi điều gì:\n\n(Bạn có thể đính kèm ảnh chụp màn hình.)"
            : "What happened:\n\nSteps to make it happen:\n\nWhat you expected:\n\n(You can attach a photo of the screen.)";
}

// 04p: GitHub's New issue page with the title and text (or the guide) filled in; the last line carries the ID.
// A blank report has no title, so GitHub asks for one.
// diag: diag_text() (diag.h), between the text and the ID line.
inline String report_gh_url(const Report &r, const String &body, bool vi, const String &diag = "") {
  const String b = (body.length() ? body : report_guide(vi)) + (diag.length() ? "\n\n" + diag : String("")) + "\n\nReport " + r.id +
                   ", HeySticky " + FW_VERSION;
  return String("https://github.com/") + REPORT_REPO + "/issues/new?title=" + q_enc(r.title) + "&body=" + q_enc(b);
}

// 04q: the phone's mail app, to REPORT_MAIL; the subject carries the ID, the body the AI's title and text (or the guide).
inline String report_mail_url(const Report &r, const String &body, bool vi, const String &diag = "") {
  const String subj = "Confirmation Bug Report #" + r.id + ", HeySticky " + FW_VERSION;
  const String b = (body.length() ? (r.title.length() ? r.title + "\n\n" : String("")) + body : report_guide(vi)) +
                   (diag.length() ? "\n\n" + diag : String(""));
  return String("mailto:") + REPORT_MAIL + "?subject=" + q_enc(subj, true) + "&body=" + q_enc(b, true);
}

// ---------- crash and memory log (diag.h) ----------
// The text holds only numbers, codes and screen names: no keys, networks or note text.

// "20s", "45m", "3h12m", "2d3h"
inline String diag_dur(uint32_t s) {
  char b[24];
  if (s >= 86400) snprintf(b, sizeof b, "%ud%uh", unsigned(s / 86400), unsigned(s % 86400 / 3600));
  else if (s >= 3600) snprintf(b, sizeof b, "%uh%02um", unsigned(s / 3600), unsigned(s % 3600 / 60));
  else if (s >= 60) snprintf(b, sizeof b, "%um", unsigned(s / 60));
  else snprintf(b, sizeof b, "%us", unsigned(s));
  return String(b);
}

struct Crash {
  uint32_t at = 0;      // unix time of the restart after it (0: clock not set)
  String ver, why, scr; // version, "StoreProhibited" / "watchdog" / "brownout"..., the open screen
  uint32_t up = 0, pc = 0;  // seconds since start; code address (0: none, e.g. brownout)
  uint32_t bt[8] = {};
  int btN = 0;
  uint32_t heapK = 0, minK = 0, blkK = 0, psramK = 0;  // last minute's memory: free, lowest, largest block, PSRAM free
};

// One /logs/crash.txt line:
// "1764570000 1.3.1 StoreProhibited home up 3h12m pc 4203823e bt 4203823e 420c531a heap 41K min 22K blk 18K psram 6100K"
inline String crash_line(const Crash &c) {
  char b[200];
  int n = snprintf(b, sizeof b, "%u %s %s %s up %s", unsigned(c.at), c.ver.c_str(), c.why.c_str(), c.scr.c_str(), diag_dur(c.up).c_str());
  if (c.pc) n += snprintf(b + n, sizeof b - n, " pc %08x", unsigned(c.pc));
  if (c.btN) n += snprintf(b + n, sizeof b - n, " bt");
  for (int i = 0; i < c.btN && i < 8; i++) n += snprintf(b + n, sizeof b - n, " %08x", unsigned(c.bt[i]));
  snprintf(b + n, sizeof b - n, " heap %uK min %uK blk %uK psram %uK", unsigned(c.heapK), unsigned(c.minK), unsigned(c.blkK), unsigned(c.psramK));
  return String(b);
}

// The file with line added at the end, keeping the newest keep lines.
inline String crash_keep(const String &file, const String &line, int keep = 20) {
  String all = file;
  if (all.length() && !all.endsWith("\n")) all += "\n";
  all += line + "\n";
  int lines = 0;
  for (unsigned i = 0; i < all.length(); i++) lines += all[i] == '\n';
  while (lines-- > keep) all = all.substring(all.indexOf('\n') + 1);
  return all;
}

inline String crash_last(const String &file) {  // the newest line, "" if none
  String f = file;
  f.trim();
  return f.substring(f.lastIndexOf('\n') + 1);
}

// The word after key in a crash line ("" if missing); word 0 is the time.
inline String crash_word(const String &line, int n) {
  int a = 0;
  for (int i = 0; i < n && a >= 0; i++) a = line.indexOf(' ', a) < 0 ? -1 : line.indexOf(' ', a) + 1;
  if (a < 0) return "";
  const int e = line.indexOf(' ', a);
  return line.substring(a, e < 0 ? line.length() : e);
}
inline String crash_after(const String &line, const char *key) {
  for (int i = 1;; i++) {
    const String w = crash_word(line, i);
    if (w.isEmpty()) return "";
    if (w == key) return crash_word(line, i + 1);
  }
}

// When a crash line was written, as "2h" ago; "" when either clock was unknown.
inline String crash_ago(const String &line, uint32_t now) {
  const uint32_t at = crash_word(line, 0).toInt();
  return at > 1700000000 && now >= at ? diag_dur(now - at) : String("");
}

// The diagnostics added to a report. Short (the Sticky's QR, which holds about 586 bytes): letters, digits, dots and
// spaces only, so it stays short when encoded. Full (the phone's links and the log file): every figure and the last crash.
inline String diag_text(uint32_t up, uint32_t heapK, uint32_t minK, uint32_t blkK, uint32_t psramK, const String &last,
                        uint32_t now, bool full) {
  char b[120];
  if (full) snprintf(b, sizeof b, "Diag %s up %s heap %uK min %uK blk %uK psram %uK", FW_VERSION, diag_dur(up).c_str(),
                     unsigned(heapK), unsigned(minK), unsigned(blkK), unsigned(psramK));
  else snprintf(b, sizeof b, "Diag %s up %s heap %uK blk %uK", FW_VERSION, diag_dur(up).c_str(), unsigned(heapK), unsigned(blkK));
  String s = b;
  if (last.isEmpty()) return s;
  const String ago = crash_ago(last, now), pc = crash_after(last, "pc");
  s += String("\nLast crash") + (ago.length() ? " " + ago + " ago" : String(""));
  if (full) return s + " " + last.substring(last.indexOf(' ') + 1);
  return s + " " + crash_word(last, 2) + " " + crash_word(last, 3) + (pc.length() ? " pc " + pc : String(""));
}

// 04p / 04q: the link for the Sticky's QR, with as much of diag as fits (all, its first line, or none).
constexpr unsigned REPORT_QR_MAX = 585;  // version 16 at ECC low: the 260 px frame draws it at 3 px a module
inline String report_qr_url(const Report &r, const String &body, bool vi, bool mail, const String &diag) {
  const int nl = diag.indexOf('\n');
  for (const String &d : {diag, nl < 0 ? String("") : diag.substring(0, nl), String("")}) {
    const String u = mail ? report_mail_url(r, body, vi, d) : report_gh_url(r, body, vi, d);
    if (u.length() <= REPORT_QR_MAX || d.isEmpty()) return u;
  }
  return "";
}
