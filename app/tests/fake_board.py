#!/usr/bin/env python3
"""A pretend community board for sandbox_test.sh, so the test needs no internet: takes reports like the real board
(POST /api/report as JSON; refuses one without Fratio's id, version or answers), keeps them in <folder>/got.jsonl
and serves /community.json, added up by tools/build_community.py.
    python3 tests/fake_board.py <port> <folder>"""
import json
import os
import re
import sys
import time
from http.server import BaseHTTPRequestHandler, HTTPServer

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tools"))
from build_community import add_up  # noqa: E402

PORT, DIR = int(sys.argv[1]), sys.argv[2]
os.makedirs(DIR, exist_ok=True)
GOT = os.path.join(DIR, "got.jsonl")


def got():
    try:
        return [json.loads(l) for l in open(GOT, encoding="utf-8") if l.strip()]
    except OSError:
        return []


class Board(BaseHTTPRequestHandler):
    def reply(self, code, obj):
        out = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(out)))
        self.end_headers()
        self.wfile.write(out)

    def do_POST(self):
        if self.path != "/api/report":
            return self.reply(404, {"error": "nothing here"})
        if not (self.headers.get("Content-Type") or "").startswith("application/json"):
            return self.reply(415, {"error": "send JSON"})
        try:
            r = json.loads(self.rfile.read(int(self.headers.get("Content-Length") or 0)))
        except ValueError:
            return self.reply(400, {"error": "not JSON"})
        if (not isinstance(r, dict) or not re.fullmatch(r"[0-9a-f]{32}", str(r.get("who", ""))) or not r.get("fratio")
                or not r.get("picture") or not r.get("ran") or r.get("headset") != "Steam Frame"):
            return self.reply(400, {"error": "this report has a bad field"})
        r["id"] = len(got()) + 1
        with open(GOT, "a", encoding="utf-8") as f:
            f.write(json.dumps(r) + "\n")
        self.reply(201, {"ok": True, "id": r["id"]})

    def do_GET(self):
        if self.path != "/community.json":
            return self.reply(404, {"error": "nothing here"})
        games, names = add_up(got())
        self.reply(200, {"built": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "games": games, "names": names})

    def log_message(self, *a):
        pass


HTTPServer(("127.0.0.1", PORT), Board).serve_forever()
