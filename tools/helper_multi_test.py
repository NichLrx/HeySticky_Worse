"""Check: the helper's per-Sticky keys, the move of the old single key, and offers held back after Cancel.
usage: /usr/bin/python3 -I tools/helper_multi_test.py   (from the repo root; nothing is opened or written)"""
import importlib.util, os, sys, time

spec = importlib.util.spec_from_file_location("helper", os.path.join(os.path.dirname(__file__), "..", "helper", "heysticky_helper.py"))
h = importlib.util.module_from_spec(spec)
spec.loader.exec_module(h)

A, B = "aaaaaaaaaaaa", "bbbbbbbbbbbb"

# chip ID from HELLO; older firmware sends none
assert h.hello_chip("HEYSTICKY HELLO 1.3.1 5CE612015100") == "5ce612015100"
assert h.hello_chip("HEYSTICKY HELLO 1.3.1") == ""

# the old single key is tried for any Sticky, and moves under the chip ID that accepts it
cfg = {"key": "old"}
assert h.key_for(cfg, A) == "old" and h.key_for(cfg, B) == "old"
cfg = h.remember(cfg, A, "old")
assert cfg == {"stickies": {A: "old"}}
assert h.key_for(cfg, B) is None  # a second Sticky has no key: it gets an offer

# a second Sticky, then a reset first Sticky re-pairs: one key each, the old one replaced
cfg = h.remember(cfg, B, "kb")
cfg = h.remember(cfg, A, "ka2")
assert cfg["stickies"] == {A: "ka2", B: "kb"} and sorted(h.all_keys(cfg)) == ["ka2", "kb"]

# firmware without a chip ID keeps the single key; unpair forgets just the Sticky that sent its key
cfg = h.remember(cfg, "", "legacy")
assert h.key_for(cfg, "") == "legacy"
cfg = h.forget(cfg, "kb")
assert cfg["stickies"] == {A: "ka2"} and cfg["key"] == "legacy"


class FakePort:
    """Lines the Sticky sends, in order; wait() skips the ones that don't match, as the real one does."""
    def __init__(self, *lines): self.sent, self.lines, self.drained = [], list(lines), False
    def send(self, line): self.sent.append(line)
    def drain(self): self.drained = True
    def close(self): pass
    def wait(self, prefix, secs):
        while self.lines:
            line = self.lines.pop(0)
            if line.startswith(prefix):
                return line
        return None


h.pair_line = lambda key: f"HEYSTICKY PAIR {key}"  # no scutil / ifconfig in the check
h.log = lambda msg: None

# not on AI Usage: nothing shows, asked again next round
p = FakePort("HEYSTICKY NOTOPEN")
assert h.offer(p, "/dev/x", A, {}) is False and len(p.sent) == 1

# a late answer to an earlier question is not a refusal: the question is up
p = FakePort("HEYSTICKY WANT 0 UNKNOWN", "HEYSTICKY HELLO 1.5.1 8856197e9ec4")
p.close = lambda: None
h.threading.Thread = lambda target, args, daemon: type("T", (), {"start": lambda self: None})()
assert h.offer(p, "/dev/x", A, {}) is True and p.drained and len(p.sent) == 1

# waiting for the tap: stray lines are skipped; a late "not open" means it never showed, so no 10-minute wait
saved = []
h.update_config = lambda f: saved.append(f({}))
declined = {}
h.offer_wait(FakePort("HEYSTICKY HELLO 1.5.1 x", "HEYSTICKY NOTOPEN"), "/dev/x", A, "k", declined)
assert declined == {} and saved == []
h.offer_wait(FakePort("HEYSTICKY WANT 0 UNKNOWN", "HEYSTICKY PAIRED"), "/dev/x", A, "k", declined)
assert saved == [{"stickies": {A: "k"}}] and declined == {}
h.offer_wait(FakePort("HEYSTICKY HELLO 1.5.1 x", "HEYSTICKY CANCELLED"), "/dev/x", A, "k", declined)
assert A in declined
declined = {}
h.offer_wait(FakePort("HEYSTICKY HELLO 1.5.1 x"), "/dev/x", A, "k", declined)  # no tap in 90 s
assert A in declined

# cancelled a minute ago: no offer is sent, only the question whether AI Usage was opened again (older firmware: silent)
p = FakePort()
assert h.offer(p, "/dev/x", A, {A: time.time() - 60}) is False and p.sent == ["HEYSTICKY REOPENED?"]
p = FakePort("HEYSTICKY REOPENED 0")
assert h.offer(p, "/dev/x", A, {A: time.time() - 60}) is False and p.sent == ["HEYSTICKY REOPENED?"]
# ...opened again: the wait is skipped and the offer goes out now
p = FakePort("HEYSTICKY HELLO 1.5.1 x", "HEYSTICKY REOPENED 1")
declined = {A: time.time() - 60}
assert h.offer(p, "/dev/x", A, declined) is True and declined == {} and p.sent[0] == "HEYSTICKY REOPENED?"
assert p.sent[1].startswith("HEYSTICKY PAIR ")
# ...but after OFFER_AGAIN_S it is, and a thread now waits on the port for the tap
p = FakePort()
declined = {A: time.time() - h.OFFER_AGAIN_S - 1}
assert h.offer(p, "/dev/x", A, declined) is True and len(p.sent) == 1

print("helper_multi_test: all passed")
