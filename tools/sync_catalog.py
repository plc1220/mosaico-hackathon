#!/usr/bin/env python3
"""Deliver an LXPK catalog to the running Lumo OS app using Mosaico's Iris CLI."""

import argparse
import base64
import json
from pathlib import Path
import struct
import subprocess
import sys
import time
import zlib

from catalog import validate_pack

PROJECT = Path(__file__).resolve().parents[1]
MOSAICO = PROJECT.parents[1] / "mosaico.py"
SERVICE = "0x4c58"
HEADER = struct.Struct("<4sIHH")
RECEIPT = struct.Struct("<BH")
CHUNK_BYTES = 896
RECEIVING, COMMITTING, SAVED, FAILED = range(4)


def iris_call(device_id: str, frame: bytes) -> tuple[int, int]:
    command = [sys.executable, str(MOSAICO), "iris", "rpc", SERVICE, "1",
               "--project", str(PROJECT), "--device-id", device_id,
               "--payload-hex", frame.hex(), "--deadline-ms", "5000", "--json"]
    result = subprocess.run(command, capture_output=True, text=True, timeout=35)
    if result.returncode:
        raise RuntimeError(result.stdout.strip() or result.stderr.strip() or
                           "Mosaico CLI could not reach the running catalog service")
    try:
        reply = json.loads(result.stdout)
        if (not reply.get("ok") or reply.get("status") != "succeeded" or
                reply.get("device_id") != device_id):
            raise ValueError("unexpected device or unsuccessful operation")
        payload = base64.b64decode(reply["response"]["payload_base64"], validate=True)
        return RECEIPT.unpack(payload)
    except (ValueError, KeyError, TypeError, struct.error) as error:
        raise RuntimeError(f"Invalid Mosaico RPC receipt: {error}") from error


def sync(data: bytes, call) -> None:
    """A repeated chunk after a timeout is safe; the device owns the durable receipt."""
    validate_pack(data)
    total = len(data)
    checksum = zlib.crc32(data)
    state, offset = RECEIVING, 0
    while offset < total:
        chunk = data[offset:offset + CHUNK_BYTES]
        frame = HEADER.pack(b"LXW1", checksum, total, offset) + chunk
        state, received = call(frame)
        if state == FAILED:
            raise RuntimeError("Device rejected the catalog or could not save it")
        if state not in (RECEIVING, COMMITTING, SAVED) or not offset + len(chunk) <= received <= total:
            raise RuntimeError("Device acknowledged an unexpected catalog offset")
        offset = received

    deadline = time.monotonic() + 30
    while state == COMMITTING and time.monotonic() < deadline:
        time.sleep(0.2)
        state, offset = call(HEADER.pack(b"LXS1", checksum, total, 0))
    if state != SAVED or offset != total:
        raise RuntimeError("Device did not confirm a saved catalog. The same file can be retried.")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pack", type=Path, help="File produced by tools/catalog.py pack")
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--device-id", help="Live Iris Device ID for the board running Lumo OS")
    target.add_argument("--check", action="store_true", help="Validate the file locally")
    args = parser.parse_args()
    try:
        with args.pack.open("rb") as file:
            data = file.read(12145)
        validate_pack(data)
        if args.check:
            print(f"Valid LXPK catalog ({len(data)} bytes).")
        else:
            sync(data, lambda frame: iris_call(args.device_id, frame))
            print(f"Catalog saved on {args.device_id}. Reopen the store to refresh its listings.")
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        parser.exit(1, f"Catalog sync failed: {error}\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
