#!/usr/bin/env python3
"""Make data/bambu_errors_en.txt, the full English Bambu Lab error list the Sticky downloads to its card.

One line per code, sorted: CODE<TAB>message. CODE is the print_error (8 hex digits) or the HMS code (16 hex
digits), no underscores. The Sticky finds a code by binary search, so the sort order matters.
Source: ha-bambulab's copy of Bambu's list (pybambu/hms_error_text/hms_en.json.gz). Where a code has
messages for several printer models, the generic one is kept (else the first).
  /usr/bin/python3 -I tools/bambu_errors.py
"""
import gzip, json, pathlib, re, urllib.request

SRC = ("https://raw.githubusercontent.com/greghesp/ha-bambulab/main/"
       "custom_components/bambu_lab/pybambu/hms_error_text/hms_en.json.gz")
OUT = pathlib.Path(__file__).resolve().parent.parent / "data" / "bambu_errors_en.txt"
# The Sticky's fonts are Latin + Vietnamese: swap typographic marks for plain ones.
ASCII = str.maketrans({"‘": "'", "’": "'", "“": '"', "”": '"', "–": "-", "—": "-",
                       "…": "...", " ": " ", "‑": "-", "→": "->", "，": ", ",
                       "。": ". "})

data = json.loads(gzip.decompress(urllib.request.urlopen(SRC, timeout=30).read()))
lines = []
for kind in ("device_error", "device_hms"):
    for code, msgs in data[kind].items():
        text = next((m for m, models in msgs.items() if not models), next(iter(msgs)))
        text = re.sub(r"\s+", " ", text.translate(ASCII)).strip()
        if text:
            lines.append(f"{code.upper()}\t{text}")
lines.sort()
OUT.parent.mkdir(exist_ok=True)
OUT.write_text("\n".join(lines) + "\n", encoding="utf-8")
print(f"{OUT.name}: {len(lines)} codes, {OUT.stat().st_size // 1024} KB")
