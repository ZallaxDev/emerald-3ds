#!/usr/bin/env python3
"""Generate a diagnostic-only header using known public CA certificates.
Input is the independently installed OS CA bundle directory, never a
certificate from an unchecked server handshake. No downloads occur.
These are candidates, not a claim about the server's current issuing CA.
"""
import argparse
import hashlib
import ssl
from pathlib import Path

ROOTS={
    "ISRG_Root_X1":"96bcec06264976f37460779acf28c5a7cfe8a3c0aae11a8ffcee05c0bddf08c6",
    "GTS_Root_R1":"d947432abde7b7fa90fc2e6b59101b1280e0e1c7e4e40fa3c6887fff57a7f4cf",
    "GTS_Root_R4":"349dfa4058c5e263123b398ae795573c4e1313c83fe68f93556cd5e8031b3c7d",
    "ISRG_Root_X2":"69729b8e15a86efc177a57afb7171dfc64add28c2fca8cf1507e34453ccb1470",
    "DigiCert_Global_Root_G2":"cb3ccbb76031e5e0138f8dd39a23f9de47ffc35e43c1144cea27d46a5ab1cb5f",
}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("certdir",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    lines=["/* Verified public root CA bytes; diagnostic only. */",""]
    for i,(name,expected) in enumerate(ROOTS.items()):
        der=ssl.PEM_cert_to_DER_cert((args.certdir/(name+".pem")).read_text())
        if hashlib.sha256(der).hexdigest()!=expected:
            raise ValueError("public CA fingerprint mismatch: "+name)
        lines.append(f"static const u8 root{i}[] = {{")
        for j in range(0,len(der),16):
            lines.append("    "+", ".join(f"0x{x:02x}" for x in der[j:j+16])+",")
        lines.append("};")
    lines.append("static const struct { const char *name; const u8 *der; u32 size; } roots[] = {")
    for i,name in enumerate(ROOTS):
        lines.append(f'    {{"{name}", root{i}, sizeof(root{i})}},')
    lines.append("};")
    args.output.write_text("\n".join(lines)+"\n",encoding="ascii")

if __name__=="__main__":
    main()
