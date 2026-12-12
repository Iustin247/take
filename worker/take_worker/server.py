"""The JSON-lines server.

Requests (one JSON object per line):
  {"type": "hello"}                                    -> {"type": "hello", "version": 1, "engines": [...]}
  {"type": "ping"}                                     -> {"type": "pong"}
  {"type": "generate", "id": "r1", "engine": "model", "plan": {...}}
        -> {"type": "progress", "id", "fraction", "what"} ...  {"type": "partial", "id", "part": {...}} ...
        -> {"type": "result", "id", "answer": {"parts": [...]}}  or  {"type": "error", "id", "message"}
           or  {"type": "cancelled", "id"}
  {"type": "cancel", "id": "r1"}

A request goes only to the engine it names: there is no fallback to another engine.
"""

import argparse
import json
import socket
import sys
import threading
import traceback

from . import PROTOCOL_VERSION
from .adapters import Engines


class Connection:
    """One client. Writes are serialised; each generate runs on its own thread."""

    def __init__(self, sock, engines):
        self.sock = sock
        self.engines = engines
        self.write_lock = threading.Lock()
        self.jobs = {}  # id -> threading.Event (set to cancel)

    def send(self, message):
        data = (json.dumps(message, separators=(",", ":")) + "\n").encode("utf-8")
        with self.write_lock:
            try:
                self.sock.sendall(data)
            except OSError:
                pass

    def handle(self, message):
        kind = message.get("type") if isinstance(message, dict) else None
        if kind == "hello":
            self.send({"type": "hello", "version": PROTOCOL_VERSION, "engines": self.engines.names()})
        elif kind == "ping":
            self.send({"type": "pong"})
        elif kind == "generate":
            self.start(message)
        elif kind == "cancel":
            event = self.jobs.get(str(message.get("id", "")))
            if event is not None:
                event.set()
        else:
            self.send({"type": "error", "id": str(message.get("id", "")) if isinstance(message, dict) else "",
                       "message": "Unknown request."})

    def start(self, message):
        job_id = str(message.get("id", ""))[:64]
        name = str(message.get("engine", ""))
        plan = message.get("plan") if isinstance(message.get("plan"), dict) else {}
        cancelled = threading.Event()
        self.jobs[job_id] = cancelled

        def run():
            try:
                engine = self.engines.get(name)
                if engine is None:
                    self.send({"type": "error", "id": job_id, "message": self.engines.why_not(name)})
                    return

                def progress(fraction, what=""):
                    self.send({"type": "progress", "id": job_id, "fraction": fraction, "what": what})

                def partial(part):
                    self.send({"type": "partial", "id": job_id, "part": part})

                answer = engine.generate(plan, progress, partial, cancelled.is_set)
                if cancelled.is_set():
                    self.send({"type": "cancelled", "id": job_id})
                else:
                    self.send({"type": "result", "id": job_id, "answer": answer})
            except Exception as e:  # report, never crash the worker
                if cancelled.is_set():
                    self.send({"type": "cancelled", "id": job_id})
                else:
                    self.send({"type": "error", "id": job_id, "message": f"{type(e).__name__}: {e}"[:300]})
                    traceback.print_exc(file=sys.stderr)
            finally:
                self.jobs.pop(job_id, None)

        threading.Thread(target=run, daemon=True).start()

    def serve(self, stop):
        buffer = b""
        self.sock.settimeout(0.2)
        while not stop.is_set():
            try:
                chunk = self.sock.recv(65536)
            except socket.timeout:
                continue
            except OSError:
                break
            if not chunk:
                break
            buffer += chunk
            while b"\n" in buffer:
                line, buffer = buffer.split(b"\n", 1)
                if not line.strip():
                    continue
                try:
                    message = json.loads(line.decode("utf-8"))
                except (ValueError, UnicodeDecodeError):
                    self.send({"type": "error", "id": "", "message": "Not JSON."})
                    continue
                self.handle(message)
        for event in list(self.jobs.values()):
            event.set()


def watch_parent(stdin, stop):
    """The app keeps our stdin open; when it goes away, stdin closes and we stop."""
    try:
        while stdin.read(1):
            pass
    except (OSError, ValueError):
        pass
    stop.set()


def serve(engines, stdin=None, out=None, host="127.0.0.1", stop=None):
    stop = stop or threading.Event()
    out = out or sys.stdout
    listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    listener.bind((host, 0))
    listener.listen(1)
    listener.settimeout(0.2)
    print(f"TAKE_WORKER_PORT {listener.getsockname()[1]}", file=out, flush=True)
    if stdin is not None:
        threading.Thread(target=watch_parent, args=(stdin, stop), daemon=True).start()
    try:
        while not stop.is_set():
            try:
                conn, _ = listener.accept()
            except socket.timeout:
                continue
            Connection(conn, engines).serve(stop)
            conn.close()
    finally:
        listener.close()


def main(argv=None):
    parser = argparse.ArgumentParser(description="TAKE worker")
    parser.add_argument("--model-dir", default="", help="where setup_model.ps1 put the music model")
    parser.add_argument("--fake", action="store_true", help="offer the fake engine (tests)")
    args = parser.parse_args(argv)
    serve(Engines(args.model_dir, fake=args.fake), stdin=sys.stdin.buffer)


if __name__ == "__main__":
    main()
