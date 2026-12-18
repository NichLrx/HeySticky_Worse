// AI requests and replies (PLAN_AI.md §4). No I/O here, so tools/ai_test.cpp checks it on the Mac.
// Speech-to-text: OpenAI-style multipart upload, reply {"text": "..."}.
// Sorting: OpenAI-style chat, the model answers one JSON object: todo / note / unsure.
// Report a bug (04t Tell the AI): the same chat with BUG_PROMPT, the model answers bug / unclear.
#pragma once
#include <cctype>
#include <string>
#include <vector>
#include <ArduinoJson.h>
#include "todo.h"
#include "notes.h"

// Tested against DeepSeek V4 Flash on 2026-11-18 (V4.1 Flash 1017 via OpenRouter is the default since 2026-11-19) (EN, VI, ZH, mixed, ideas, mumbling, fake subtitles; see PLAN_AI.md AI-05).
// ponytail: a fluent fake ("明天上午9点，9号楼") still passes as a to-do; a loudness gate before upload would catch it.
constexpr const char *AI_PROMPT =
    "You sort one voice memo for a small e-paper to-do and notes device.\n"
    "Reply with ONE JSON object and nothing else:\n"
    "{\"type\":\"todo\",\"todos\":[{\"text\":\"…\",\"due\":\"YYYY-MM-DD HH:MM\"}]}  - things to do; one item per task; short "
    "imperative text starting with a capital letter; \"due\" only when a day or time was said for THAT task (never guess "
    "one); \"YYYY-MM-DD\" when no time; resolve against Now; \"by/before <day>\" means that day\n"
    "{\"type\":\"note\",\"title\":\"…\",\"body\":\"…\"}  - anything to keep that is not a task: ideas, thoughts, "
    "information (\"I have an idea…\" is a note even when it mentions doing something); follow the note instructions\n"
    "{\"type\":\"unsure\"}  - clear words, but you cannot tell whether they are a to-do or a note\n"
    "{\"type\":\"complete\",\"task\":N}  - ONLY when the transcript starts with the label \"completed\" (a colon may be missing): "
    "the person finished a task; N is the number of that task in Open tasks\n"
    "{\"type\":\"nomatch\"}  - a \"completed\" label, but no open task clearly matches, or two or more match equally\n"
    "LABELS: when the transcript starts with the word \"to-do\" (or \"todo\"), say it as a label, usually with a colon: "
    "the type is todo, whatever follows. The same with \"note\": the type is note. The label itself is never part of an item, "
    "title or body. Without a label, decide as described above and never reply complete or nomatch.\n"
    "{\"type\":\"unclear\"}  - no clear meaning: mumbling, noise, filler words, a description of a sound\n"
    "Write every item, title and body in the Output language, translating anything said in another language.\n"
    "The transcript comes from speech-to-text, which turns mumbling or noise into fluent text in a random language "
    "(often a short Chinese, Japanese or Korean phrase, or subtitle lines like \"Thank you for watching\"). If the "
    "transcript does not read like something a person said to their to-do and notes device, reply unclear.";

// 04t Tell the AI: the take becomes a public GitHub issue (04r shows it first). English for the maintainer, whatever the device language.
constexpr const char *BUG_PROMPT =
    "You turn one voice memo into a short bug report for HeySticky, a small e-paper to-do and notes device with Wi-Fi, "
    "weather, a clock, voice notes and a phone setup page.\n"
    "Reply with ONE JSON object and nothing else:\n"
    "{\"type\":\"bug\",\"title\":\"…\",\"body\":\"…\"}  - title: what is wrong, at most 40 characters, no full stop; "
    "body: what happened, when or after what, and what was expected, in plain first-person sentences, at most 300 characters\n"
    "{\"type\":\"unclear\"}  - no clear meaning: mumbling, noise, filler words, or nothing about the device\n"
    "Write in English, translating anything said in another language. The report is posted publicly: leave out names, "
    "email addresses, phone numbers, street addresses, Wi-Fi names and passwords.\n"
    "The transcript comes from speech-to-text, which turns mumbling or noise into fluent text in a random language "
    "(often a short Chinese, Japanese or Korean phrase, or subtitle lines like \"Thank you for watching\"). If the "
    "transcript does not read like someone describing a problem with their device, reply unclear.";

constexpr unsigned AI_TASK_MAX = 200;  // bytes per to-do line text
constexpr unsigned BUG_TITLE_MAX = 80, BUG_BODY_MAX = 400;  // bytes; the prompt asks for 40 / 300 characters

inline const char *const DAY_NAMES[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

// ---------- OpenRouter routing (06h1 / 06h2), sent only to an OpenRouter URL: other APIs may reject unknown fields ----------
// zdr: only hosts that keep no data; a model with none is refused, so the 06h test fails before it is saved.
//      Always on for speech-to-text; 06h2 has a switch (key ai_zdr, on by default).
// sort: "" = OpenRouter's balanced default, "throughput" = Nitro, "price" = Floor.
// order: "groq, deepinfra" = hosts tried first; fallback stays on, so a host that is down is not an error.
struct Route {
  bool on = false;
  String sort, order;
  bool zdr = true;
};
inline bool is_openrouter(const String &url) { return url.indexOf("openrouter.ai") >= 0; }
inline void route_json(JsonObject p, const Route &r) {
  if (r.zdr) p["zdr"] = true;
  if (r.sort.length()) p["sort"] = r.sort.c_str();
  std::string t;
  for (const char c : std::string(r.order.c_str()) + ",") {
    if (c != ',') {
      if (c != ' ') t += char(tolower(c));
    } else if (t.size()) {
      p["order"].add(t);
      t.clear();
    }
  }
}

// ---------- speech-to-text: multipart body = head + WAV + tail ----------
inline String mp_field(const String &boundary, const char *name, const String &value) {
  return "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + name + "\"\r\n\r\n" + value + "\r\n";
}
inline String mp_head(const String &boundary, const String &model, const Route &r = Route()) {
  String prov;
  if (r.on) {
    JsonDocument p;
    route_json(p.to<JsonObject>(), r);
    std::string j;
    serializeJson(p, j);
    prov = mp_field(boundary, "provider", String(j.c_str()));
  }
  return mp_field(boundary, "model", model) + prov + "--" + boundary +
         "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"memo.wav\"\r\nContent-Type: audio/wav\r\n\r\n";
}
inline String mp_tail(const String &boundary) { return "\r\n--" + boundary + "--\r\n"; }

inline String ai_text(const char *reply) {  // {"text": "..."} -> the transcript ("" if not that shape)
  JsonDocument d;
  if (deserializeJson(d, reply)) return "";
  String t = d["text"] | "";
  t.trim();
  return t;
}

// ---------- sorting ----------
// OpenRouter only: zero data retention + the 06h2 routing, and no thinking (~1 s instead of ~4 s, same sorting).
inline void route_chat(JsonDocument &d, const Route &r) {
  if (!r.on) return;
  route_json(d["provider"].to<JsonObject>(), r);
  d["reasoning"]["enabled"] = false;
}

// now = "YYYY-MM-DD HH:MM" local.
// vi: the device's system language; every item comes back in it, so the fonts can always draw it.
// bug: 04t Tell the AI, BUG_PROMPT and the transcript only.
// A "completed:" memo is the only one that gets the open tasks (numbered) sent with it.
inline bool ai_is_completed(const String &t) {
  unsigned i = 0;
  while (i < t.length() && !isalnum((unsigned char)t[i]) && (unsigned char)t[i] < 0x80) i++;
  static const char kw[] = "completed";
  for (unsigned k = 0; k < 9; k++)
    if (i + k >= t.length() || tolower((unsigned char)t[i + k]) != kw[k]) return false;
  return true;
}

inline String ai_body(const String &model, const Route &r, bool vi, const String &now, const String &instructions, const String &transcript, bool bug = false,
                      const std::vector<String> *open = nullptr) {
  JsonDocument d;
  d["model"] = model.c_str();
  d["temperature"] = 0;
  d["response_format"]["type"] = "json_object";
  route_chat(d, r);
  JsonArray m = d["messages"].to<JsonArray>();
  JsonObject s = m.add<JsonObject>();
  s["role"] = "system";
  s["content"] = bug ? BUG_PROMPT : AI_PROMPT;
  std::string u;
  if (!bug) {
    u = std::string("Now: ") + now.c_str();
    if (now.length() >= 10) u += std::string(" (") + DAY_NAMES[weekday(ymd_num(now))] + ")";
    u += std::string("\nOutput language: ") + (vi ? "Vietnamese" : "English");
    u += std::string("\nNote instructions: ") + (instructions.length() ? instructions.c_str() : "(none)") + "\n";
    if (open && ai_is_completed(transcript)) {
      u += "Open tasks:\n";
      if (open->empty()) u += "(none)\n";
      for (size_t i = 0; i < open->size(); i++) u += std::to_string(i + 1) + ". " + (*open)[i].c_str() + "\n";
    }
  }
  u += std::string("Transcript: ") + transcript.c_str();
  JsonObject us = m.add<JsonObject>();
  us["role"] = "user";
  us["content"] = u;
  std::string out;
  serializeJson(d, out);
  return String(out.c_str());
}

inline String ai_content(const char *reply) {  // chat reply -> choices[0].message.content
  JsonDocument d;
  if (deserializeJson(d, reply)) return "";
  return String(d["choices"][0]["message"]["content"] | "");
}

enum AiKind : uint8_t { AI_BAD, AI_TODO, AI_NOTE, AI_UNSURE, AI_UNCLEAR, AI_BUG, AI_COMPLETE, AI_NOMATCH };  // AI_BUG: title + body in note
struct AiResult {
  AiKind kind = AI_BAD;
  std::vector<Task> todos;
  Note note;
  int complete = 0;  // AI_COMPLETE: the 1-based number in the Open tasks list that was sent
};

inline String utf8_cut(const String &s, unsigned maxBytes) {  // at most maxBytes, never splitting a character
  if (s.length() <= maxBytes) return s;
  unsigned n = maxBytes;
  while (n && (uint8_t(s[n]) & 0xC0) == 0x80) n--;
  return s.substring(0, n);
}
inline String one_line(String s, unsigned maxBytes) {  // line breaks and tabs become spaces
  for (unsigned i = 0; i < s.length(); i++)
    if (s[i] == '\n' || s[i] == '\r' || s[i] == '\t') s[i] = ' ';
  s = utf8_cut(s, maxBytes);
  s.trim();
  return s;
}

// The model's answer; code fences or words around the JSON object are ignored.
inline AiResult ai_parse(const String &content) {
  AiResult r;
  const int a = content.indexOf('{'), b = content.lastIndexOf('}');
  if (a < 0 || b <= a) return r;
  JsonDocument d;
  if (deserializeJson(d, content.c_str() + a, size_t(b - a + 1))) return r;
  const String type = d["type"] | "";
  if (type == "todo") {
    for (JsonObject t : d["todos"].as<JsonArray>()) {
      Task k;
      k.text = one_line(t["text"] | "", AI_TASK_MAX);
      const String due = t["due"] | "";
      if (valid_due(due)) k.due = due;
      if (k.text.length()) r.todos.push_back(k);
    }
    if (!r.todos.empty()) r.kind = AI_TODO;
  } else if (type == "note") {
    r.note.title = one_line(d["title"] | "", TITLE_MAX);
    String body = utf8_cut(d["body"] | "", NOTE_BYTES - 3 - r.note.title.length());  // the note file limit
    body.trim();
    r.note.body = body;
    if (r.note.title.length() || r.note.body.length()) r.kind = AI_NOTE;
  } else if (type == "bug") {
    r.note.title = one_line(d["title"] | "", BUG_TITLE_MAX);
    r.note.body = one_line(d["body"] | "", BUG_BODY_MAX);
    if (r.note.title.length() && r.note.body.length()) r.kind = AI_BUG;
  } else if (type == "complete") {
    r.complete = d["task"] | 0;
    r.kind = r.complete >= 1 ? AI_COMPLETE : AI_NOMATCH;
  } else if (type == "nomatch") {
    r.kind = AI_NOMATCH;
  } else if (type == "unsure") {
    r.kind = AI_UNSURE;
  } else if (type == "unclear") {
    r.kind = AI_UNCLEAR;
  }
  return r;
}
