#!/usr/bin/env python3
"""Run one standalone ARM11 test in isolated Azahar libretro storage.
Only authored fixture code; no ROM, real account, game data or award traffic.
Launch a separate process for each probe to isolate the native core itself.
"""
import argparse
from pathlib import Path
import re
from ra_3ds_probe_runner import AzaharSession

SESSION_LINES = {
    "initial/retry=PASS earned=PASS candidate=PASS reset=PASS new_game=PASS relocation=PASS closed=PASS cancelled=PASS",
    "requests login=1 definitions=2 history=2 unexpected=0",
    "cancel requests login=1 definitions=1 history=1 unexpected=0",
}
VAULT_LINES = {
    "Worker: PASS", "System RNG smoke: PASS", "Argon2id seal: PASS",
    "Authenticated open: PASS", "Wrong passphrase rejected: PASS", "Tampering rejected: PASS",
    "SD data: encrypted synthetic fixture", "New isolated SD folder: PASS",
    "Save and exact primary readback: PASS", "Replace and exact primary readback: PASS",
    "Read saved ciphertext: PASS", "Forget all synthetic files: PASS",
    "Remove isolated test folder: PASS", "Vault hardware smoke: PASS",
}
TLS_LINES = {
    "libcurl Mbed TLS backend: PASS",
    "System RNG through linked Mbed TLS: PASS",
    "RNG failure propagated: PASS",
    "Curl init rejects RNG failure: PASS",
    "Curl init recovery: PASS",
    "Proxy/netrc compiled out: PASS",
    "Award rejected before network: PASS",
}
DEVICE_LINES = {
    "initial=PASS cancel=PASS signin=PASS candidate=PASS paused_reset=PASS",
    "mismatch=PASS encrypted_save=PASS signed_out=PASS wrong_passphrase=PASS session_only=PASS token_unlock=PASS forget=PASS cleanup=PASS",
    "requests login=3 password=2 token=1 definitions=3 history=6 unexpected=0 prompts=11",
}
SPECS = {
    "device": ("ra-native-device-probe.txt", "RA native device integration v1", DEVICE_LINES, 15000),
    "tls": ("ra-native-tls-probe.txt", "RA native TLS probe v2", TLS_LINES, 1200),
    "session": ("ra-native-session-probe.txt", "RA native synthetic session probe v1", SESSION_LINES, 1200),
    "vault": ("ra-native-vault-probe.txt", "RA native synthetic vault probe v1", VAULT_LINES, 5400),
}

def verify_report(kind, text):
    _, header, required, _ = SPECS[kind]
    lines = text.splitlines()
    if not lines or lines[0] != header or lines[-1] != "END PASS":
        raise ValueError(f"{kind}: incomplete or failing native report")
    expected_length = len(required) + 2 + (kind == "vault")
    if len(lines) != expected_length or len(lines) != len(set(lines)):
        raise ValueError(f"{kind}: unexpected or duplicate report lines")
    if any("FAIL" in line for line in lines):
        raise ValueError(f"{kind}: at least one native check failed")
    missing = required - set(lines)
    if missing:
        raise ValueError(f"{kind}: missing required results: {sorted(missing)}")
    if kind == "vault":
        timings = [re.fullmatch(r"seal_us=(\d+) open_us=(\d+) main_polls=(\d+) rng_calls=(\d+)", line)
                   for line in lines]
        timings = [m for m in timings if m]
        if len(timings) != 1 or not all(int(x) > 0 for x in timings[0].groups()[:3]) or timings[0].group(4) != "2":
            raise ValueError("vault: invalid aggregate worker/crypto counters")

def run(core, probe, kind):
    name, _, _, max_frames = SPECS[kind]
    with AzaharSession(core) as session:
        session.opts.update({b"citra_use_cpu_jit": b"enabled", b"citra_use_fastinterp": b"enabled"})
        report = session.sd / name
        session.load(probe)
        last = ""
        for _ in range(max_frames // 10):
            session.step(10)
            if report.is_file():
                text = report.read_text(encoding="ascii")
                if text != last:
                    print(text[len(last):] if text.startswith(last) else text, end="", flush=True)
                    last = text
                if text.splitlines() and text.splitlines()[-1].startswith("END "):
                    break
            if session.shutdown:
                break
        verify_report(kind, last)
        if (kind == "vault" and list(session.sd.glob("ra-vault-test-*"))) or (kind == "device" and list(session.sd.glob("ra-device-test-*"))):
            raise ValueError("vault: synthetic scratch directory was not removed")
        print(f"Native {kind}: PASS ({session.frames} emulator frames; not physical timing)", flush=True)

if __name__ == "__main__":
    mode = argparse.ArgumentParser(description=__doc__)
    mode.add_argument("--core", type=Path, required=True)
    mode.add_argument("--probe", type=Path, required=True)
    mode.add_argument("--kind", choices=SPECS, required=True)
    args = mode.parse_args()
    run(args.core, args.probe, args.kind)
