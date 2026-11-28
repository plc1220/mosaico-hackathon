"""Create the private build-local key that pairs one USB companion with this firmware."""
import os
import secrets
import sys
from pathlib import Path

folder = Path(sys.argv[1])
key = folder / "pip-pair.key"
if not key.exists():
    with os.fdopen(os.open(key, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "wb") as out:
        out.write(secrets.token_bytes(32))
data = key.read_bytes()
if len(data) != 32:
    raise ValueError("Invalid Pip pairing key")
header = folder / "pip_pair.h"
content = "static const unsigned char pair_key[32] = {" + ",".join(map(str, data)) + "};\n"
if not header.exists() or header.read_text() != content:
    header.write_text(content)
