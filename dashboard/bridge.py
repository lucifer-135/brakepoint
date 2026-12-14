"""Bridge between the dmi telemetry server on the QNX VM and a browser.

Connects to <vm>:7070, keeps the latest track message, and relays every
line to browsers as server-sent events. Serves dashboard/index.html and
forwards a small set of commands back to dmi. Standard library only.

Usage: python3 dashboard/bridge.py [--vm 192.168.122.4] [--port 8080]
Without --vm the address is looked up with tools/vm-ip.sh before every
connection attempt, so a VM reboot with a new address is picked up.
"""

import argparse
import json
import queue
import re
import socket
import subprocess
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent
VM_IP_SCRIPT = HERE.parent / "tools" / "vm-ip.sh"
FONTS = HERE / "fonts"
# A plain file name only: no slashes, dots or escapes can reach outside dashboard/fonts.
FONT_NAME = re.compile(r"[a-z0-9-]+\.woff2")
RETRY_S = 2.0
ALLOWED = {
    "reset": None,
    "restart": ("mode", {"supervised", "legacy"}),
    "fault": ("name", {"none", "tacho_stuck", "tacho_drift", "tacho_spikes", "wheel_slip",
                       "wheel_slide", "silent"}),
    "ai": ("value", {"on", "off", "clean", "relax", "nan"}),
}


class Hub:
    """Latest track message, the dmi socket, and the browsers listening."""

    def __init__(self):
        self.lock = threading.Lock()
        self.track = None
        self.sock = None
        self.listeners = []

    def add_listener(self):
        q = queue.Queue(maxsize=200)
        with self.lock:
            self.listeners.append(q)
            track = self.track
            up = self.sock is not None
        q.put(json.dumps({"type": "link", "up": up}))
        if track:
            q.put(track)
        return q

    def remove_listener(self, q):
        with self.lock:
            if q in self.listeners:
                self.listeners.remove(q)

    def broadcast(self, line):
        with self.lock:
            listeners = list(self.listeners)
        for q in listeners:
            try:
                q.put_nowait(line)
            except queue.Full:
                pass  # a slow browser misses frames rather than stalling the bridge

    def set_link(self, sock):
        with self.lock:
            self.sock = sock
        self.broadcast(json.dumps({"type": "link", "up": sock is not None}))

    def send_command(self, line):
        with self.lock:
            sock = self.sock
        if sock is None:
            return False
        try:
            sock.sendall((line + "\n").encode())
            return True
        except OSError:
            return False


def vm_address(fixed):
    if fixed:
        return fixed
    try:
        out = subprocess.run(["bash", str(VM_IP_SCRIPT)], capture_output=True, text=True,
                             timeout=10, check=True)
        return out.stdout.strip() or None
    except (OSError, subprocess.SubprocessError):
        return None


def vm_loop(hub, fixed_vm, dmi_port):
    while True:
        host = vm_address(fixed_vm)
        if host:
            try:
                with socket.create_connection((host, dmi_port), timeout=3) as sock:
                    sock.settimeout(5)
                    print(f"bridge: connected to dmi at {host}:{dmi_port}", flush=True)
                    hub.set_link(sock)
                    for raw in sock.makefile("rb"):
                        line = raw.decode("utf-8", "replace").strip()
                        if not line:
                            continue
                        msg = json.loads(line)
                        if msg.get("type") == "track":
                            with hub.lock:
                                hub.track = line
                        hub.broadcast(line)
            except (OSError, ValueError) as exc:
                print(f"bridge: dmi link lost ({exc}); retrying", flush=True)
        hub.set_link(None)
        time.sleep(RETRY_S)


def make_handler(hub):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            pass

        def do_GET(self):
            if self.path in ("/", "/index.html"):
                body = (HERE / "index.html").read_bytes()
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            elif self.path == "/events":
                self.stream_events()
            elif self.path.startswith("/fonts/"):
                self.serve_font(self.path[len("/fonts/"):])
            else:
                self.send_error(404)

        def serve_font(self, name):
            path = FONTS / name
            if not FONT_NAME.fullmatch(name) or not path.is_file():
                self.send_error(404)
                return
            body = path.read_bytes()
            self.send_response(200)
            self.send_header("Content-Type", "font/woff2")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "max-age=86400")
            self.end_headers()
            self.wfile.write(body)

        def stream_events(self):
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.send_header("Cache-Control", "no-cache")
            self.end_headers()
            q = hub.add_listener()
            try:
                while True:
                    try:
                        line = q.get(timeout=15)
                        self.wfile.write(f"data: {line}\n\n".encode())
                    except queue.Empty:
                        self.wfile.write(b": keep-alive\n\n")
                    self.wfile.flush()
            except OSError:
                pass  # browser closed the page
            finally:
                hub.remove_listener(q)

        def do_POST(self):
            if self.path != "/cmd":
                self.send_error(404)
                return
            # Browsers send Origin with every POST. Without this check, any
            # web page open in the same browser could post driver commands
            # to localhost. Clients that are not browsers send no Origin.
            port = self.server.server_address[1]
            origin = self.headers.get("Origin")
            if origin is not None and origin not in (f"http://localhost:{port}", f"http://127.0.0.1:{port}"):
                self.send_error(403, "commands are accepted only from the dashboard page")
                return
            length = int(self.headers.get("Content-Length", "0"))
            try:
                msg = json.loads(self.rfile.read(min(length, 1024)))
            except ValueError:
                self.send_error(400, "body is not JSON")
                return
            cmd = msg.get("cmd")
            if cmd not in ALLOWED:
                self.send_error(400, "unknown command")
                return
            out = {"cmd": cmd}
            rule = ALLOWED[cmd]
            if rule:
                key, values = rule
                if msg.get(key) not in values:
                    self.send_error(400, f"bad {key}")
                    return
                out[key] = msg[key]
            if not hub.send_command(json.dumps(out, separators=(",", ":"))):
                self.send_error(503, "not connected to the VM")
                return
            self.send_response(204)
            self.end_headers()

    return Handler


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--vm", help="VM address (default: look it up with tools/vm-ip.sh)")
    parser.add_argument("--dmi-port", type=int, default=7070)
    parser.add_argument("--port", type=int, default=8080)
    args = parser.parse_args()

    hub = Hub()
    threading.Thread(target=vm_loop, args=(hub, args.vm, args.dmi_port), daemon=True).start()
    server = ThreadingHTTPServer(("127.0.0.1", args.port), make_handler(hub))
    server.daemon_threads = True
    print(f"bridge: dashboard on http://localhost:{args.port}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
