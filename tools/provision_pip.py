#!/usr/bin/env python3
"""Save Pip's encrypted Agora identity on the paired Mosaico over USB."""
import argparse
import os
import re

from cryptography.hazmat.primitives.ciphers.aead import AESGCM

from pip_companion import PROJECT, QUICKSTART, rpc


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device-id", required=True)
    parser.add_argument("--gateway-project", default="projects/lumo-os")
    args = parser.parse_args()

    lines = (QUICKSTART / ".env.local").read_text().splitlines()
    env = dict(line.split("=", 1) for line in lines if "=" in line)
    names = ("NEXT_PUBLIC_AGORA_APP_ID", "NEXT_AGORA_APP_CERTIFICATE")
    values = [env.get(name, "").strip().strip("\"'") for name in names]
    if not all(re.fullmatch(r"[A-Fa-f0-9]{32}", value) for value in values):
        raise SystemExit("Missing or invalid Agora project credentials")

    nonce = os.urandom(12)
    key = (PROJECT / "build/pip-pair.key").read_bytes()
    sealed = AESGCM(key).encrypt(nonce, "".join(values).encode(), b"pip-direct-v1")
    if rpc(args, b"\x02" + nonce + sealed) != b"\x02":
        raise SystemExit("Device did not confirm provisioning")
    print("Board confirmed Pip credentials saved.")


if __name__ == "__main__":
    main()
