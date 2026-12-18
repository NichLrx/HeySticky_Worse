<h1 align="center">
  <img src="assets/logo.png#gh-light-mode-only" alt="HeySticky" width="360">
  <img src="assets/logo-dark.png#gh-dark-mode-only" alt="HeySticky" width="360">
</h1>

<p align="center">
  <strong>Glance, don't scroll.</strong><br>
  To-dos, notes, books and live dashboards on an e-paper screen, added by voice or from your phone.
</p>

<p align="center">
  <a href="#getting-started">Getting started</a> &middot;
  <a href="#features">Features</a> &middot;
  <a href="#ai-setup">AI setup</a> &middot;
  <a href="#ai-usage-setup">AI Usage setup</a> &middot;
  <a href="https://github.com/NichLrx/HeySticky_Worse/releases">Releases</a>
</p>

<p align="center">
  <a href="https://github.com/NichLrx/HeySticky_Worse/releases/latest"><img src="https://img.shields.io/github/v/release/NichLrx/HeySticky_Worse" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue" alt="License: MIT"></a>
</p>

> [!NOTE]
> **This is HeySticky_Worse, a personal fork of [HeySticky](https://github.com/TaDuy2005/heysticky) by TaDuy2005.**
> All the credit for the firmware goes to the original project; this fork only adds a few tweaks on top of
> [`c49202f`](https://github.com/TaDuy2005/heysticky/commit/c49202f) (Dec 4, 2026). Please report problems with
> this fork [here](https://github.com/NichLrx/HeySticky_Worse/issues), not upstream.
>
> **What's different:**
> - **Battery saver:** Wi-Fi stays off until something needs it, there's no automatic update check
>   (Settings › Software Update still checks when you ask), and Bambu Lab and AI Usage polling are off.
> - **Sleep now:** double-press the top button to go to sleep.
> - **Boot splash** with a battery indicator.
> - **Voice to-dos on Home:** to-dos you add by voice show on the Home screen.
> - **Full to-do text:** long to-dos are no longer cut off.
> - **Software Update and bug reports** point at this fork, so updating never swaps in the original firmware.
>
> Everything below is the original README, with the install links changed to point here.

![HeySticky on a reTerminal Sticky, cycling through Home, To-do, voice input, Notes, Reader, AI Usage and Bambu Lab, each with a handwritten note pointing at what it does](assets/hero.gif)

HeySticky is personal assistant firmware for the **Seeed reTerminal Sticky** (ESP32-S3, 3.97" e-paper, portrait).
The screen is a dashboard you read at a glance: the clock and weather, today's to-dos, your notes, a book, your
Claude and Codex limits, or a 3D print in progress. You add things by holding a button and talking, or from a page on
your phone. Every screen, the phone page and voice input work in **English and Tiếng Việt**, including sentences that
mix both.

> [!WARNING]
> **Installed HeySticky before v1.3.1? Update once over USB.** Earlier versions use a flash layout that can't take a
> Wi-Fi update this big, so Software Update can't install it. Install the latest version once from Sticky Playground
> or with esptool ([Getting started](#getting-started)); after that, updates come over Wi-Fi again. Settings stay;
> to-dos, notes and books are on the card.

## Getting started

You need a reTerminal Sticky and a microSD card (FAT32).

### 1. Install the firmware

**This fork:** there is no prebuilt release yet, so [build from source](#build-from-source) and flash with
`tools/build.sh -u -p <port>`. The Seeed Sticky Playground and the upstream releases install the original HeySticky,
not this fork.

**From a GitHub Release:** download the files from the [latest release](https://github.com/NichLrx/HeySticky_Worse/releases/latest)
and write them with [esptool](https://github.com/espressif/esptool):

```bash
esptool --chip esp32s3 --baud 460800 write-flash --flash-mode dio --flash-freq 80m --flash-size 32MB \
  0x0 bootloader.bin 0x8000 partition-table.bin 0xe000 boot_app0.bin 0x10000 heysticky.bin
```

Later versions install from **Settings › Software Update** over Wi-Fi, with rollback if the new version fails to
start. Notes, to-dos and settings stay.

### 2. Connect your phone

With no saved Wi-Fi, the Sticky opens **Web setup** by itself (later, turn it on in Settings). Two buttons at the top
pick how your phone connects:

- **Hotspot:** the Sticky starts its own hotspot, `HeySticky-Setup`, with a new random password each time. Scan the QR
  code to join, then open `192.168.4.1`, or let the page open by itself.
- **Home Wi-Fi:** once the Sticky is on your Wi-Fi, it shows a QR code and its address on your network (for example
  `192.168.1.42`). Your phone stays on your Wi-Fi.

> [!CAUTION]
> On Home Wi-Fi, anyone on that network can open the setup page, and it isn't encrypted. Web setup turns itself off
> after 5 minutes without the phone.

### 3. Set up

On the phone page, set **Profile** (name, city) and **Wi-Fi** (up to 5 networks, or stay offline). Turn Web setup off
on the Sticky when you're done. For voice input, continue with [AI setup](#ai-setup).

## Features

Screens below are from the Figma design; the photo above is the real device.

<table>
<tr>
<td width="220"><img src="assets/screens/todo.png" alt="To-do list" width="200"></td>
<td><b>To-do.</b> Tap to tick, long-tap to open. Tasks can have a deadline and keep when they were created.</td>
</tr>
<tr>
<td><img src="assets/screens/todo-deadline.png" alt="Task with deadline" width="200"></td>
<td><b>Task details.</b> Deadline with date and 12-hour time, Created stamp, Delete and Done.</td>
</tr>
<tr>
<td><img src="assets/screens/note.png" alt="Note view" width="200"></td>
<td><b>Notes.</b> Read and delete on the Sticky; create and edit by voice or on the phone.</td>
</tr>
<tr>
<td><img src="assets/screens/reader.png" alt="Reader library" width="200"><br><br>
<img src="assets/screens/reader-page.png" alt="Book page with a picture" width="200"></td>
<td><b>Reader.</b> EPUB (with pictures), TXT and Markdown books from the card. Opens where you left off, with
Contents, font and text size. Laid out by the <a href="https://github.com/crosspoint-reader/crosspoint-reader">CrossPoint
Reader</a> engine, built in.</td>
</tr>
<tr>
<td><img src="assets/screens/listening.png" alt="Listening" width="200"></td>
<td><b>AI voice.</b> Hold the top button and talk (up to 60 s). An AI turns it into to-dos with deadlines
("tomorrow at 9") or a note written your way, in English, Vietnamese or both. Needs your own API key
(<a href="#ai-setup">AI setup</a>).</td>
</tr>
<tr>
<td><img src="assets/screens/ai-done.png" alt="Added" width="200"></td>
<td><b>Done.</b> Shows what it saved, with Try again if it got it wrong.</td>
</tr>
<tr>
<td><img src="assets/screens/bambu.png" alt="Bambu Lab Monitor printing" width="200"></td>
<td><b>Bambu Lab Monitor.</b> A print at a glance: progress, layer, time left, temperatures, AMS trays and the plate
picture, live from Bambu's cloud. Sign in on the phone page; the Sticky keeps a token, not the password.</td>
</tr>
<tr>
<td><img src="assets/screens/ai-usage.png" alt="AI Usage: Claude limits as rings" width="200"></td>
<td><b>AI Usage.</b> Your Claude and Codex plan limits as rings: how much of each window is used and when it resets.
Read by a small helper on your Mac (<a href="#ai-usage-setup">AI Usage setup</a>).</td>
</tr>
<tr>
<td><img src="assets/screens/sleep.png" alt="Asleep" width="200"></td>
<td><b>Sleep.</b> After 1–10 min idle it sleeps on Home; the clock still updates every minute and the weather every
hour. Bambu Lab, and AI Usage over Wi-Fi, stay awake and warn you on battery. It turns itself off when the battery is
empty.</td>
</tr>
<tr>
<td><img src="assets/screens/settings.png" alt="Settings" width="200"></td>
<td><b>Settings.</b> Lock rotate, Sound, Language &amp; Font, Software Update, Configuration (city, timezone, °C / °F),
Auto-sleep, Web setup, Report a bug, About.</td>
</tr>
<tr>
<td><img src="assets/screens/home-vi.png" alt="Home in Vietnamese" width="200"></td>
<td><b>English and Tiếng Việt.</b> Every screen and the phone page in both. Home shows the clock, weather from
Open-Meteo, indoor temperature and humidity, and today's to-dos.</td>
</tr>
<tr>
<td><img src="assets/screens/update.png" alt="Software Update" width="200"></td>
<td><b>Software Update.</b> Installs new releases over Wi-Fi, with rollback if one fails to start.</td>
</tr>
<tr>
<td><img src="assets/screens/web-setup.png" alt="Web setup on the Sticky: Hotspot and Home Wi-Fi buttons, QR code, hotspot name and password, 192.168.4.1" width="200"><br><br>
<img src="assets/screens/web-setup-home-wifi.png" alt="Web setup on the Sticky with Home Wi-Fi picked: QR code and 192.168.1.42 on the home network" width="200"></td>
<td><b>Web setup.</b> Your phone connects over the Sticky's hotspot or your home Wi-Fi
(<a href="#2-connect-your-phone">Connect your phone</a>).</td>
</tr>
<tr>
<td><img src="assets/screens/phone-setup.png" alt="Phone setup page" width="200"></td>
<td><b>Phone setup page.</b> Name, city, Wi-Fi, fonts, AI keys, the To-do, Notes and Reader pages, and Report a bug.</td>
</tr>
<tr>
<td><img src="assets/screens/phone-todo.png" alt="Phone To-do page" width="200"><br><br>
<img src="assets/screens/phone-notes.png" alt="Phone Notes page" width="200"></td>
<td><b>Phone To-do and Notes.</b> Add, edit, tick and delete; the Sticky redraws at once.</td>
</tr>
<tr>
<td><img src="assets/screens/phone-books.png" alt="Phone Books page" width="200"><br><br>
<img src="assets/screens/phone-fonts.png" alt="Phone Fonts page" width="200"></td>
<td><b>Phone Reader page.</b> Upload EPUB, MD or TXT books, or copy them into <code>/books/</code> on the card.
Add <code>.cpfont</code> fonts from <a href="https://crosspointreader.com/fonts">crosspointreader.com/fonts</a>
(sizes 12 and 14, named like <code>Literata_12.cpfont</code>).</td>
</tr>
<tr>
<td><img src="assets/screens/report-bug.png" alt="Report a bug" width="200"></td>
<td><b>Report a bug.</b> Tell the AI what went wrong, or scan a QR code to open a filled-in GitHub issue.</td>
</tr>
</table>

## Controls

| Action | How |
|---|---|
| Home | Press the top button, or swipe up from the bottom edge |
| Back | DOWN, or swipe left-to-right |
| Next / previous page (To-do, Notes) | Swipe up / down (pages loop) |
| Apps page 2 (Home) | On Apps, swipe right-to-left or press UP |
| Claude / Codex page (AI Usage) | Swipe right-to-left or up / down, or DOWN / UP |
| Scroll a note or SD Files | Swipe, or DOWN = later / UP = earlier |
| Turn a book page (Reader) | Tap the right / left third, swipe up / down, or DOWN / UP |
| Reader menu (Contents, Font, Text size, Library) | Tap the middle of the page |
| Tick a to-do | Tap it |
| Open a to-do | Long-tap it |
| Talk to AI | Hold the top button while you speak (up to 60 s), then let go |
| Sleep now | Double-press the top button (not during an update, web setup, listening or the AI job) |
| Wake from sleep | Press the top button |
| Turn off | Hold UP + DOWN together for 3 s |
| Turn on | Hold the top button for 2 s (a short tap does nothing) |

Bambu Lab and AI Usage turn horizontal when you stand the Sticky on its long edge; **Lock rotate** keeps it portrait.

## AI setup

The Sticky does no speech recognition itself: your recording goes to a speech-to-text service and the text to a chat
AI. Any OpenAI-compatible service works. The default is one [OpenRouter](https://openrouter.ai) key for both.

1. Sign in at [openrouter.ai](https://openrouter.ai), then create a key under **Keys**.
2. On the Sticky, turn on **Web setup** and open the phone page ([Connect your phone](#2-connect-your-phone)).
3. **Integrations › AI › Speech-to-text › + Add model provider.** The Base URL and model are filled in
   (`https://openrouter.ai/api/v1`, `mistralai/voxtral-small-transcribe-3-0`); paste your key and tap **Save**. The
   Sticky sends a short test (half a second of silence) and saves the provider only if it answers.
4. **AI for notes & to-dos › + Add model provider.** Leave Base URL and API key empty to use the same OpenRouter key,
   and Model empty for `deepseek/deepseek-v4.1-flash-1017`. Under **Advanced ›**, **Mode** (Balanced, Fastest or
   Cheapest) tells OpenRouter how to pick the host; turn on **Provider** to name hosts yourself. Tap **Save** (tested
   with a one-word chat).
5. Optional, on the same page: **Note instructions** (an outline, a template or rules, up to 2,000 characters) or
   **Plain text** (save your exact words).

> [!TIP]
> **Cost:** about $0.80–0.95 a month at 20 memos a day of 15 s each (Voxtral Small ≈ $0.60, DeepSeek V4.1 Flash ≈
> $0.18–0.36), plus OpenRouter's fee when you buy credit (5.5 %, at least $0.80). Prices checked 2026-11-19.

**Privacy**

- Each recording goes over HTTPS to the speech-to-text service you set. With OpenRouter, the Sticky asks for
  zero-data-retention (ZDR) providers only, and speech-to-text always uses ZDR.
- For notes & to-dos you can turn ZDR off under **Advanced › Zero Data Retention (ZDR)**. With it off, the provider
  may keep your transcripts and note instructions.
- The chat service gets the transcript, your note instructions, the date, time and language. Nothing else leaves the
  Sticky.
- Keys stay in the Sticky's flash. The phone page only shows their first few characters, and they are never in the
  source or the `.bin`.

## AI Usage setup

AI Usage needs **HeySticky Helper** on a Mac (macOS only for now) with Claude Code and/or Codex signed in. The helper
is one Python file that runs on macOS's own Python 3 and starts at login.

1. Sign in on the Mac if you haven't: run `claude` and type `/login`; for Codex, run `codex login`.
2. On the Sticky, open **Apps › AI Usage** and plug it into the Mac.
3. Paste into Terminal (also on the phone page under **Integrations › AI Usage**, with a Copy button):

   ```bash
   curl -fsSL https://github.com/TaDuy2005/heysticky/releases/latest/download/install-helper.sh | sh
   ```

4. Tap **Pair** when the Sticky asks "Pair with this Mac?". The rings appear within a minute.

> [!NOTE]
> Use a USB-C **data** cable. Charge-only cables don't work; the helper says so.

**Cable or Wi-Fi.** Readings come over the USB cable by default, so keep the Sticky plugged into the Mac. Turn on
**Read over Wi-Fi** on the phone page and the Sticky switches by itself: the cable whenever it's plugged into the Mac,
Wi-Fi when it isn't (on the same network). macOS may ask whether `python3` may accept incoming connections: allow it.
Office, school and guest networks that stop devices from reaching each other may not work over Wi-Fi; use the cable
there.

**Remove it** with the same command ending in `| sh -s uninstall`. To keep the helper but forget the Sticky, unpair
from the phone page.

**How it stays private**

- Pairing runs over the cable only. The helper gives the Sticky a random 256-bit key and its TLS certificate's
  fingerprint.
- Over the cable, each reading is signed with that key (HMAC-SHA256), so the Sticky shows only readings from its own
  Mac.
- Over Wi-Fi, the Sticky connects over TLS, checks the certificate, then sends the key; the helper answers nothing
  without it. Nothing is announced on the network.
- Only percentages, reset times, plan names and the Mac's name leave the Mac, never a sign-in token.

**When it can't update.** With the Mac asleep or off, the Sticky keeps the last reading and its "Updated … ago" grows.
With no reading since it started, it shows "Plug into your Mac" (cable) or "Computer not found" (Wi-Fi). The helper
logs to `~/.heysticky/helper.log`, and `python3 ~/.heysticky/heysticky_helper.py check` prints what it reads.

## microSD layout

Plain text, readable on any computer:

```
microSD
├── todo.md                    every to-do, one per line: - [ ] Call the dentist @due(2026-11-17 09:00)
├── notes/
│   └── 012.md                 one note per file: "# Title", then the body
├── fonts/
│   ├── <Name>/
│   │   └── R20.vlw … I25.vlw  user font, one file per size/style, added from the phone page (Font book)
│   └── <Family>/
│       └── <Family>_12.cpfont Reader font (CrossPoint .cpfont, sizes 12 and 14), added on the phone page (Reader)
├── ai/
│   └── note-instructions.txt  how the AI writes notes, set on the phone page (Integrations › AI)
├── books/
│   └── Frankenstein.epub      Reader books: .epub, .txt, .md
└── .reader/                   Reader data: books.tsv (titles, your place in each book) and layout caches
```

On the Sticky, **Settings › About › SD card › Files** opens the same folders.

## Development

### Build from source

Needs [arduino-cli](https://arduino.github.io/arduino-cli/). The ESP32 core 3.3.12, ArduinoJson and the image decoders
(JPEGDEC, PNGdec, AnimatedGIF) are pinned in `heysticky/sketch.yaml`. The Reader's layout engine is in
`third_party/crosspoint/`. Seeed_GFX2 is not in the Arduino index, so clone it next to the sketch:

```bash
git clone https://github.com/Seeed-Studio/Seeed_GFX2 libs/Seeed_GFX2
git -C libs/Seeed_GFX2 checkout 002798b7b0adc7b3ada8cfd4db6d8a7ca11030f3
```

```bash
tools/build.sh                              # compile
tools/build.sh -u -p /dev/cu.usbmodemXXXX   # compile and upload
```

> [!IMPORTANT]
> Always build through `tools/build.sh`. It selects the 32 MB flash with the partition table in
> `heysticky/partitions.csv` (two 8 MB OTA slots, both below 16 MB), which an update can never change later.

### Tests

Host tests for the data formats:

```bash
for t in notes todo settings wifi reader; do c++ -std=c++17 -I heysticky tools/${t}_test.cpp -o /tmp/${t}_test && /tmp/${t}_test; done
```

The AI, report, Bambu and usage tests also need ArduinoJson (installed by the build profile):

```bash
for t in ai report bambu usage; do c++ -std=c++17 -I heysticky -I "$(ls -d ~/Library/Arduino15/internal/ArduinoJson_7.4.3_*/ArduinoJson/src)" tools/${t}_test.cpp -o /tmp/${t}_test && /tmp/${t}_test; done
```

Fonts and icons are generated: `python3 tools/make_fonts.py` (JetBrains Mono TTFs in `fonts/`) and
`python3 tools/make_icons.py` (PNGs in `tools/icons/`).

### Releasing an update

1. Raise `FW_VERSION` in `heysticky/settings.h`, commit and push.
2. Run `tools/release.sh vX.Y.Z`. It writes the release files and `manifest.json` into `release/vX.Y.Z/`.
3. Create GitHub Release `vX.Y.Z` with the files from `release/vX.Y.Z/` (not `heysticky.elf`). The Sticky downloads
   the asset named `heysticky-app.bin`; the AI Usage install command downloads `install-helper.sh` and
   `heysticky_helper.py`.

## Roadmap

The full list with details is in [ROADMAP.md](ROADMAP.md).

- [Poster](ROADMAP.md#poster)
- [Reader](ROADMAP.md#reader)
- [AI update](ROADMAP.md#ai-update)
- [Home widgets](ROADMAP.md#home-widgets)
- [Bambu Lab Monitor](ROADMAP.md#bambu-lab-monitor)
- [AI Usage](ROADMAP.md#ai-usage)
- [Home Assistant](ROADMAP.md#home-assistant)
- [Notion and calendar sync](ROADMAP.md#notion-and-calendar-sync)
- [Remote access](ROADMAP.md#remote-access)
- [iPhone app over Bluetooth](ROADMAP.md#iphone-app-over-bluetooth)
- [Considering features](ROADMAP.md#considering-features)

## Credits

- [Seeed_GFX2](https://github.com/Seeed-Studio/Seeed_GFX2) display library (MIT), Seeed Studio.
- [ArduinoJson](https://arduinojson.org/) (MIT), Benoît Blanchon.
- Reader engine from [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader) (MIT), with Expat and
  miniz (MIT), uzlib (zlib), Noto Sans (SIL OFL 1.1) and hyphenation patterns; notices in
  `third_party/crosspoint/licenses/`. JPEGDEC, PNGdec and AnimatedGIF (Apache-2.0), Larry Bank.
- [JetBrains Mono](https://www.jetbrains.com/lp/mono/) font (SIL Open Font License 1.1, `fonts/OFL.txt`).
- Weather and city search: [Open-Meteo](https://open-meteo.com/) (CC BY 4.0 data).
- Pin map from Seeed's open-source sticky-2048 firmware.
- AI Usage app icon: "gauge" from [Tabler Icons](https://tabler.io/icons) (MIT).
- AI Usage limit-reading approach inspired by [vorssaint-utils](https://github.com/vorssaint/vorssaint-utils)
  and [Agent Jam](https://github.com/alxv2016/agent-jam-sticky); HeySticky's helper is an independent
  implementation and is not affiliated with either project.

HeySticky is released under the MIT license; see [LICENSE](LICENSE).
