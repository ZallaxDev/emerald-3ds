#!/usr/bin/env python3
"""Actual native ARM11 HTTPS in Azahar against only local synthetic servers."""
import argparse
import http.server
from pathlib import Path
import ssl
import subprocess
import tempfile
import threading
from ra_3ds_probe_runner import AzaharSession

CONF = """[ca]
default_ca=ca_default
[ca_default]
dir=.
database=./index.txt
serial=./serial
new_certs_dir=.
certificate=./ca.pem
private_key=./ca.key
default_md=sha256
policy=policy
unique_subject=no
[policy]
commonName=supplied
[v3_ca]
basicConstraints=critical,CA:TRUE
keyUsage=critical,keyCertSign,cRLSign
[good]
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature,keyEncipherment
extendedKeyUsage=serverAuth
subjectAltName=DNS:localhost
[wrong]
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature,keyEncipherment
extendedKeyUsage=serverAuth
subjectAltName=DNS:not-localhost.invalid
"""
EXPECTED = """RA native TLS loopback v1
Trusted HTTPS: PASS
Wrong hostname rejected: PASS
Expired certificate rejected: PASS
Unknown CA rejected: PASS
Trusted HTTPS recovery: PASS
END PASS
"""

class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True
    def handle_error(self, request, client_address):
        # Negative TLS tests may close the socket without an HTTP request.
        return

class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass
    def do_POST(self):
        self.server.hits += 1
        self.server.versions.append(self.connection.version())
        n = int(self.headers["Content-Length"])
        if n != 75 or self.rfile.read(n) != b"r=achievementsets&u=Fixture&t=DummyToken&m=0123456789abcdef0123456789abcdef":
            self.server.bad += 1
            self.send_error(400)
            return
        self.send_response(200)
        self.send_header("Content-Length", "2")
        self.end_headers()
        self.wfile.write(b"ok")

def generate(p):
    def openssl(*args):
        subprocess.run(["openssl", *args], cwd=p, check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    (p/"config.cnf").write_text(CONF)
    (p/"index.txt").write_text("")
    (p/"serial").write_text("01\n")
    # Fixed, broad validity is for this disposable fixture only; avoid
    # dependence on the emulator's RTC or host timezone.
    openssl("req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=RA Local Fixture", "-keyout", "ca.key", "-out", "ca.csr")
    openssl("ca", "-batch", "-selfsign", "-config", "config.cnf", "-extensions", "v3_ca", "-startdate", "20200101000000Z", "-enddate", "20350101000000Z", "-in", "ca.csr", "-out", "ca.pem", "-notext")
    openssl("req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=Other Fixture", "-keyout", "other.key", "-out", "other.csr")
    openssl("ca", "-batch", "-selfsign", "-keyfile", "other.key", "-config", "config.cnf", "-extensions", "v3_ca", "-startdate", "20200101000000Z", "-enddate", "20350101000000Z", "-in", "other.csr", "-out", "other.pem", "-notext")
    for name, ext, start, end in (
        ("good", "good", "20200101000000Z", "20350101000000Z"),
        ("wrong", "wrong", "20200101000000Z", "20350101000000Z"),
        ("expired", "good", "20000101000000Z", "20010101000000Z"),
    ):
        openssl("req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=localhost", "-keyout", name+".key", "-out", name+".csr")
        openssl("ca", "-batch", "-config", "config.cnf", "-extensions", ext, "-startdate", start, "-enddate", end, "-in", name+".csr", "-out", name+".pem", "-notext")

def run(core, probe):
    with tempfile.TemporaryDirectory(prefix="ra-native-loopback-") as t:
        p=Path(t)
        generate(p)
        servers=[]
        threads=[]
        session=None
        try:
            for name in ("good", "wrong", "expired"):
                server=Server(("127.0.0.1", 0), Handler)
                servers.append(server)
                server.hits=server.bad=0
                server.versions=[]
                ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
                ctx.minimum_version=ssl.TLSVersion.TLSv1_2
                ctx.load_cert_chain(p/(name+".pem"),p/(name+".key"))
                server.socket=ctx.wrap_socket(server.socket,server_side=True)
                th=threading.Thread(target=server.serve_forever,daemon=True)
                th.start()
                threads.append(th)
            session=AzaharSession(core)
            (session.sd/"ra-tls-fixture-ports.txt").write_text(" ".join(str(s.server_port) for s in servers)+"\n")
            (session.sd/"ra-tls-fixture-root.pem").write_bytes((p/"ca.pem").read_bytes())
            (session.sd/"ra-tls-fixture-other.pem").write_bytes((p/"other.pem").read_bytes())
            session.load(probe)
            report=session.sd/"ra-native-tls-loopback.txt"
            for _ in range(100):
                session.step(60)
                if report.exists():
                    result=report.read_text()
                    print(result,end="")
                    if result!=EXPECTED or [s.hits for s in servers]!=[2,0,0] or any(s.bad for s in servers):
                        raise RuntimeError("native TLS loopback trust or HTTP isolation regression")
                    if len(servers[0].versions)!=2 or any(v not in ("TLSv1.2","TLSv1.3") for v in servers[0].versions):
                        raise RuntimeError("native TLS version below minimum")
                    print("Native TLS loopback: 5 cases, exactly 2 verified HTTP requests ("+", ".join(servers[0].versions)+")")
                    return
            raise TimeoutError("native TLS loopback report missing")
        finally:
            if session:
                session.close()
            for s, th in zip(servers,threads):
                s.shutdown()
                th.join()
            for s in servers:
                s.server_close()

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--core",type=Path,required=True)
    parser.add_argument("--probe",type=Path,required=True)
    args=parser.parse_args()
    run(args.core,args.probe)
