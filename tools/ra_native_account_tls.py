#!/usr/bin/env python3
"""Native account lifecycle against disposable localhost TLS; no real account."""
import argparse
import ast
import json
from pathlib import Path
import re
import ssl
import tempfile
import threading
from urllib.parse import parse_qsl

from ra_3ds_probe_runner import AzaharSession
from ra_native_tls_loopback import Server, generate
from http.server import BaseHTTPRequestHandler

HASH = "0123456789abcdef0123456789abcdef"
LOGIN = {"Success": True, "User": "Fixture", "Token": "FakeToken",
         "Score": 0, "Messages": 0}
# Reuse the same synthetic definitions as the mock session probe.
HEADER = Path(__file__).resolve().parents[1]/"3ds_port/tests/ra_fixture.h"
FIXTURE = json.loads("".join(ast.literal_eval(s) for s in re.findall(
    r'"(?:[^"\\]|\\.)*"', HEADER.read_text().split("static const char fakeSet[] =", 1)[1])))
PASSWORD = (("r", "login2"), ("u", "Fixture"), ("p", "MockPassword"))
WRONG = (("r", "login2"), ("u", "Fixture"), ("p", "WrongPassword"))
TOKEN = (("r", "login2"), ("u", "Fixture"), ("t", "FakeToken"))
SETS = (("r", "achievementsets"), ("u", "Fixture"), ("t", "FakeToken"), ("m", HASH))
SOFT = (("r", "unlocks"), ("u", "Fixture"), ("t", "FakeToken"), ("g", "999999"), ("h", "0"))
HARD = SOFT[:-1] + (("h", "1"),)
EXPECTED = [WRONG, PASSWORD, SETS, SETS, SOFT, HARD, TOKEN, SETS, SOFT, TOKEN, SETS, SOFT, HARD]
REPORT = """RA native account TLS v1
bad_password=PASS login_retry=PASS earned=PASS preview_only=PASS close=PASS in_flight_cancel=PASS token_recovery=PASS
requests login=4 definitions=4 history=5 unexpected=0
END PASS
"""


class AccountHandler(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_POST(self):
        server = self.server
        try:
            length = int(self.headers["Content-Length"])
            if self.path != "/" or not 0 < length <= 8192:
                raise ValueError("bad request")
            keys = tuple(parse_qsl(self.rfile.read(length).decode("ascii"),
                                   strict_parsing=True, keep_blank_values=True))
            with server.lock:
                index = len(server.requests)
                server.requests.append(keys)
                server.versions.append(self.connection.version())
                if index >= len(EXPECTED) or keys != EXPECTED[index]:
                    raise ValueError("unexpected read-only request sequence")
        except (ValueError, TypeError, UnicodeError):
            server.bad += 1
            self.send_error(400)
            return
        if keys == WRONG:
            reply = {"Success": False, "Error": "Invalid credentials", "Code": "invalid_credentials"}
        elif keys in (PASSWORD, TOKEN):
            reply = LOGIN
        elif keys == SETS:
            reply = FIXTURE
        else:
            reply = {"Success": True, "UserUnlocks": [2] if keys == SOFT else []}
        data = json.dumps(reply, separators=(",", ":")).encode()
        truncated = index == 2
        held = index == 8
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data) + (16 if truncated else 0)))
        self.send_header("Connection", "close")
        self.end_headers()
        if held:
            # Pause midway through a valid response until teardown.
            self.wfile.write(data[:1])
            self.wfile.flush()
            (server.sd/"ra-account-history-inflight").write_text("in-flight\n")
            server.stop.wait(60)
        else:
            self.wfile.write(data)


def run(core, probe):
    with tempfile.TemporaryDirectory(prefix="ra-account-tls-") as temp:
        p = Path(temp)
        generate(p)
        session = AzaharSession(core)
        server = None
        thread = None
        try:
            server = Server(("127.0.0.1", 0), AccountHandler)
            server.sd = session.sd
            server.requests = []
            server.versions = []
            server.bad = 0
            server.lock = threading.Lock()
            server.stop = threading.Event()
            context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            context.minimum_version = ssl.TLSVersion.TLSv1_2
            context.load_cert_chain(p/"good.pem", p/"good.key")
            server.socket = context.wrap_socket(server.socket, server_side=True)
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            (session.sd/"ra-account-fixture-port.txt").write_text(str(server.server_port)+"\n")
            (session.sd/"ra-account-fixture-root.pem").write_bytes((p/"ca.pem").read_bytes())
            session.load(probe)
            report = session.sd/"ra-native-account-tls.txt"
            for _ in range(300):
                session.step(60)
                if report.exists():
                    result = report.read_text()
                    print(result, end="")
                    # Only synthetic action names and counts are printed, never forms.
                    print("HTTPS actions:", [req[0][1] for req in server.requests if req])
                    if result != REPORT or server.requests != EXPECTED or server.bad:
                        raise RuntimeError("native account lifecycle/HTTP isolation regression")
                    if len(server.versions) != len(EXPECTED) or any(
                            v not in ("TLSv1.2", "TLSv1.3") for v in server.versions):
                        raise RuntimeError("native TLS version below minimum")
                    print("Verified 13 local HTTPS requests; zero award, ping, or session submissions.")
                    return
            raise TimeoutError("native account TLS report missing")
        finally:
            session.close()
            if server:
                server.stop.set()
                if thread:
                    server.shutdown()
                    thread.join()
                server.server_close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--core", type=Path, required=True)
    parser.add_argument("--probe", type=Path, required=True)
    args = parser.parse_args()
    run(args.core, args.probe)
