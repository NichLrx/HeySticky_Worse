#!/usr/bin/env python3
"""HeySticky Helper: reads this Mac's Claude Code, Codex and Gemini plan limits and serves them to paired Stickies.

    heysticky_helper.py pair     # over the USB cable: the Sticky shows "Pair with this Mac?" and you tap Pair
    heysticky_helper.py run      # the background service (launchd starts it at login)
    heysticky_helper.py check    # print what it reads now
    heysticky_helper.py unpair   # forget every Sticky

Links: the USB cable by default. While running, the helper asks each Sticky on the cable every few seconds whether
it wants a reading, and sends it signed with that Sticky's pairing key (HMAC-SHA256; the key never crosses again).
Keys are kept per Sticky, by its chip ID. A Sticky that doesn't know this Mac gets a pairing offer by itself once
AI Usage is open on it, so `pair` is only needed by hand without the service. With Wi-Fi Mode on (the phone page),
the Sticky reads over Wi-Fi when it isn't plugged into a paired Mac.

Security (ROADMAP "AI Usage"): the key and this helper's certificate fingerprint go to the Sticky over the cable only.
On Wi-Fi the Sticky connects over TLS, accepts only that certificate, and sends the key; anything without the key
gets nothing. Nothing is announced on the network. Only percentages, reset times and plan names leave the Mac:
never a sign-in token. Standard library only (macOS ships Python 3.9).

How the limits are read (the same calls as vorssaint-utils and Agent Jam, written fresh here):
  Claude: Claude Code's control request `get_usage`; if that has no plan, `claude -p /usage` and the figures it
          saves in ~/.claude.json (cachedUsageUtilization).
  Codex:  `codex app-server`, `account/rateLimits/read`.
  Gemini: `agy -p /usage --output-format json` (Antigravity CLI: Gemini Models + Claude & GPT models).
"""
from __future__ import annotations

import base64, fcntl, glob, hashlib, hmac, http.server, json, os, re, secrets, select, shutil, socket, ssl, struct
import subprocess, sys, termios, threading, time

HOME = os.path.expanduser("~")
DIR = os.path.join(HOME, ".heysticky")
CONFIG, CERT, KEY = (os.path.join(DIR, n) for n in ("config.json", "cert.pem", "key.pem"))
PORT = 8767
FRESH_S = 55          # a reading this old is read again when the Sticky asks
CLI_TIMEOUT_S = 25
USAGE_CMD_EVERY_S = 300  # `claude -p /usage` (the fallback) at most this often
CH343 = (6790, 21971)    # 1A86:55D3, the Sticky's USB-serial chip
USB_POLL_S = 2           # calibration knob: how often the cable link asks the Sticky whether it wants a reading
OFFER_AGAIN_S = 600      # calibration knob: after Cancel (or no tap), how long before that Sticky is offered pairing again (opening AI Usage again skips it)
BIN_DIRS = [os.path.join(HOME, ".local/bin"), os.path.join(HOME, ".claude/local"), "/opt/homebrew/bin", "/usr/local/bin",
            os.path.join(HOME, ".npm-global/bin"), os.path.join(HOME, ".bun/bin"), os.path.join(HOME, ".volta/bin")]


def log(msg: str) -> None:
    print(time.strftime("%Y-%m-%d %H:%M:%S"), msg, flush=True)


def find_exe(name: str) -> str | None:
    return shutil.which(name) or next((p for d in BIN_DIRS if os.access(p := os.path.join(d, name), os.X_OK)), None)


def cli_env() -> dict:
    """The person's environment minus another agent's routing and tokens, so the CLI uses its own sign-in."""
    keep = {"DISABLE_TELEMETRY", "DISABLE_ERROR_REPORTING", "CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC"}
    env = {k: v for k, v in os.environ.items() if k in keep or not k.startswith(("CLAUDE", "ANTHROPIC"))}
    env["DISABLE_AUTOUPDATER"] = "1"
    env["PATH"] = ":".join(BIN_DIRS + [env.get("PATH", "/usr/bin:/bin")])
    return env


def converse(cmd: list[str], messages: list[dict], done) -> dict | None:
    """Writes JSON lines to a CLI and returns the first reply line done() accepts, or None."""
    try:
        p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                             env=cli_env(), text=True)
    except OSError:
        return None
    try:
        for m in messages:
            p.stdin.write(json.dumps(m) + "\n")
        p.stdin.flush()
        end = time.time() + CLI_TIMEOUT_S
        while time.time() < end:
            if not select.select([p.stdout], [], [], 1)[0]:
                continue
            line = p.stdout.readline()
            if not line:
                break
            try:
                reply = json.loads(line)
            except ValueError:
                continue
            if done(reply):
                return reply
    finally:
        p.kill()
        p.wait()
    return None


def epoch(stamp) -> int:
    if isinstance(stamp, (int, float)):
        return int(stamp)
    try:
        from datetime import datetime
        return int(datetime.fromisoformat(str(stamp).replace("Z", "+00:00")).timestamp())
    except ValueError:
        return 0


def claude_windows(limits: dict) -> list[list[int]]:
    """five_hour / seven_day as [minutes, percent used, reset epoch (0 = not started)]."""
    out = []
    for key, mins in (("five_hour", 300), ("seven_day", 10080)):
        w = limits.get(key) if isinstance(limits, dict) else None
        if isinstance(w, dict) and isinstance(w.get("utilization"), (int, float)):
            out.append([mins, round(min(100, max(0, w["utilization"]))), epoch(w.get("resets_at")) if w.get("resets_at") else 0])
    return out


def claude_account() -> dict:
    """Only the plan and the cached figures from ~/.claude.json; the rest of the file (tokens included) is ignored."""
    try:
        with open(os.path.join(HOME, ".claude.json")) as f:
            state = json.load(f)
    except (OSError, ValueError):
        return {}
    org = (state.get("oauthAccount") or {}).get("organizationType") or ""
    cached = state.get("cachedUsageUtilization") or {}
    return {"plan": org.replace("claude_", "").title() if org.startswith("claude_") else "",
            "fetched": (cached.get("fetchedAtMs") or 0) / 1000, "limits": cached.get("utilization") or {}}


_last_usage_cmd = 0.0


def read_claude() -> dict:
    global _last_usage_cmd
    exe = find_exe("claude")
    if not exe:
        return {"state": "missing"}
    reply = converse([exe, "--print", "--input-format", "stream-json", "--output-format", "stream-json", "--verbose",
                      "--no-session-persistence", "--tools", "", "--strict-mcp-config", "--mcp-config", '{"mcpServers":{}}',
                      "--setting-sources", "", "--settings", '{"disableAllHooks":true}'],
                     [{"type": "control_request", "request_id": "init", "request": {"subtype": "initialize"}},
                      {"type": "control_request", "request_id": "usage", "request": {"subtype": "get_usage", "skip_behaviors": True}}],
                     lambda r: r.get("type") == "control_response" and (r.get("response") or {}).get("request_id") == "usage")
    res = ((reply or {}).get("response") or {}).get("response") or {}
    acct = claude_account()
    plan = (res.get("subscription_type") or acct.get("plan") or "").title()
    if res.get("rate_limits_available") and (w := claude_windows(res.get("rate_limits") or {})):
        return {"state": "ok", "plan": plan, "w": w}
    # Fallback (Agent Jam): `claude -p /usage` saves the figures in ~/.claude.json.
    if time.time() - _last_usage_cmd > USAGE_CMD_EVERY_S:
        _last_usage_cmd = time.time()
        try:
            subprocess.run([exe, "-p", "/usage", "--settings", '{"disableAllHooks":true}', "--no-session-persistence"],
                           stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                           env=cli_env(), timeout=60)
        except (OSError, subprocess.TimeoutExpired):
            pass
        acct = claude_account()
    if time.time() - acct.get("fetched", 0) < 600 and (w := claude_windows(acct.get("limits"))):
        return {"state": "ok", "plan": plan, "w": w}
    return {"state": "signin", "plan": plan}


def read_codex() -> dict:
    exe = find_exe("codex")
    if not exe:
        return {"state": "missing"}
    reply = converse([exe, "-c", "features.plugins=false", "app-server"],
                     [{"id": 1, "method": "initialize", "params": {"clientInfo": {"name": "heysticky", "version": "1"}}},
                      {"method": "initialized"}, {"id": 2, "method": "account/rateLimits/read", "params": {}}],
                     lambda r: r.get("id") == 2)
    if not reply:
        return {"state": "error"}
    if "error" in reply:
        text = json.dumps(reply["error"]).lower()
        return {"state": "signin" if any(k in text for k in ("auth", "login", "sign")) else "error"}
    rl = (reply.get("result") or {}).get("rateLimits") or {}
    w = [[int(x.get("windowDurationMins") or 0), round(min(100, max(0, x.get("usedPercent") or 0))), int(x.get("resetsAt") or 0)]
         for x in (rl.get("primary"), rl.get("secondary")) if isinstance(x, dict)]
    return {"state": "ok" if w else "signin", "plan": str(rl.get("planType") or "").title(), "w": w}


def agy_windows(buckets: list[dict]) -> list[list[int]]:
    """Map Antigravity /usage buckets (5h, weekly) to [[mins, pct_used, reset_epoch]], shortest window first."""
    out = []
    for b in buckets:
        rem = b.get("remaining_fraction")
        if not isinstance(rem, (int, float)):
            continue
        win = str(b.get("window") or "").lower()
        mins = 300 if win == "5h" else 10080 if win == "weekly" else 1440
        pct = round(min(100, max(0, (1.0 - float(rem)) * 100)))
        rst = epoch(b.get("reset_time")) if b.get("reset_time") else 0
        out.append([mins, pct, rst if rst > 0 else 0])
    out.sort(key=lambda x: x[0])
    return out[:2]


def read_gemini() -> dict:
    exe = find_exe("agy")
    if not exe:
        return {"state": "missing"}
    try:
        proc = subprocess.run([exe, "-p", "/usage", "--output-format", "json"],
                              stdin=subprocess.DEVNULL, capture_output=True, text=True,
                              env=cli_env(), timeout=CLI_TIMEOUT_S)
    except (OSError, subprocess.TimeoutExpired):
        return {"state": "error"}
    data = None
    for chunk in (proc.stdout.strip(), *reversed(proc.stdout.splitlines())):
        if not chunk.strip():
            continue
        try:
            data = json.loads(chunk)
            break
        except ValueError:
            continue
    if proc.returncode != 0 or not isinstance(data, dict) or data.get("status") != "SUCCESS":
        text = (proc.stdout + proc.stderr).lower()
        return {"state": "signin" if any(k in text for k in ("auth", "login", "sign")) else "error"}
    cmd_data = (data.get("command") or {}).get("data") or {}
    groups = cmd_data.get("groups") or []
    w, w2 = [], []
    for g in groups:
        name = str(g.get("name") or "").lower()
        wins = agy_windows(g.get("buckets") or [])
        if "gemini" in name and not w:
            w = wins
        elif ("claude" in name or "gpt" in name) and not w2:
            w2 = wins
    # ponytail: agy /usage doesn't expose tier yet; falls back to "Pro" (or config.json gemini_plan)
    plan = str(cmd_data.get("plan") or cmd_data.get("tier") or load_config().get("gemini_plan") or "Pro").title()
    return {"state": "ok" if (w or w2) else "signin", "plan": plan, "w": w, "w2": w2}


def mac_name() -> str:
    try:
        return subprocess.run(["scutil", "--get", "ComputerName"], capture_output=True, text=True).stdout.strip() or "Mac"
    except OSError:
        return "Mac"


def read_all() -> dict:
    out = {}
    threads = [threading.Thread(target=lambda k=k, f=f: out.__setitem__(k, f()))
               for k, f in (("claude", read_claude), ("codex", read_codex), ("gemini", read_gemini))]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    return {"v": 1, "at": int(time.time()), "mac": mac_name(), **out}


# ---------- config, certificate ----------
def load_config() -> dict:
    try:
        with open(CONFIG) as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def save_config(cfg: dict) -> None:
    os.makedirs(DIR, mode=0o700, exist_ok=True)
    fd = os.open(CONFIG, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as f:
        json.dump(cfg, f)


# Keys: {"stickies": {chip ID: key}}. "key" is the single key of helpers before Step 3 (and of Sticky firmware that
# sends no chip ID); the first Sticky that accepts it over the cable gets it under its chip ID.
CONFIG_LOCK = threading.Lock()


def update_config(change) -> None:
    with CONFIG_LOCK:
        save_config(change(load_config()))


def all_keys(cfg: dict) -> list[str]:
    return [k for k in [*cfg.get("stickies", {}).values(), cfg.get("key")] if k]


def key_for(cfg: dict, chip: str) -> str | None:
    return cfg.get("stickies", {}).get(chip) or cfg.get("key")


def remember(cfg: dict, chip: str, key: str) -> dict:
    if chip:
        cfg.setdefault("stickies", {})[chip] = key
        if cfg.get("key") == key:
            cfg.pop("key")
    else:
        cfg["key"] = key
    return cfg


def forget(cfg: dict, key: str) -> dict:
    cfg["stickies"] = {c: k for c, k in cfg.get("stickies", {}).items() if k != key}
    if cfg.get("key") == key:
        cfg.pop("key")
    return cfg


def ensure_cert() -> str:
    """A self-signed P-256 certificate for this helper; returns its SHA-256 fingerprint (hex)."""
    if not (os.path.exists(CERT) and os.path.exists(KEY)):
        os.makedirs(DIR, mode=0o700, exist_ok=True)
        openssl = "/usr/bin/openssl" if os.access("/usr/bin/openssl", os.X_OK) else (shutil.which("openssl") or "openssl")
        # The curve by name: macOS's LibreSSL writes it out in full with -pkeyopt, and then no handshake works.
        quiet = {"check": True, "stdout": subprocess.DEVNULL, "stderr": subprocess.DEVNULL}
        old = os.umask(0o077)
        try:
            subprocess.run([openssl, "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", KEY], **quiet)
        finally:
            os.umask(old)
        subprocess.run([openssl, "req", "-new", "-x509", "-key", KEY, "-days", "3650", "-subj", "/CN=heysticky-helper",
                        "-out", CERT], **quiet)
    with open(CERT) as f:
        return hashlib.sha256(ssl.PEM_cert_to_DER_cert(f.read())).hexdigest()


# ---------- the server ----------
class Cache:
    def __init__(self):
        self.data, self.at, self.lock, self.busy = None, 0.0, threading.Lock(), False

    def refresh(self) -> None:
        try:
            data = read_all()
            with self.lock:
                self.data, self.at = data, time.time()
        finally:
            self.busy = False

    def get(self) -> dict | None:
        """The latest reading; when stale, waits briefly (~8 s) for the refresh so reopens show fresh numbers."""
        with self.lock:
            stale, busy, prev_at = time.time() - self.at > FRESH_S, self.busy, self.at
            if stale and not busy:
                self.busy = True
                threading.Thread(target=self.refresh, daemon=True).start()
        if self.data is None:
            end = time.time() + CLI_TIMEOUT_S + 5
            while self.data is None and time.time() < end:
                time.sleep(0.2)
        elif stale:
            end = time.time() + 8
            while self.at == prev_at and self.busy and time.time() < end:
                time.sleep(0.2)
        return self.data


class Handler(http.server.BaseHTTPRequestHandler):
    cache = Cache()

    def given(self) -> str:
        """The key the Sticky sent, if it is one of ours; else ""."""
        given = self.headers.get("Authorization", "").removeprefix("Bearer ").strip()
        ok = [k for k in all_keys(load_config()) if hmac.compare_digest(given.encode(), k.encode())]
        return given if ok else ""

    def reply(self, code: int, body: bytes = b"") -> None:
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path != "/usage" or not self.given():
            return self.reply(404)
        data = self.cache.get()
        self.reply(200 if data else 503, json.dumps(data or {}).encode())

    def do_POST(self):
        if self.path != "/unpair" or not (key := self.given()):
            return self.reply(404)
        update_config(lambda cfg: forget(cfg, key))
        log("unpaired by a Sticky")
        self.reply(200)

    def log_message(self, fmt, *args):  # one line per request, no headers
        log(f"{self.client_address[0]} {fmt % args}")


def serve() -> None:
    ensure_cert()
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain(CERT, KEY)
    ctx.set_ecdh_curve("prime256v1")  # macOS's LibreSSL 2.8 picks no curve by itself, and the handshake fails
    class Server(http.server.ThreadingHTTPServer):
        daemon_threads = True

        # The TLS handshake runs here, in each connection's own thread, with a timeout. Wrapping the listening socket
        # instead ran it inside accept(): one client that stalled mid-handshake (a Sticky that rebooted or switched
        # Wi-Fi mode) blocked the helper for everyone, and the Sticky showed "Computer not found" for minutes.
        def finish_request(self, request, client_address):
            request.settimeout(15)
            with ctx.wrap_socket(request, server_side=True) as conn:
                self.RequestHandlerClass(conn, client_address, self)

        def handle_error(self, request, client_address):  # a failed handshake: one line, not a traceback
            log(f"{client_address[0]} connection failed: {sys.exc_info()[1]!r}")

    threading.Thread(target=Handler.cache.get, daemon=True).start()  # pre-warm so first open is instant
    threading.Thread(target=usb_loop, args=(Handler.cache,), daemon=True).start()
    srv = Server(("0.0.0.0", PORT), Handler)
    log(f"serving on port {PORT}" + ("" if all_keys(load_config()) else " (not paired: open AI Usage on the Sticky, plugged in)"))
    srv.serve_forever()


# ---------- pairing over the USB cable ----------
def sticky_ports() -> list[str]:
    """Serial ports of USB devices with the Sticky's chip ID, from ioreg (no port is opened here)."""
    out = subprocess.run(["ioreg", "-r", "-c", "IOUSBHostDevice", "-l", "-w0"], capture_output=True, text=True).stdout
    ports, vid, pid = [], None, None
    for line in out.splitlines():
        if m := re.search(r'"idVendor" = (\d+)', line):
            vid = int(m.group(1))
        elif m := re.search(r'"idProduct" = (\d+)', line):
            pid = int(m.group(1))
        elif (m := re.search(r'"IOCalloutDevice" = "([^"]+)"', line)) and (vid, pid) == CH343 and m.group(1) not in ports:
            ports.append(m.group(1))
    return ports


class Port:
    """The Sticky's serial port at 115200, standard library only. Opening it does not restart the Sticky.
    Locked like esptool locks it, so a flash, `pair` and the cable link never talk over each other."""

    def __init__(self, path: str):
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        try:
            fcntl.flock(self.fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
            a = termios.tcgetattr(self.fd)
            a[0] = a[1] = a[3] = 0
            a[2] = (a[2] & ~(termios.CSIZE | termios.PARENB | termios.CSTOPB | termios.HUPCL)) | termios.CS8 | termios.CREAD | termios.CLOCAL
            a[4] = a[5] = termios.B115200
            termios.tcsetattr(self.fd, termios.TCSANOW, a)
        except (OSError, termios.error):
            os.close(self.fd)  # never keep the lock on a port we couldn't set up
            raise
        self.buf = b""

    def send(self, line: str) -> None:
        """All of it, then wait until it has left: closing a non-blocking port right after a write can drop the rest
        (a reading arrived cut short and failed its signature check)."""
        data = (line + "\n").encode()
        while data:
            select.select([], [self.fd], [], 1)
            try:
                data = data[os.write(self.fd, data):]
            except BlockingIOError:
                pass
        termios.tcdrain(self.fd)

    def drain(self) -> None:
        """Drop what is waiting. The Sticky can't read the cable while its screen redraws (a few seconds), so an answer
        to an earlier question can arrive late: it must not be read as the answer to the next one."""
        while select.select([self.fd], [], [], 0.05)[0]:
            try:
                if not os.read(self.fd, 4096):
                    break
            except BlockingIOError:
                break
        self.buf = b""

    def wait(self, prefix: str | tuple[str, ...], secs: float) -> str | None:
        """The first line starting with prefix (or one of them) within secs; every other line is skipped."""
        end = time.time() + secs
        while time.time() < end:
            if select.select([self.fd], [], [], 0.2)[0]:
                try:
                    self.buf += os.read(self.fd, 4096)
                except BlockingIOError:
                    pass
            while b"\n" in self.buf:
                line, self.buf = self.buf.split(b"\n", 1)
                text = line.decode("utf-8", "replace").strip()
                if text.startswith(prefix):
                    return text
        return None

    def close(self) -> None:
        os.close(self.fd)


def lan_ip() -> str:
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("192.0.2.1", 9))  # no packet is sent: this only picks the interface
        return s.getsockname()[0]
    except OSError:
        return ""
    finally:
        s.close()


def wifi_hw(ip: str) -> str:
    """The hardware address of the interface that holds ip (on macOS, the private Wi-Fi address when that is on).
    The Sticky pins it in Wi-Fi mode, for networks that drop the Mac's ARP replies."""
    if not ip:
        return ""
    out = subprocess.run(["ifconfig"], capture_output=True, text=True).stdout
    for block in re.split(r"\n(?=\S)", out):
        if re.search(rf"\binet {re.escape(ip)}\b", block) and (m := re.search(r"\bether ((?:[0-9a-f]{1,2}:){5}[0-9a-f]{1,2})\b", block)):
            return ":".join(b.zfill(2) for b in m.group(1).split(":"))
    return ""


def sign(key: str, text: str) -> str:
    return hmac.new(key.encode(), text.encode(), hashlib.sha256).hexdigest()


def hello_chip(line: str) -> str:
    """The chip ID in "HEYSTICKY HELLO <version> <chip id>"; "" from firmware that sends none."""
    parts = line.split()
    return parts[3].lower() if len(parts) > 3 and re.fullmatch(r"[0-9a-fA-F]{12}", parts[3]) else ""


def pair_line(key: str) -> str:
    ip = lan_ip()
    host = subprocess.run(["scutil", "--get", "LocalHostName"], capture_output=True, text=True).stdout.strip()
    name = base64.b64encode(mac_name().encode()).decode()
    return f"HEYSTICKY PAIR {key} {ensure_cert()} {PORT} {host}.local {ip or '-'} {name} {wifi_hw(ip) or '-'}"


def offer(p: Port, path: str, chip: str, declined: dict) -> bool:
    """Offer pairing to a Sticky on the cable that doesn't know this Mac. True: "Pair with this Mac?" is up on it and
    a thread now owns the port until it is answered (the cable loop skips a port it can't lock)."""
    who = chip or path
    if time.time() - declined.get(who, 0) < OFFER_AGAIN_S:
        # Still waiting after Cancel / no tap, unless AI Usage was opened again on the Sticky since (older firmware: no
        # answer, the wait stands).
        p.drain()
        p.send("HEYSTICKY REOPENED?")
        if p.wait("HEYSTICKY REOPENED", 1) != "HEYSTICKY REOPENED 1":
            return False
        declined.pop(who, None)
        log(f"usb {os.path.basename(path)}: AI Usage opened again on the Sticky; asking now")
    key = secrets.token_hex(32)
    p.drain()
    p.send(pair_line(key))
    answer = p.wait(("HEYSTICKY NOTOPEN", "HEYSTICKY BAD"), 2) or ""  # nothing back: the question is up
    if answer == "HEYSTICKY NOTOPEN":  # not on AI Usage: nothing shows, ask again on the next round
        return False
    if answer:
        log(f"usb {os.path.basename(path)}: pairing offer refused ({answer})")
        return False
    log(f"usb {os.path.basename(path)}: Pair with this Mac? is on the Sticky")
    threading.Thread(target=offer_wait, args=(p, path, chip, key, declined), daemon=True).start()
    return True


def offer_wait(p: Port, path: str, chip: str, key: str, declined: dict) -> None:
    try:
        answer = p.wait(("HEYSTICKY PAIRED", "HEYSTICKY CANCELLED", "HEYSTICKY NOTOPEN"), 90) or ""
    except (OSError, termios.error):
        answer = ""
    finally:
        p.close()
    if answer == "HEYSTICKY PAIRED":
        update_config(lambda cfg: remember(cfg, chip, key))
        log(f"usb {os.path.basename(path)}: paired")
    elif answer == "HEYSTICKY NOTOPEN":  # it answered late: the question never showed, so ask again next round
        log(f"usb {os.path.basename(path)}: the Sticky was busy and isn't asking yet; asking again")
    else:
        declined[chip or path] = time.time()
        log(f"usb {os.path.basename(path)}: " + ("cancelled" if answer == "HEYSTICKY CANCELLED" else "no answer")
            + f" on the Sticky; offered again in {OFFER_AGAIN_S // 60} min")


def usb_loop(cache: Cache) -> None:
    """The cable link: every few seconds ask each Sticky on USB whether it wants a reading; send it signed with that
    Sticky's key. A Sticky that doesn't know this Mac is offered pairing (it shows only while AI Usage is open)."""
    chips: dict[str, str] = {}       # port -> chip ID, from firmware that sends one
    unknown: set[str] = set()        # ports already logged as not knowing this Mac, until they answer again
    declined: dict[str, float] = {}  # chip ID (or port) -> when its last offer was cancelled or went unanswered
    while True:
        time.sleep(USB_POLL_S)
        ports = sticky_ports()
        if not ports:
            continue
        ip = lan_ip()
        addr = f"{ip or '-'} {wifi_hw(ip) or '-'}"
        for path in ports:
            try:
                p = Port(path)
            except (OSError, termios.error):
                continue  # busy (a flash, `pair`, an offer waiting for a tap, a serial monitor) or just unplugged
            held = False
            try:
                if path not in chips:
                    p.send("HEYSTICKY?")
                    if not (hello := p.wait("HEYSTICKY HELLO", 2)):
                        continue  # asleep, or busy drawing: next round
                    if chip := hello_chip(hello):
                        chips[path] = chip  # firmware without one asks every round, so a flash that adds it is seen
                chip = chips.get(path, "")
                cfg = load_config()
                key, want = key_for(cfg, chip), None
                if key:
                    p.send(f"HEYSTICKY WANT? {addr} {sign(key, addr)}")
                    if not (want := p.wait("HEYSTICKY WANT", 2)):
                        continue
                if not key or want == "HEYSTICKY WANT 0 UNKNOWN":  # it doesn't know this Mac (or it was reset)
                    if path not in unknown:
                        unknown.add(path)
                        log(f"usb {os.path.basename(path)}: this Sticky isn't paired with this Mac. "
                            "Open AI Usage on it to pair.")
                    held = offer(p, path, chip, declined)
                    continue
                unknown.discard(path)
                if chip and chip not in cfg.get("stickies", {}):  # it took the single key of older helpers: its own
                    update_config(lambda c: remember(c, chip, key))
                    log(f"usb {os.path.basename(path)}: key kept for Sticky {chip}")
                if want == "HEYSTICKY WANT 1" and (data := cache.get()):
                    body = json.dumps(data, separators=(",", ":"))  # ASCII, one line
                    p.send(f"HEYSTICKY USAGE {sign(key, body)} {body}")
                    # Hold the port until the Sticky has it: the driver drops what hasn't left when the port closes.
                    ack = p.wait("HEYSTICKY GOT", 3) or p.wait("HEYSTICKY BAD", 0) or "no answer"
                    log(f"usb {os.path.basename(path)} reading sent: {ack.removeprefix('HEYSTICKY ').lower()}")
            except (OSError, termios.error):
                pass  # unplugged mid-way
            finally:
                if not held:
                    p.close()


def pair() -> int:
    key = secrets.token_hex(32)
    print("Looking for the Sticky on USB…", flush=True)
    end, said = time.time() + 180, set()
    while time.time() < end:
        ports = sticky_ports()
        if not ports:
            if "cable" not in said:
                said.add("cable")
                print("No Sticky found over USB. Plug it into this Mac. If it is plugged in, the cable is probably "
                      "charge-only: try another USB-C cable.", flush=True)
            time.sleep(2)
            continue
        for path in ports:
            try:
                p = Port(path)
            except (OSError, termios.error) as e:
                print(f"Can't open {path}: {e.args[-1]}. Close any serial monitor using it.", flush=True)
                time.sleep(2)
                continue
            try:
                p.send("HEYSTICKY?")
                if not (hello := p.wait("HEYSTICKY HELLO", 2)):
                    if "open" not in said:
                        said.add("open")
                        print("Found it. On the Sticky, open Apps › AI Usage (it has to be awake).", flush=True)
                    continue
                p.send(pair_line(key))
                answer = p.wait("HEYSTICKY ", 2) or ""
                if answer == "HEYSTICKY NOTOPEN":  # not on AI Usage yet: keep asking until it is
                    if "open" not in said:
                        said.add("open")
                        print("Found it. On the Sticky, open Apps › AI Usage.", flush=True)
                    continue
                if not answer:  # 10e is up: the Sticky answers when Pair or Cancel is tapped
                    print("Tap Pair on the Sticky.", flush=True)
                    answer = p.wait("HEYSTICKY ", 90) or ""
                if answer == "HEYSTICKY PAIRED":
                    update_config(lambda cfg: remember(cfg, hello_chip(hello), key))
                    print("Paired. The Sticky now shows your limits.", flush=True)
                    return 0
                print("Cancelled on the Sticky." if answer == "HEYSTICKY CANCELLED" else "No answer from the Sticky.", flush=True)
                return 1
            finally:
                p.close()
        time.sleep(2)
    print("Gave up after 3 minutes.", flush=True)
    return 1


def main(argv: list[str]) -> int:
    cmd = argv[1] if len(argv) > 1 else ""
    if cmd == "run":
        serve()
    elif cmd == "pair":
        return pair()
    elif cmd == "check":
        print(json.dumps(read_all(), indent=1))
    elif cmd == "unpair":
        update_config(lambda cfg: {k: v for k, v in cfg.items() if k not in ("key", "stickies")})
        print("Unpaired from every Sticky.")
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
