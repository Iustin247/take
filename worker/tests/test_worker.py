import io
import json
import os
import socket
import sys
import threading
import time

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from take_worker.adapters import Engines  # noqa: E402
from take_worker.adapters.amt import beats_to_ticks, interleave, ticks_to_beats  # noqa: E402
from take_worker.adapters.constraints import DRUM_KIT, Constraints  # noqa: E402
from take_worker.server import serve  # noqa: E402

PLAN = {
    "bpm": 120, "beatsPerBar": 4, "keyRoot": 2, "minor": True, "numBars": 4, "seed": 3,
    "chords": [{"root": 2, "minor": True}, {"root": 10, "minor": False}, {"root": 5, "minor": False}, {"root": 0, "minor": False}],
    "parts": [{"role": "keys"}, {"role": "bass"}, {"role": "drums"}],
}


@pytest.fixture(autouse=True)
def no_network(monkeypatch):
    """The worker never uses the network: anything but 127.0.0.1 fails the test."""
    real_connect = socket.socket.connect

    def guarded(self, address):
        if isinstance(address, tuple) and address[0] not in ("127.0.0.1", "localhost"):
            raise AssertionError(f"network use: {address}")
        return real_connect(self, address)

    monkeypatch.setattr(socket.socket, "connect", guarded)
    real_getaddrinfo = socket.getaddrinfo

    def local_only(host, *args, **kwargs):
        if host not in ("127.0.0.1", "localhost", None, ""):
            raise AssertionError(f"DNS lookup: {host}")
        return real_getaddrinfo(host, *args, **kwargs)

    monkeypatch.setattr(socket, "getaddrinfo", local_only)


# ---- the limits sampling chooses within -------------------------------------------------------------

def test_grid_is_sixteenths_and_eighths_for_bass():
    keys, bass = Constraints(PLAN, "keys"), Constraints(PLAN, "bass")
    assert keys.allowed_starts(0)[:4] == [0, 0.25, 0.5, 0.75]
    assert bass.allowed_starts(0)[:3] == [0, 0.5, 1.0]
    assert keys.allowed_starts(0.3)[0] == 0.5


def test_chord_tones_on_the_beat_and_the_root_for_bass_at_a_chord_start():
    keys, bass = Constraints(PLAN, "keys"), Constraints(PLAN, "bass")
    assert {p % 12 for p in keys.allowed_pitches(4.0)} == {10, 2, 5}        # B flat major on bar 2's beat
    assert {p % 12 for p in keys.allowed_pitches(4.25)} <= {2, 4, 5, 7, 9, 10, 0}   # D minor scale between beats
    assert {p % 12 for p in bass.allowed_pitches(8.0)} == {5}               # F: the root at the chord's start
    assert all(28 <= p <= 60 for p in bass.allowed_pitches(9.0))


def test_drums_use_a_kit_and_lengths_stay_in_the_range():
    drums = Constraints(PLAN, "drums")
    assert set(drums.allowed_pitches(1.0)) <= set(DRUM_KIT)
    keys = Constraints(PLAN, "keys")
    assert max(keys.allowed_lengths(15.5)) == 0.5
    assert max(keys.allowed_lengths(0)) == 4.0


def test_the_longest_gap_and_pacing():
    keys = Constraints(PLAN, "keys")
    slots = keys.allowed_starts(0)
    assert max(slots) <= 8.0                                                # at most two bars of silence
    assert keys.allowed_starts(15.9) == []                                  # nothing past the end
    behind = keys.paced(keys.allowed_starts(6.0), 6.0, 0, 2.0)
    assert len(behind) < len(keys.allowed_starts(6.0))                     # behind: only the nearer slots


def test_wild_plans_are_clamped():
    c = Constraints({"beatsPerBar": "x", "numBars": 99999, "keyRoot": -5, "chords": ["junk"]}, "nonsense")
    assert (c.beats_per_bar, c.num_bars, c.key_root, c.role) == (4, 512, 0, "keys")


def test_anticipated_controls_come_delta_early():
    events = [(0, 10, 1), (300, 10, 2), (600, 10, 3)]
    controls = [(500, 10, 9)]
    order = interleave(events, controls, delta_ticks=200)
    assert order.index(("c", (500, 10, 9))) == 1   # just before the first event at or after 500 - 200
    assert beats_to_ticks(2.0, 120, 100) == 100
    assert ticks_to_beats(100, 120, 100) == 2.0


# ---- the server ----------------------------------------------------------------------------------------

class Client:
    def __init__(self, engines):
        self.out = io.StringIO()
        self.stdin_r, self.stdin_w = os.pipe()
        self.stdin = os.fdopen(self.stdin_r, "rb")
        self.stop = threading.Event()
        self.thread = threading.Thread(target=serve, args=(engines,), kwargs={"stdin": self.stdin, "out": self.out, "stop": self.stop}, daemon=True)
        self.thread.start()
        for _ in range(100):
            if "TAKE_WORKER_PORT" in self.out.getvalue():
                break
            time.sleep(0.02)
        line = self.out.getvalue().strip()
        assert line.startswith("TAKE_WORKER_PORT ")
        self.sock = socket.create_connection(("127.0.0.1", int(line.split()[1])))
        self.buffer = b""

    def send(self, message):
        self.sock.sendall((json.dumps(message) + "\n").encode() if not isinstance(message, bytes) else message)

    def read(self, timeout=5.0):
        self.sock.settimeout(timeout)
        while b"\n" not in self.buffer:
            self.buffer += self.sock.recv(65536)
        line, self.buffer = self.buffer.split(b"\n", 1)
        return json.loads(line)

    def until(self, kind, job=None):
        seen = []
        while True:
            m = self.read()
            seen.append(m)
            if m["type"] == kind and (job is None or m.get("id") == job):
                return m, seen

    def close(self):
        self.sock.close()
        os.close(self.stdin_w)          # the app goes away: stdin closes
        self.thread.join(timeout=3)


@pytest.fixture
def client():
    c = Client(Engines("", fake=True))
    yield c
    c.close()


def test_hello_and_ping(client):
    client.send({"type": "hello"})
    hello = client.read()
    assert hello == {"type": "hello", "version": 1, "engines": ["fake"]}
    client.send({"type": "ping"})
    assert client.read() == {"type": "pong"}


def test_generate_reports_progress_partials_and_a_result(client):
    client.send({"type": "generate", "id": "r1", "engine": "fake", "plan": PLAN})
    result, seen = client.until("result", "r1")
    kinds = [m["type"] for m in seen]
    assert kinds.count("partial") == 3 and "progress" in kinds
    assert [p["role"] for p in result["answer"]["parts"]] == ["keys", "bass", "drums"]


def test_a_request_goes_only_to_the_engine_it_names(client):
    client.send({"type": "generate", "id": "r2", "engine": "model", "plan": PLAN})
    error, seen = client.until("error", "r2")
    assert "not set up" in error["message"]
    assert all(m["type"] != "result" for m in seen)                        # no quiet fallback to "fake"


def test_cancel(client):
    plan = dict(PLAN, fake_delay=0.3)
    client.send({"type": "generate", "id": "r3", "engine": "fake", "plan": plan})
    client.until("partial", "r3")
    client.send({"type": "cancel", "id": "r3"})
    done, _ = client.until("cancelled", "r3")
    assert done["id"] == "r3"


def test_bad_lines_are_answered_not_fatal(client):
    client.send(b"{not json\n")
    assert client.read()["type"] == "error"
    client.send({"type": "ping"})
    assert client.read() == {"type": "pong"}


def test_it_exits_when_the_app_goes_away():
    c = Client(Engines("", fake=True))
    c.sock.close()
    os.close(c.stdin_w)
    c.thread.join(timeout=3)
    assert not c.thread.is_alive()


def test_the_model_engine_needs_its_setup(tmp_path):
    engines = Engines(str(tmp_path))
    assert engines.names() == []
    assert engines.get("model") is None
    assert "0.75 GB" in engines.why_not("model")
