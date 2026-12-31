#!/usr/bin/env python3
"""Lightweight zero-dependency log & snapshot collector for Chromilla (Mac OS 9).

QEMU user-mode networking (SLIRP) exposes the host PC to Mac OS 9 at 10.0.2.2.
Run on your host PC:
    python tools/log_server.py --port 8088

For real Mac OS 9 on LAN, create a file named `log_host.txt` next to Chromilla
containing `<your-pc-ip>:8088` (e.g. `192.168.1.42:8088`).

Endpoints:
    GET  /ping          -> "ok\\n"
    POST /log           -> appends log lines to chromilla_remote.log & prints live
    POST /snapshot      -> saves raw ARGB32 (or RGB24) framebuffer as chromilla_latest.png
    GET  /              -> live HTML dashboard with latest snapshot + log tail
    GET  /log           -> raw chromilla_remote.log
    GET  /snapshot.png  -> latest uploaded PNG snapshot
"""
import argparse
import datetime
import html
import os
import struct
import sys
import threading
import zlib
from http.server import BaseHTTPRequestHandler, HTTPServer
from socketserver import ThreadingMixIn


def write_png_from_argb32(raw_bytes, width, height, stride):
    """Convert big-endian 0xAARRGGBB scanlines to PNG bytes using stdlib only."""
    def chunk(ctype, data):
        body = ctype + data
        crc = zlib.crc32(body) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + body + struct.pack(">I", crc)

    raw_rows = bytearray()
    row_len = width * 3
    for y in range(height):
        raw_rows.append(0)  # filter type 0 (None)
        base = y * stride
        row = raw_bytes[base:base + width * 4]
        if len(row) < width * 4:
            raw_rows.extend(b"\x00" * row_len)
            continue
        # Extract R, G, B from BE ARGB32 bytes [A, R, G, B]
        out = bytearray(row_len)
        out[0::3] = row[1::4]
        out[1::3] = row[2::4]
        out[2::3] = row[3::4]
        raw_rows.extend(out)

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    idat = zlib.compress(bytes(raw_rows), 6)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", idat)
        + chunk(b"IEND", b"")
    )


class CollectorState:
    def __init__(self, out_dir, keep_all):
        self.out_dir = out_dir
        self.keep_all = keep_all
        self.lock = threading.Lock()
        self.log_path = os.path.join(out_dir, "chromilla_remote.log")
        self.snap_path = os.path.join(out_dir, "chromilla_latest.png")
        self.snap_count = 0
        self.last_page = ""
        os.makedirs(out_dir, exist_ok=True)


class ThreadingHTTPServer(ThreadingMixIn, HTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def make_handler(state):
    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt, *args):
            pass  # keep console clean for Chromilla log lines

        def _send(self, code, body, ctype="text/plain; charset=utf-8"):
            if isinstance(body, str):
                body = body.encode("utf-8", "replace")
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Connection", "close")
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def _read_body(self):
            try:
                cl = int(self.headers.get("Content-Length", "0"))
            except ValueError:
                cl = 0
            if cl <= 0:
                return b""
            chunks = []
            rem = cl
            while rem > 0:
                buf = self.rfile.read(min(rem, 65536))
                if not buf:
                    break
                chunks.append(buf)
                rem -= len(buf)
            return b"".join(chunks)

        def do_GET(self):
            path = self.path.split("?", 1)[0]
            if path == "/ping":
                self._send(200, "ok\n")
                return
            if path == "/log":
                with state.lock:
                    if os.path.exists(state.log_path):
                        with open(state.log_path, "rb") as f:
                            data = f.read()
                    else:
                        data = b"(no logs yet)\n"
                self._send(200, data)
                return
            if path == "/snapshot.png":
                with state.lock:
                    if os.path.exists(state.snap_path):
                        with open(state.snap_path, "rb") as f:
                            data = f.read()
                        self._send(200, data, "image/png")
                        return
                self._send(404, "no snapshot yet\n")
                return
            # Dashboard
            with state.lock:
                tail = ""
                if os.path.exists(state.log_path):
                    with open(state.log_path, "r", encoding="utf-8", errors="replace") as f:
                        lines = f.readlines()
                    tail = "".join(lines[-200:])
                has_snap = os.path.exists(state.snap_path)
                page_label = state.last_page
                sc = state.snap_count
            snap_html = (
                "<img src='/snapshot.png?v=%d' style='max-width:100%%;border:1px solid #444'>" % sc
                if has_snap
                else "<p>(no snapshot uploaded yet)</p>"
            )
            doc = (
                "<!DOCTYPE html><html><head><meta charset='utf-8'>"
                "<meta http-equiv='refresh' content='3'>"
                "<title>Chromilla Log Collector</title></head>"
                "<body style='font-family:monospace;background:#111;color:#eee;padding:14px'>"
                "<h3>Chromilla Remote Log Collector (snapshots=%d)</h3>"
                "<p>Last page: %s | <a style='color:#7dd3fc' href='/log'>/log</a> | "
                "<a style='color:#7dd3fc' href='/snapshot.png'>/snapshot.png</a></p>"
                "%s<pre style='background:#1e1e1e;padding:10px;overflow:auto;max-height:55vh'>%s</pre>"
                "</body></html>"
            ) % (sc, html.escape(page_label or "-"), snap_html, html.escape(tail))
            self._send(200, doc, "text/html; charset=utf-8")

        def do_POST(self):
            path = self.path.split("?", 1)[0]
            body = self._read_body()
            now = datetime.datetime.now().strftime("%H:%M:%S")
            if path == "/log":
                text = body.decode("utf-8", "replace")
                if not text:
                    self._send(200, "empty\n")
                    return
                if not text.endswith("\n"):
                    text += "\n"
                with state.lock:
                    with open(state.log_path, "a", encoding="utf-8", errors="replace") as f:
                        for line in text.splitlines():
                            stamp = "[%s] %s\n" % (now, line)
                            f.write(stamp)
                            sys.stdout.write(stamp)
                    sys.stdout.flush()
                self._send(200, "ok\n")
                return
            if path == "/snapshot":
                try:
                    w = int(self.headers.get("X-Width", "0"))
                    h = int(self.headers.get("X-Height", "0"))
                    stride = int(self.headers.get("X-Stride", str(w * 4)))
                except ValueError:
                    w = h = stride = 0
                page = self.headers.get("X-Page", "")
                if w <= 0 or h <= 0 or w > 2048 or h > 2048 or len(body) < stride * h:
                    self._send(400, "bad snapshot dims\n")
                    return
                png = write_png_from_argb32(body, w, h, stride)
                with state.lock:
                    state.snap_count += 1
                    state.last_page = page
                    with open(state.snap_path, "wb") as f:
                        f.write(png)
                    if state.keep_all:
                        ap = os.path.join(state.out_dir, "snap_%03d.png" % state.snap_count)
                        with open(ap, "wb") as f:
                            f.write(png)
                    sys.stdout.write("[%s] SNAPSHOT #%d saved (%dx%d, %d bytes PNG, page=%s)\n"
                                     % (now, state.snap_count, w, h, len(png), page))
                    sys.stdout.flush()
                self._send(200, "ok\n")
                return
            self._send(404, "not found\n")

    return Handler


def main():
    parser = argparse.ArgumentParser(description="Chromilla Mac OS 9 local log & snapshot server")
    parser.add_argument("--host", default="0.0.0.0", help="Bind address (default 0.0.0.0)")
    parser.add_argument("--port", type=int, default=8088, help="Listen port (default 8088)")
    parser.add_argument("--dir", default="chromilla_logs", help="Output directory (default chromilla_logs)")
    parser.add_argument("--keep-all", action="store_true", help="Keep numbered snapshot PNGs")
    args = parser.parse_args()

    state = CollectorState(args.dir, args.keep_all)
    server = ThreadingHTTPServer((args.host, args.port), make_handler(state))
    print("Chromilla log collector listening on http://%s:%d" % (args.host, args.port))
    print("  QEMU Mac OS 9 default target: http://10.0.2.2:%d" % args.port)
    print("  Saving logs to: %s" % os.path.abspath(state.log_path))
    print("  Dashboard:      http://127.0.0.1:%d/" % args.port)
    sys.stdout.flush()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nStopping collector.")
        server.server_close()


if __name__ == "__main__":
    main()
