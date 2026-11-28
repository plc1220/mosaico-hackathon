#!/usr/bin/env python3
"""Pair the running Pip firmware with the local Agora quickstart over USB."""
import argparse
import base64
import json
import os
from pathlib import Path
import secrets
import signal
import struct
import subprocess
import sys
import time
from urllib import request
from cryptography.hazmat.primitives.ciphers.aead import AESGCM

PROJECT = Path(__file__).resolve().parents[1]
KIT = PROJECT.parents[1]
QUICKSTART = KIT.parent / "agora-voice-check"
UID = "1001"


def api(base, path, body=None):
    data = None if body is None else json.dumps(body).encode()
    req = request.Request(base + "/api/" + path, data=data, headers={"Content-Type": "application/json"})
    with request.urlopen(req, timeout=8) as resp:
        return json.load(resp)


def rpc(args, data):
    cmd = [sys.executable, str(KIT / "mosaico.py"), "iris", "rpc", "0x5049", "1",
           "--project", args.gateway_project, "--device-id", args.device_id,
           "--payload-hex", data.hex(), "--json"]
    reply = subprocess.run(cmd, cwd=KIT, capture_output=True, timeout=5)
    if reply.returncode:
        raise RuntimeError("USB companion lost the board")
    msg = json.loads(reply.stdout)
    if msg.get("device_id") != args.device_id or msg.get("status") != "succeeded":
        raise RuntimeError("Board rejected the voice request")
    return base64.b64decode(msg["response"]["payload_base64"], validate=True)


def session(args, challenge, key, app):
    channel = "little-pip-" + secrets.token_hex(10)
    token = api(args.base, f"generate-agora-token?uid={UID}&channel={channel}")["token"]
    fields = [app.encode(), channel.encode(), token.encode()]
    if any(len(value) >= limit for value, limit in zip(fields, [33, 64, 600])):
        raise ValueError("Agora session fields exceed the device limit")
    plain = struct.pack("33s64s600s", *fields)
    nonce = secrets.token_bytes(12)
    rpc(args, b"\x01" + nonce + AESGCM(key).encrypt(nonce, plain, challenge))
    until = time.monotonic() + 15
    while time.monotonic() < until:
        state = rpc(args, b"\0")
        if state[0] == 4:
            break
        if state[0] != 3:
            raise RuntimeError("Board left before joining Agora")
        time.sleep(.25)
    else:
        raise RuntimeError("Board did not join the RTC channel")
    # Start only after the real device has joined and opened its microphone.
    agent = None
    until = time.monotonic() + 48
    try:
        agent = api(args.base, "invite-agent", {"requester_id": UID, "channel_name": channel})["agent_id"]
        print("Pip voice session started", flush=True)
        while time.monotonic() < until:
            if rpc(args, b"\0")[0] != 4:
                break
            time.sleep(.4)
    finally:
        if agent:
            for attempt in range(3):
                try:
                    api(args.base, "stop-conversation", {"agent_id": agent})
                    print("Pip voice session stopped", flush=True)
                    break
                except OSError:
                    if attempt == 2:
                        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device-id", required=True)
    parser.add_argument("--gateway-project", default="projects/lumo-os")
    parser.add_argument("--port", type=int, default=3000)
    parser.add_argument("--once", action="store_true", help="Exit after one requested call")
    args = parser.parse_args()
    args.base = f"http://127.0.0.1:{args.port}"
    app = os.environ.get("NEXT_PUBLIC_AGORA_APP_ID")
    if not app:
        for line in (QUICKSTART / ".env.local").read_text().splitlines():
            if line.startswith("NEXT_PUBLIC_AGORA_APP_ID="):
                app = line.split("=",1)[1].strip().strip("\"'")
                break
    if not app or len(app) != 32:
        raise RuntimeError("Missing Agora app ID")
    key = (PROJECT/"build/pip-pair.key").read_bytes()
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    print("Waiting for Talk on Pip", flush=True)
    waiting_for_usb = False
    previous_challenge = None
    while True:
        try:
            state = rpc(args, b"\0")
        except (RuntimeError, subprocess.TimeoutExpired):
            if not waiting_for_usb:
                print("Waiting for the paired board to reconnect", flush=True)
            waiting_for_usb = True
            time.sleep(2)
            continue
        waiting_for_usb = False
        if len(state) == 13 and state[0] == 2 and state[1:] != previous_challenge:
            previous_challenge = state[1:]
            try:
                session(args, previous_challenge, key, app)
            except (RuntimeError, OSError, ValueError, subprocess.TimeoutExpired) as exc:
                if args.once:
                    raise
                print(f"Call ended ({type(exc).__name__}). Waiting for the next Talk request.", flush=True)
            if args.once:
                return
        time.sleep(.8)


if __name__ == "__main__":
    main()
