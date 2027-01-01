#!/usr/bin/env python3
"""Embed a maintainer-supplied, independently verified DER trust root.
Never fetch or infer a trust root from an unverified live TLS handshake."""
import argparse
import hashlib
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("der", type=Path)
parser.add_argument("sha256", help="independently confirmed certificate SHA-256")
parser.add_argument("output", type=Path)
args = parser.parse_args()
data = args.der.read_bytes()
if not (128 <= len(data) <= 16384 and data[0] == 0x30):
    parser.error("expected a binary DER certificate")
if hashlib.sha256(data).hexdigest() != args.sha256.lower():
    parser.error("root fingerprint mismatch")
args.output.parent.mkdir(parents=True, exist_ok=True)
args.output.write_text("static const uint8_t sRaRootDer[] = {\n" +
    "\n".join("    " + ", ".join(f"0x{b:02x}" for b in data[i:i+16]) + ","
              for i in range(0, len(data), 16)) + "\n};\n", encoding="ascii")
