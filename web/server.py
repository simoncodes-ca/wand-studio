"""Serve the gesture dashboard and transfer USB serial telemetry to browsers."""

import argparse
from collections import deque
from datetime import datetime
from errno import EACCES, EPERM
from functools import partial
from http.client import HTTPConnection, HTTPException, HTTPSConnection
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
from queue import Empty, Full, Queue
from threading import Condition, Event, Thread
from time import monotonic
from urllib.parse import urlsplit

import serial
from serial.tools import list_ports

if __package__:
    from .gesture_coverage import coverage_report
    from .telemetry import parse_line
else:
    from gesture_coverage import coverage_report
    from telemetry import parse_line

STATIC = Path(__file__).resolve().with_name("static")
ESPRESSIF_USB_SERIAL_JTAG = (0x303A, 0x1001)


class StudioState:
    def __init__(self):
        self.changed = Condition()
        self.version = 0
        self.usb = "offline"
        self.wand = "scanning"
        self.grip = 0
        self.casting = False
        self.matcher = "baseline"
        self.points = deque(maxlen=160)
        self.samples = 0
        self.last_full_sample = None
        self.result = "waiting"
        self.spell = None
        self.history = deque(maxlen=12)
        self.event_id = 0

    def apply(self, kind, value):
        completed_spell = None
        with self.changed:
            match kind:
                case "usb":
                    if self.usb == value:
                        return
                    self.usb = value
                    self.wand = "scanning"
                    self.interrupt()
                case "status":
                    if self.wand == value:
                        return
                    self.wand = value
                    if value == "scanning":
                        self.interrupt()
                case "grip":
                    self.grip = value
                case "start":
                    self.casting = True
                    self.matcher = value
                    self.points.clear()
                    self.last_full_sample = None
                    self.samples = 0
                    self.result = "recording"
                    self.spell = None
                case "point" if self.casting:
                    self.points.append(value)
                case "sample" if self.casting:
                    # Full-resolution telemetry is decimated for the live plot only.
                    self.last_full_sample = value
                    if value[0] % 8 == 0:
                        self.points.append(value[1:])
                case "invalid" if self.casting:
                    self.interrupt()
                case "match" | "candidate" if self.casting and (
                    (kind == "match" and self.matcher == "baseline") or
                    (kind == "candidate" and self.matcher in {"path-v1", "path-v2"})
                ):
                    self.spell, score = value
                    self.result = "matched"
                    self.log_event(self.spell, "C6 matcher" if kind == "match" else "C6 experimental matcher", score)
                case "end" if self.casting:
                    if self.last_full_sample and self.last_full_sample[0] % 8:
                        self.points.append(self.last_full_sample[1:])
                    self.samples = value
                    self.casting = False
                    if self.result == "matched":
                        if self.matcher == "baseline":
                            completed_spell = self.spell
                    else:
                        self.result = "unmatched"
                        self.log_event("No match", "C6 matcher" if self.matcher == "baseline" else "C6 experimental matcher", None)
                case "native":
                    self.log_event(value, "Wand firmware", None)
                case _:
                    return
            self.version += 1
            self.changed.notify_all()
        return completed_spell

    def interrupt(self):
        self.grip = 0
        if self.casting:
            self.casting = False
            self.result = "interrupted"

    def log_event(self, spell, source, score):
        self.event_id += 1
        self.history.appendleft({
            "id": self.event_id,
            "spell": spell,
            "source": source,
            "score": score,
            "time": datetime.now().astimezone().isoformat(timespec="seconds"),
        })

    def snapshot(self, previous):
        with self.changed:
            if not self.changed.wait_for(lambda: self.version != previous, timeout=10):
                return previous, None
            return self.version, json.dumps({
                "usb": self.usb,
                "wand": self.wand,
                "grip": self.grip,
                "points": list(self.points),
                "samples": self.samples,
                "result": self.result,
                "spell": self.spell,
                "history": list(self.history),
            }, separators=(",", ":"))


class HomeAssistantWebhook:
    def __init__(self, url):
        self.url = urlsplit(url)
        if (
            self.url.scheme not in {"http", "https"}
            or not self.url.hostname
            or self.url.username is not None
            or self.url.password is not None
            or self.url.query
            or self.url.fragment
            or not self.url.path.startswith("/api/webhook/")
            or not self.url.path.removeprefix("/api/webhook/")
        ):
            raise ValueError("Expected a Home Assistant webhook URL")
        self.port = self.url.port
        self.pending = Queue(maxsize=4)

    def enqueue(self, spell):
        if not spell:
            return
        try:
            self.pending.put_nowait(spell)
        except Full:
            print(f"Home Assistant webhook busy. Cast {spell} skipped.", flush=True)

    def run(self, stop):
        while not stop.is_set():
            try:
                spell = self.pending.get(timeout=0.5)
            except Empty:
                continue
            if stop.is_set():
                break
            self.send(spell)

    def send(self, spell):
        payload = json.dumps({"spell": spell, "source": "c6"}, separators=(",", ":")).encode("utf-8")
        client = HTTPSConnection if self.url.scheme == "https" else HTTPConnection
        connection = client(self.url.hostname, self.port, timeout=3)
        try:
            connection.request(
                "POST", self.url.path, payload,
                {"Content-Type": "application/json"},
            )
            with connection.getresponse() as response:
                print(f"Home Assistant webhook ({spell}) returned HTTP {response.status}.", flush=True)
        except (OSError, HTTPException):
            # Retrying after a lost response could toggle a device twice.
            print(f"Home Assistant webhook ({spell}) delivery could not be confirmed.", flush=True)
        finally:
            connection.close()


def find_c6_ports():
    return sorted({
        port.device for port in list_ports.comports()
        if (port.vid, port.pid) == ESPRESSIF_USB_SERIAL_JTAG
    })


def read_serial(device, state, stop, webhook=None):
    last_notice = None

    def notice(message):
        nonlocal last_notice
        if message != last_notice:
            print(message, flush=True)
            last_notice = message

    while not stop.is_set():
        port = device
        try:
            if port is None:
                candidates = find_c6_ports()
                if len(candidates) != 1:
                    if candidates:
                        notice(f"Multiple Espressif USB serial devices found ({', '.join(candidates)}). "
                               "Use --device to select the C6.")
                    else:
                        notice("Waiting for an Espressif USB serial device.")
                    stop.wait(2)
                    continue
                port = candidates[0]

            board = serial.Serial(baudrate=115200, timeout=0.5, exclusive=True)
            board.port = port
            board.dtr = False
            board.rts = False
            with board:
                last_telemetry = monotonic()
                reported_port = False
                while not stop.is_set():
                    raw = board.read_until(expected=b"\n", size=512)
                    if raw.endswith(b"\n"):
                        event = parse_line(raw.decode("utf-8", errors="replace"))
                        if event:
                            if not reported_port:
                                notice(f"Receiving C6 telemetry on {port}.")
                                reported_port = True
                            last_telemetry = monotonic()
                            state.apply("usb", "online")
                            completed_spell = state.apply(*event)
                            if webhook is not None and completed_spell:
                                webhook.enqueue(completed_spell)
                    silence = monotonic() - last_telemetry
                    if silence > 5:
                        state.apply("usb", "silent")
                    if silence > 40:
                        notice(f"No telemetry on {port} for 40 seconds. Reopening USB serial.")
                        break
        except OSError as error:
            if port is None:
                notice(f"Could not list USB serial devices: {error}")
            elif error.errno in (EACCES, EPERM):
                notice(f"Permission denied for {port}. Grant the account running Studio serial-device access.")
            else:
                notice(f"USB serial connection on {port} failed: {error}")
        finally:
            state.apply("usb", "offline")
        stop.wait(2)


class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *args, state, stop, **kwargs):
        self.state = state
        self.stop = stop
        super().__init__(*args, directory=STATIC, **kwargs)

    def end_headers(self):
        if self.path != "/events":
            self.send_header("Cache-Control", "no-cache")
        super().end_headers()

    def do_GET(self):
        if self.path == "/coverage.json":
            payload = json.dumps(coverage_report()).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)
            return
        if self.path != "/events":
            super().do_GET()
            return

        self.connection.settimeout(5)
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream; charset=utf-8")
        self.send_header("Cache-Control", "no-cache")
        self.end_headers()
        version = -1
        try:
            while not self.stop.is_set():
                version, payload = self.state.snapshot(version)
                frame = f"data: {payload}\n\n" if payload else ": keepalive\n\n"
                self.wfile.write(frame.encode())
                self.wfile.flush()
        except (BrokenPipeError, ConnectionAbortedError, ConnectionResetError, TimeoutError):
            pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device", help="ESP32-C6 USB serial device (default: auto-detect)")
    parser.add_argument("--host", default="127.0.0.1", help="HTTP bind address")
    parser.add_argument("--port", type=int, default=8765, help="HTTP port")
    parser.add_argument("--ha-webhook-file", type=Path, help="File containing the Home Assistant webhook URL")
    args = parser.parse_args()
    try:
        webhook = HomeAssistantWebhook(args.ha_webhook_file.read_text(encoding="utf-8").strip()) if args.ha_webhook_file else None
    except OSError:
        parser.error("Could not read --ha-webhook-file")
    except ValueError:
        parser.error("Invalid Home Assistant webhook URL")

    state, stop = StudioState(), Event()
    handler = partial(Handler, state=state, stop=stop)
    with ThreadingHTTPServer((args.host, args.port), handler) as server:
        if webhook is not None:
            Thread(target=webhook.run, args=(stop,), daemon=True).start()
        Thread(target=read_serial, args=(args.device, state, stop, webhook), daemon=True).start()
        print(f"Wand Studio at http://{args.host}:{server.server_port}", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            stop.set()


if __name__ == "__main__":
    main()
