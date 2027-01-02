"""ROM-free report parser negative controls; actual emulator runs in CI."""
import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/"tools"))
from ra_native_smoke_runner import verify_report

session = """RA native synthetic session probe v1
initial/retry=PASS earned=PASS candidate=PASS reset=PASS new_game=PASS relocation=PASS closed=PASS cancelled=PASS
requests login=1 definitions=2 history=2 unexpected=0
cancel requests login=1 definitions=1 history=1 unexpected=0
END PASS
"""
vault = """RA native synthetic vault probe v1
Worker: PASS
System RNG smoke: PASS
Argon2id seal: PASS
Authenticated open: PASS
Wrong passphrase rejected: PASS
Tampering rejected: PASS
seal_us=1000 open_us=2000 main_polls=100 rng_calls=2
SD data: encrypted synthetic fixture
New isolated SD folder: PASS
Save and exact primary readback: PASS
Replace and exact primary readback: PASS
Read saved ciphertext: PASS
Forget all synthetic files: PASS
Remove isolated test folder: PASS
Vault hardware smoke: PASS
END PASS
"""
tls = """RA native TLS probe v2
libcurl Mbed TLS backend: PASS
System RNG through linked Mbed TLS: PASS
RNG failure propagated: PASS
Curl init rejects RNG failure: PASS
Curl init recovery: PASS
Proxy/netrc compiled out: PASS
Award rejected before network: PASS
END PASS
"""
device = """RA native device integration v1
initial=PASS cancel=PASS signin=PASS candidate=PASS paused_reset=PASS
mismatch=PASS encrypted_save=PASS signed_out=PASS wrong_passphrase=PASS session_only=PASS token_unlock=PASS forget=PASS cleanup=PASS
requests login=3 password=2 token=1 definitions=3 history=6 unexpected=0 prompts=11
END PASS
"""
verify_report("device",device)
verify_report("tls",tls)
verify_report("session",session)
verify_report("vault",vault)
bad = [
    ("device",device.replace("wrong_passphrase=PASS","wrong_passphrase=FAIL")),
    ("device",device.replace("unexpected=0","unexpected=1")),
    ("device",device.replace("prompts=11","prompts=10")),
    ("device",device.replace("cleanup=PASS","cleanup=FAIL")),
    ("device",device.replace("END PASS","END FAIL")),
    ("tls",tls.replace("Curl init recovery: PASS","Curl init recovery: FAIL")),
    ("tls",tls.replace("Proxy/netrc compiled out: PASS\n","")),
    ("tls",tls.replace("RNG failure propagated: PASS","RNG failure propagated: FAIL")),
    ("tls",tls.replace("Award rejected before network: PASS\n","")),
    ("tls",tls.replace("END PASS","Award rejected before network: PASS\nEND PASS")),
    ("session",session.replace("END PASS","END FAIL")),
    ("session",session.replace("END PASS\n","")),
    ("session",session.replace("history=2 unexpected=0","history=2 unexpected=1")),
    ("session",session.replace("cancel requests login=1 definitions=1 history=1 unexpected=0\n","")),
    ("session",session.replace("END PASS","requests login=1 definitions=2 history=2 unexpected=0\nEND PASS")),
    ("session",session.replace("END PASS","some additional line\nEND PASS")),
    ("session",vault),
    ("vault",vault.replace("System RNG smoke: PASS","System RNG smoke: FAIL")),
    ("vault",vault.replace("SD data: encrypted synthetic fixture","SD data: synthetic bytes (crypto failed)")),
    ("vault",vault.replace("seal_us=1000","seal_us=0")),
    ("vault",vault.replace("main_polls=100","main_polls=0")),
    ("vault",vault.replace("rng_calls=2","rng_calls=1")),
    ("vault",vault.replace("Remove isolated test folder: PASS\n","")),
    ("vault",vault.replace("END PASS","END FAIL")),
]
for kind,text in bad:
    try:
        verify_report(kind,text)
    except ValueError:
        continue
    raise AssertionError("Native smoke report accepted an invalid result")
print("Native smoke report parser: all four valid reports and",len(bad),"negative controls passed")
