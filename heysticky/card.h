// microSD on the panel's SPI bus (Seeed_GFX2 owns the bus; never end()/begin() it), /todo.md and /notes/.
// Mount sequence follows Seeed's reTerminal_Sticky_SDcard_BW example.
#pragma once
#include <SD.h>
#include <esp_task_wdt.h>
#include <algorithm>
#include <bus/Bus_SPI.h>
#include <driver/gpio.h>
#include "pins.h"
#include "todo.h"
#include "notes.h"
#include "settings.h"
#include "store.h"

extern Seeed_GFX display;
inline bool g_sdOk = false;
inline bool g_todoUnsaved = false;  // a change that did not reach the card yet (card pulled)
inline std::vector<Task> g_tasks;

inline bool sd_inserted() { return digitalRead(PIN_SD_DETECT) == LOW; }  // card-detect switch pulls the pin low

inline bool sd_mount() {
  SD.end();
  for (gpio_num_t p : {GPIO_NUM_12, GPIO_NUM_13, GPIO_NUM_14, GPIO_NUM_8}) gpio_set_pull_mode(p, GPIO_PULLUP_ONLY);
  pinMode(PIN_SD_EN, OUTPUT);
  digitalWrite(PIN_SD_EN, HIGH);  // slot power
  pinMode(PIN_SD_DETECT, INPUT_PULLUP);
  delay(100);
  if (!sd_inserted()) {  // card-detect switch: no card -> no slow SD.begin() attempts (they froze To-do / Notes)
    Serial.println("[sd] no card (detect)");
    return g_sdOk = false;
  }
  SPIClass *spi = static_cast<Bus_SPI &>(display.panel().driver().bus()).spiInstance();
  for (uint32_t hz : {4000000u, 1000000u}) {
    if (spi && SD.begin(PIN_SD_CS, *spi, hz)) {
      Serial.printf("[sd] mounted %lu MHz, %llu MB, detect=%d\n", hz / 1000000, SD.cardSize() >> 20, digitalRead(PIN_SD_DETECT));
      return g_sdOk = true;
    }
    SD.end();
  }
  Serial.printf("[sd] no card (detect=%d)\n", digitalRead(PIN_SD_DETECT));
  return g_sdOk = false;
}

inline bool sd_fail(const char *what) {
  Serial.printf("[sd] %s failed\n", what);
  return g_sdOk = false;
}

// ---------- Where To-do and Notes live: the Sticky's flash (store.h) or, once moved (04i1), the card ----------
inline bool g_tnCard = false;  // NVS "tn_store" = "card"
inline fs::FS &tn_fs() { return g_tnCard ? static_cast<fs::FS &>(SD) : static_cast<fs::FS &>(LittleFS); }
inline bool tn_up() { return g_tnCard ? g_sdOk : g_flashOk; }        // ready, without mounting
inline bool tn_mount() { return g_tnCard ? sd_mount() : flash_mount(); }
inline bool g_tnFull = false;  // the last save was refused or failed on the Sticky: it is full (02n)
inline bool tn_fail(const char *what) {
  if (g_tnCard) return sd_fail(what);
  Serial.printf("[flash] %s failed\n", what);
  return false;
}

// ---------- Sticky storage space (only while To-do and Notes are on the Sticky; a card's space is its own) ----------
inline bool g_tnAlmost = false;  // the last save left it 90% full or more (02m)
inline unsigned char tn_space() { return g_tnCard || !g_flashOk ? FS_OK : fs_level(LittleFS.usedBytes(), LittleFS.totalBytes()); }

// Whether a save of `bytes` to `path` may go ahead: when full, only one that doesn't grow the file (a deleted task).
inline bool tn_room(const String &path, size_t bytes) {
  g_tnFull = false;
  if (tn_space() != FS_FULL) return true;
  File f = LittleFS.exists(path) ? LittleFS.open(path) : File();
  const size_t old = f ? f.size() : 0;
  g_tnFull = bytes > old;
  if (g_tnFull) Serial.println("[flash] full: save refused");
  return !g_tnFull;
}
inline void tn_saved() { g_tnAlmost = tn_space() == FS_ALMOST; }

// 04i1a: with To-do and Notes on the Sticky, a card that goes in (or is in at start) brings up Move to SD card?
// once (NVS "tn_mvask"); the Move button in 04i stays. screens.h shows it when no editor is open.
inline bool g_sdBadDue = false;  // 04i5: a card went in (or is in at start) and won't mount; shown once
inline bool g_tnAskMove = false;
inline bool g_tnPrompt = false;  // 04i1 is showing as 04i1a: Not now instead of Cancel
inline void tn_card_in() { g_tnAskMove = !g_tnCard && g_sdOk && cfg_get("tn_mvask").isEmpty(); }
inline void tn_mvasked() { g_tnAskMove = false; cfg_set("tn_mvask", "1"); }

// After sd_mount() at boot. The first start with this firmware keeps To-do and Notes on a card that already holds
// them (v1.5.0 and earlier saved only there); otherwise they live on the Sticky.
inline void tn_begin() {
  flash_mount();
  String s = cfg_get("tn_store");
  if (s.isEmpty()) {
    s = g_sdOk && (SD.exists("/todo.md") || SD.exists("/notes")) ? "card" : "sticky";
    cfg_set("tn_store", s);
  }
  g_tnCard = s == "card";
  Serial.printf("[tn] To-do and Notes on the %s\n", g_tnCard ? "card" : "Sticky");
  tn_card_in();
  g_sdBadDue = sd_inserted() && !g_sdOk;
}

// Whole file via tmp + rename, so a reset mid-save never leaves a half-written file.
inline bool put_file(fs::FS &fs, const String &path, const String &tmp, const String &s) {
  File f = fs.open(tmp, FILE_WRITE);
  if (!f) return false;
  const bool ok = f.print(s) == s.length();
  f.close();
  if (!ok) return false;
  fs.remove(path);
  return fs.rename(tmp, path);
}

inline bool todo_load() {
  if (!tn_up() && !tn_mount()) return false;
  fs::FS &fs = tn_fs();
  File root = fs.open("/");
  if (!root) return tn_fail("open /");
  root.close();
  if (!fs.exists("/todo.md") && fs.exists("/todo.tmp")) fs.rename("/todo.tmp", "/todo.md");  // finish an interrupted save
  g_tasks.clear();
  File f = fs.exists("/todo.md") ? fs.open("/todo.md") : File();
  if (!f) { Serial.println("[todo] no /todo.md yet"); return true; }  // empty list; the first save creates it
  while (f.available()) {
    String l = f.readStringUntil('\n');
    if (l.endsWith("\r")) l.remove(l.length() - 1);
    g_tasks.push_back(todo_parse(l));
  }
  f.close();
  Serial.printf("[todo] loaded %u lines\n", unsigned(g_tasks.size()));
  return true;
}

// Write /todo.tmp, then swap it in, so a reset mid-save never leaves a half-written /todo.md.
inline String todo_text() {
  String s;
  for (const Task &t : g_tasks) s += todo_format(t) + "\n";
  return s;
}

inline bool todo_save() {
  g_todoUnsaved = true;
  if (!tn_up()) return false;
  const String s = todo_text();
  if (!tn_room("/todo.md", s.length())) return false;  // the change stays unsaved in g_tasks
  if (!put_file(tn_fs(), "/todo.md", "/todo.tmp", s)) { g_tnFull = !g_tnCard; return tn_fail("save /todo.md"); }  // a failed write on the Sticky is a full one
  g_todoUnsaved = false;
  tn_saved();
  Serial.printf("[todo] saved %u bytes\n", unsigned(s.length()));
  return true;
}

// Retry from the no-card screen: keep an unsaved change rather than reloading over it.
inline bool todo_retry() {
  if (!tn_mount()) return false;
  return g_todoUnsaved ? todo_save() : todo_load();
}

// ---------- /notes/NNN.md ----------
inline std::vector<NoteHead> g_notes;  // newest first
inline Note g_note;                    // the note being viewed / saved
inline bool g_noteUnsaved = false;     // g_note did not reach the card yet (card pulled)

inline String read_upto(File &f, unsigned cap) {
  String s;
  s.reserve(min<unsigned>(f.size(), cap));
  while (f.available() && s.length() < cap) s += char(f.read());
  return s;
}

inline bool notes_dir() {
  if (!tn_up() && !tn_mount()) return false;
  if (!tn_fs().exists("/notes") && !tn_fs().mkdir("/notes")) return tn_fail("mkdir /notes");
  return true;
}

inline bool notes_scan() {
  if (!notes_dir()) return false;
  File dir = tn_fs().open("/notes");
  if (!dir) return tn_fail("open /notes");
  g_notes.clear();
  std::vector<int> tmps;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    const String name = f.name();
    const int num = note_file_num(name);
    if (num > 0 && !f.isDirectory()) {
      String head;  // title line + first lines of the body, enough for the preview
      while (f.available() && head.length() < 400) head += f.readStringUntil('\n') + "\n";
      const Note n = note_parse(head);
      g_notes.push_back({num, n.title, note_preview(n.body)});
    } else if (note_file_num(name, ".tmp") > 0) {
      tmps.push_back(note_file_num(name, ".tmp"));
    }
    f.close();
  }
  dir.close();
  bool again = false;
  for (int t : tmps) {  // finish an interrupted save, or drop a stale temp file
    if (tn_fs().exists(note_path(t))) tn_fs().remove(note_path(t, ".tmp"));
    else again |= tn_fs().rename(note_path(t, ".tmp"), note_path(t));
  }
  if (again) return notes_scan();
  std::sort(g_notes.begin(), g_notes.end(), [](const NoteHead &a, const NoteHead &b) { return a.num > b.num; });
  Serial.printf("[notes] %u notes\n", unsigned(g_notes.size()));
  return true;
}

inline bool note_read(int num) {
  if (!tn_up()) return false;
  File f = tn_fs().open(note_path(num));
  if (!f) return tn_fail("open note");
  g_note = note_parse(read_upto(f, NOTE_BYTES));
  g_note.num = num;
  f.close();
  return true;
}

// Saves g_note (a new note takes the next number), via NNN.tmp + rename like todo_save().
inline bool note_save() {
  g_noteUnsaved = true;
  if (!notes_dir()) return false;
  if (!g_note.num) g_note.num = g_notes.empty() ? 1 : g_notes.front().num + 1;
  const String path = note_path(g_note.num), s = note_format(g_note);
  if (!tn_room(path, s.length())) return false;
  if (!put_file(tn_fs(), path, note_path(g_note.num, ".tmp"), s)) { g_tnFull = !g_tnCard; return tn_fail("save note"); }
  g_noteUnsaved = false;
  tn_saved();
  Serial.printf("[notes] saved %s, %u bytes\n", path.c_str(), unsigned(s.length()));
  return notes_scan();
}

inline bool note_delete(int num) {
  if (!tn_up()) return false;
  if (tn_fs().exists(note_path(num)) && !tn_fs().remove(note_path(num))) return tn_fail("remove note");
  return notes_scan();
}

inline bool notes_retry() {
  if (!tn_mount()) return false;
  return g_noteUnsaved ? note_save() : notes_scan();
}

// ---------- 04i1 Move to SD card ----------
constexpr const char *NOTE_INSTR_PATH = "/ai/note-instructions.txt";  // 06h2 Note instructions, kept with the notes
constexpr size_t NOTE_INSTR_MAX = 2000;                               // characters

inline String file_text(fs::FS &fs, const String &path) {  // "" if missing (exists() first: LittleFS logs an error otherwise)
  File f = fs.exists(path) ? fs.open(path) : File();
  if (!f) return String();
  const String s = read_upto(f, f.size());
  f.close();
  return s;
}

// Copies To-do, Notes and the note instructions from the Sticky to the card, then switches to the card and clears
// the Sticky. A card's own To-do and Notes are kept: its tasks come first, the Sticky's notes take numbers after its
// last. Any failure removes what was copied and leaves everything on the Sticky.
inline bool tn_can_move() { return !g_tnCard && g_sdOk; }  // 04i shows Move to SD card

inline bool tn_move_to_card() {
  if (!tn_can_move() || !flash_mount() || !notes_scan()) return false;  // notes_scan: the Sticky's notes, newest first
  std::vector<String> made;
  auto undo = [&](const char *what) {
    for (const String &p : made) SD.remove(p);
    Serial.printf("[tn] move failed: %s\n", what);
    return false;
  };
  if (!SD.exists("/notes") && !SD.mkdir("/notes")) return undo("mkdir /notes");
  int top = 0;
  if (File d = SD.open("/notes")) {
    for (File f = d.openNextFile(); f; f = d.openNextFile()) { top = max(top, note_file_num(f.name())); f.close(); }
    d.close();
  }
  for (auto n = g_notes.rbegin(); n != g_notes.rend(); ++n) {  // oldest first, so the order is kept
    esp_task_wdt_reset();  // a long list on a slow card mustn't trip the 90 s loop watchdog
    const String s = file_text(LittleFS, note_path(n->num));
    if (!s.length()) return undo("read note");
    const String to = note_path(++top);
    if (!put_file(SD, to, note_path(top, ".tmp"), s)) return undo("write note");
    made.push_back(to);
  }
  const String instr = file_text(LittleFS, NOTE_INSTR_PATH);
  if (instr.length()) {
    if (!SD.exists("/ai")) SD.mkdir("/ai");
    if (!put_file(SD, NOTE_INSTR_PATH, "/ai/note-instructions.tmp", instr)) return undo("write note instructions");
  }
  String todo = file_text(SD, "/todo.md");
  if (todo.length() && !todo.endsWith("\n")) todo += "\n";
  if (!put_file(SD, "/todo.md", "/todo.tmp", todo + todo_text())) return undo("write /todo.md");  // last: the switch
  cfg_set("tn_store", "card");
  g_tnCard = true;
  tn_mvasked();
  LittleFS.remove("/todo.md");
  for (const NoteHead &n : g_notes) LittleFS.remove(note_path(n.num));
  LittleFS.remove(NOTE_INSTR_PATH);
  Serial.printf("[tn] moved %u tasks, %u notes to the card\n", unsigned(g_tasks.size()), unsigned(g_notes.size()));
  todo_load();
  notes_scan();
  return true;
}

// ---------- 04i SD Card / SD Files ----------

struct SdFile { String name; uint32_t size; int items; };  // items >= 0: a folder holding that many entries
inline String g_dir = "/";            // the folder 04k shows
inline std::vector<SdFile> g_files;   // its entries, filled by sd_dir_scan(): folders first, then A-Z
inline size_t g_fileCount = 0;        // files on the whole card (04i), counted by sd_files_scan()
constexpr size_t SD_FILES_MAX = 500;  // ponytail: list / count cap, keeps RAM and scan time bounded on a full card

inline bool sd_hidden(const String &name) { return name.startsWith(".") || name == "System Volume Information"; }

inline void sd_count(File dir, int depth) {
  for (File f = dir.openNextFile(); f && g_fileCount < SD_FILES_MAX; f = dir.openNextFile()) {
    if (sd_hidden(f.name())) { f.close(); continue; }
    if (f.isDirectory()) { if (depth < 4) sd_count(f, depth + 1); }
    else g_fileCount++;
    f.close();
  }
}

inline bool sd_files_scan() {  // 04i: total file count
  g_fileCount = 0;
  if (!g_sdOk && !sd_mount()) return false;
  File root = SD.open("/");
  if (!root) return sd_fail("open /");
  sd_count(root, 0);
  root.close();
  return true;
}

inline bool sd_dir_scan() {  // 04k: the entries of g_dir
  g_files.clear();
  if (!g_sdOk && !sd_mount()) return false;
  File dir = SD.open(g_dir);
  if (!dir || !dir.isDirectory()) { g_dir = "/"; dir = SD.open("/"); }  // folder gone (card swapped): back to the top
  if (!dir) return sd_fail("open folder");
  for (File f = dir.openNextFile(); f && g_files.size() < SD_FILES_MAX; f = dir.openNextFile()) {
    if (sd_hidden(f.name())) { f.close(); continue; }
    int items = -1;
    if (f.isDirectory()) {
      items = 0;
      for (File c = f.openNextFile(); c && items < int(SD_FILES_MAX); c = f.openNextFile()) { items += !sd_hidden(c.name()); c.close(); }
    }
    g_files.push_back({f.name(), uint32_t(f.size()), items});
    f.close();
  }
  dir.close();
  std::sort(g_files.begin(), g_files.end(), [](const SdFile &a, const SdFile &b) {
    return sd_before(a.items >= 0, a.name.c_str(), b.items >= 0, b.name.c_str());
  });
  return true;
}
