#!/usr/bin/env python3
"""Captures what a xiaozhi-esp32-server (your own server) sends for a written message, as Latiddo
gets it, to make fixtures for tests/replay_test.cc (0.6.32). Standard library only.

It connects like a Latiddo with another identity (Device-Id «pc-prueba» by default), so the real
Latiddo's memory on the server is not touched; it offers one tool (self.screen.draw, the
firmware's description) and sends the message as LatiddoSendText does (listen/detect). Every JSON
message from the server is kept as it came (spaces included); the audio frames are only counted.

  python capturar_servidor.py --ota http://<server>:8003/xiaozhi/ota/ --solo-ota
      what the OTA answers: the websocket address and whether there is a token (never its value)
  python capturar_servidor.py --ota http://<server>:8003/xiaozhi/ota/ --mensaje "..." --salida x.jsonl
      [--mensaje "..." ...] several messages in the same conversation, one after the other
      [--canal telegram]    self.screen.draw answers as in a Telegram turn (not drawn)
      [--ws ws://...]       the websocket address, without asking the OTA
  python capturar_servidor.py --a-fixture x.jsonl [--canal telegram] [--nota "..."] > tests/fixtures/servidor/x.txt

The token, if the server needs one, comes from the LATIDDO_TOKEN environment variable or from the
OTA answer; it is never printed. Nothing else is sent anywhere.
"""
import argparse
import base64
import json
import os
import socket
import struct
import sys
import time
import urllib.parse
import urllib.request

DRAW_DESCRIPTION = (
    "Dibuja en pantalla mientras explicas, solo si ayuda; textos cortos. tipo: triangulo «3;4;5», angulos "
    "«agudo;recto;obtuso;llano», fraccion «3/4», barras «A:3;B:5», tiempo «1492:Colón», pasos «A;B;C», "
    "formula «E=mc²».")
DRAWN = "Dibujado. No lo describas; sigue explicando."
NOT_DRAWN_TELEGRAM = (
    "No se ha dibujado en este mensaje: el usuario escribe por Telegram y no ve la pantalla de "
    "Latiddo. No digas que has dibujado; explícalo con palabras. Si escribe desde el portal o habla en "
    "voz alta, sí ve la pantalla.")
TOOLS = [{
    "name": "self.screen.draw",
    "description": DRAW_DESCRIPTION,
    "inputSchema": {"type": "object", "properties": {
        "tipo": {"type": "string"}, "datos": {"type": "string"}, "titulo": {"type": "string"}},
        "required": ["tipo", "datos"]},
}]


def mask_host(url):
    p = urllib.parse.urlsplit(url)
    return f"{p.scheme}://***:{p.port or ''}{p.path}"


def ask_ota(ota, device_id, client_id):
    body = json.dumps({"application": {"name": "xiaozhi", "version": "0.6.31"},
                       "board": {"type": "pc-prueba", "name": "pc-prueba"}}).encode()
    req = urllib.request.Request(ota, data=body, method="POST", headers={
        "Content-Type": "application/json", "Device-Id": device_id, "Client-Id": client_id,
        "User-Agent": "latiddo-pc-prueba/0.6.32", "Accept-Language": "es-ES"})
    with urllib.request.urlopen(req, timeout=10) as r:
        return json.loads(r.read().decode("utf-8"))


class WebSocket:
    """The least of RFC 6455 for a client: masked frames out, unmasked in, ping answered."""

    def __init__(self, url, headers):
        p = urllib.parse.urlsplit(url)
        if p.scheme != "ws":
            sys.exit("Only ws:// (your local network).")
        self.sock = socket.create_connection((p.hostname, p.port or 80), timeout=10)
        key = base64.b64encode(os.urandom(16)).decode()
        path = (p.path or "/") + (f"?{p.query}" if p.query else "")
        lines = [f"GET {path} HTTP/1.1", f"Host: {p.hostname}:{p.port or 80}", "Upgrade: websocket",
                 "Connection: Upgrade", f"Sec-WebSocket-Key: {key}", "Sec-WebSocket-Version: 13"]
        lines += [f"{k}: {v}" for k, v in headers.items()]
        self.sock.sendall(("\r\n".join(lines) + "\r\n\r\n").encode())
        answer = b""
        while b"\r\n\r\n" not in answer:
            chunk = self.sock.recv(4096)
            if not chunk:
                sys.exit("The server closed the connection during the handshake.")
            answer += chunk
        head, self.rest = answer.split(b"\r\n\r\n", 1)
        status = head.split(b"\r\n", 1)[0].decode(errors="replace")
        if " 101 " not in status + " ":
            sys.exit(f"The server did not accept the connection: {status}")

    def _read(self, n):
        while len(self.rest) < n:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise ConnectionError("closed")
            self.rest += chunk
        data, self.rest = self.rest[:n], self.rest[n:]
        return data

    def send(self, opcode, payload):
        head = bytes([0x80 | opcode])
        n = len(payload)
        if n < 126:
            head += bytes([0x80 | n])
        elif n < 65536:
            head += bytes([0x80 | 126]) + struct.pack(">H", n)
        else:
            head += bytes([0x80 | 127]) + struct.pack(">Q", n)
        mask = os.urandom(4)
        self.sock.sendall(head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))

    def send_text(self, text):
        self.send(0x1, text.encode("utf-8"))

    def recv(self, timeout):
        """(opcode, payload) of the next whole message, or None after `timeout` seconds."""
        self.sock.settimeout(timeout)
        try:
            data, first = b"", None
            while True:
                b0, b1 = self._read(2)
                opcode, n = b0 & 0x0F, b1 & 0x7F
                if n == 126:
                    n = struct.unpack(">H", self._read(2))[0]
                elif n == 127:
                    n = struct.unpack(">Q", self._read(8))[0]
                mask = self._read(4) if b1 & 0x80 else None
                payload = self._read(n)
                if mask:
                    payload = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
                if opcode == 0x9:
                    self.send(0xA, payload)
                    continue
                if opcode in (0x8, 0xA):
                    return opcode, payload
                if first is None:
                    first = opcode
                data += payload
                if b0 & 0x80:
                    return first, data
        except (socket.timeout, TimeoutError):
            return None

    def close(self):
        try:
            self.send(0x8, struct.pack(">H", 1000))
        finally:
            self.sock.close()


def capture(args):
    token = os.environ.get("LATIDDO_TOKEN", "")
    ws_url = args.ws
    if not ws_url:
        ota = ask_ota(args.ota, args.device_id, args.client_id)
        ws_url = (ota.get("websocket") or {}).get("url", "")
        token = token or (ota.get("websocket") or {}).get("token", "")
        if not ws_url:
            sys.exit(f"The OTA answer has no websocket address (keys: {sorted(ota)}).")
    headers = {"Protocol-Version": "1", "Device-Id": args.device_id, "Client-Id": args.client_id}
    if token:
        headers["Authorization"] = token if " " in token else f"Bearer {token}"
    print(f"Connecting to {mask_host(ws_url)} as {args.device_id} (token: {'yes' if token else 'no'})",
          file=sys.stderr)
    ws = WebSocket(ws_url, headers)
    t0 = time.monotonic()
    out = open(args.salida, "w", encoding="utf-8", newline="\n")
    audio = 0
    session = ""

    def keep(kind, obj):
        out.write(json.dumps({"ms": int((time.monotonic() - t0) * 1000), kind: obj}, ensure_ascii=False) + "\n")

    def send(obj):
        text = json.dumps(obj, ensure_ascii=False, separators=(",", ":"))
        keep("out", obj)
        ws.send_text(text)

    def mcp_reply(msg):
        payload = msg.get("payload") or {}
        method, rid = payload.get("method"), payload.get("id")
        if rid is None:
            return None
        if method == "initialize":
            result = {"protocolVersion": "2024-11-05", "capabilities": {"tools": {}},
                      "serverInfo": {"name": "latiddo-pc-prueba", "version": "0.6.32"}}
        elif method == "tools/list":
            result = {"tools": TOOLS}
        elif method == "tools/call":
            name = (payload.get("params") or {}).get("name")
            text = (NOT_DRAWN_TELEGRAM if args.canal == "telegram" else DRAWN) if name == "self.screen.draw" \
                else f"Unknown tool: {name}"
            result = {"content": [{"type": "text", "text": text}], "isError": name != "self.screen.draw"}
        else:
            result = {}
        send({"session_id": session, "type": "mcp", "payload": {"jsonrpc": "2.0", "id": rid, "result": result}})
        return method

    def pump(until, limit):
        """Reads until `until(msg)` is true for a message, or `limit` seconds without one."""
        nonlocal audio, session
        while True:
            got = ws.recv(limit)
            if got is None:
                return False
            opcode, payload = got
            if opcode == 0x8:
                keep("closed", True)
                return False
            if opcode == 0x2:
                audio += 1
                continue
            try:
                msg = json.loads(payload.decode("utf-8"))
            except ValueError:
                keep("raw", payload.decode("utf-8", errors="replace"))
                continue
            keep("in", msg)
            if msg.get("type") == "hello" and msg.get("session_id"):
                session = msg["session_id"]
            if msg.get("type") == "mcp":
                mcp_reply(msg)
            if until(msg):
                return True

    send({"type": "hello", "version": 1, "features": {"mcp": True}, "transport": "websocket",
          "audio_params": {"format": "opus", "sample_rate": 16000, "channels": 1, "frame_duration": 60}})
    if not pump(lambda m: m.get("type") == "hello", 10):
        sys.exit("No hello from the server.")
    # the tools first (as the firmware: 0.6.28), then 0.3 s
    pump(lambda m: m.get("type") == "mcp" and (m.get("payload") or {}).get("method") == "tools/list", 5)
    pump(lambda m: False, 0.3)
    for text in args.mensaje:
        send({"session_id": session, "type": "listen", "state": "detect", "text": text})
        pump(lambda m: m.get("type") == "tts" and m.get("state") == "stop", args.espera)
        pump(lambda m: False, 1.5)  # what comes after the stop
    ws.close()
    keep("audio_frames", audio)
    out.close()
    print(f"Saved {args.salida} ({audio} audio frames left out)", file=sys.stderr)


def to_fixture(path, canal, note):
    """The fixture: what the device does with each message, one per line, texts as JSON strings.
    Only types, states and texts: no session, address or identity."""
    lines = [f"# {note}" if note else f"# {os.path.basename(path)}", f"canal|{canal}"]
    for raw in open(path, encoding="utf-8"):
        rec = json.loads(raw)
        out = rec.get("out")
        if isinstance(out, dict) and out.get("type") == "listen" and out.get("state") == "detect":
            lines.append("pregunta|" + json.dumps(out.get("text", ""), ensure_ascii=False))
            continue
        msg = rec.get("in")
        if not isinstance(msg, dict):
            continue
        t, st = msg.get("type"), msg.get("state")
        if t == "tts" and st == "sentence_start" and isinstance(msg.get("text"), str):
            lines.append("say|" + json.dumps(msg["text"], ensure_ascii=False))
        elif t == "stt" and isinstance(msg.get("text"), str):
            lines.append("stt|" + json.dumps(msg["text"], ensure_ascii=False))
        elif t == "mcp" and (msg.get("payload") or {}).get("method") == "tools/call":
            lines.append("tool|" + str(((msg["payload"].get("params")) or {}).get("name", "")))
        elif t == "tts" and st == "stop":
            lines.append("stop")
    return "\n".join(lines) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ota")
    ap.add_argument("--ws")
    ap.add_argument("--solo-ota", action="store_true")
    ap.add_argument("--mensaje", action="append", default=[])
    ap.add_argument("--canal", choices=["portal", "telegram"], default="portal")
    ap.add_argument("--salida")
    ap.add_argument("--espera", type=float, default=60, help="seconds without a message before giving up")
    ap.add_argument("--device-id", default="pc-prueba")
    ap.add_argument("--client-id", default="00000000-0000-4000-8000-0000000000c1")
    ap.add_argument("--a-fixture")
    ap.add_argument("--nota", default="", help="a comment for the fixture's first line")
    args = ap.parse_args()
    if args.a_fixture:
        sys.stdout.reconfigure(encoding="utf-8", newline="\n")
        sys.stdout.write(to_fixture(args.a_fixture, args.canal, args.nota))
        return
    if args.solo_ota:
        ota = ask_ota(args.ota, args.device_id, args.client_id)
        ws = ota.get("websocket") or {}
        print(json.dumps({"keys": sorted(ota), "websocket": mask_host(ws["url"]) if ws.get("url") else None,
                          "token": bool(ws.get("token")), "activation": "activation" in ota}, ensure_ascii=False))
        return
    if not args.mensaje or not args.salida or not (args.ota or args.ws):
        ap.error("--mensaje, --salida and --ota (or --ws) are needed")
    capture(args)


if __name__ == "__main__":
    main()
