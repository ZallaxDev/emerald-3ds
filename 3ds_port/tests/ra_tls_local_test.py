#!/usr/bin/env python3
"""Exercise libcurl against a private loopback TLS server; no external calls."""
import hashlib
import http.server
import pathlib
import ssl
import subprocess
import sys
import tempfile
import threading
import time

class Server(http.server.ThreadingHTTPServer):
    def handle_error(self,request,client_address):
        if not isinstance(sys.exc_info()[1],(BrokenPipeError,ConnectionResetError,ssl.SSLError)):
            super().handle_error(request,client_address)

class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version="HTTP/1.1"
    def log_message(self,*_): pass
    def do_POST(self):
        self.server.hits.append(self.path)
        body=self.rfile.read(int(self.headers["Content-Length"]))
        assert body==b"r=achievementsets&u=Fixture&t=DummyToken&m=0123456789abcdef0123456789abcdef"
        assert self.headers["User-Agent"].startswith("Emerald3DS/")
        assert self.headers["Content-Type"]=="application/x-www-form-urlencoded"
        assert self.headers["Accept-Encoding"]=="identity"
        status=200;length=40
        path=self.path.strip("/")
        if path.startswith("redirect"):
            self.send_response(int(path[8:]))
            self.send_header("Location","/trap")
            self.send_header("Content-Length","0");self.end_headers();return
        if path.startswith("status"):status=int(path[6:])
        if path=="empty":length=0
        if path=="exact":length=4*1024*1024
        if path=="large":length=4*1024*1024+1
        if path=="truncated":length=400
        if path=="wronglength":length=80
        self.send_response(status)
        if path=="chunked":
            self.send_header("Transfer-Encoding","chunked");self.end_headers()
            self.wfile.write(b"4\r\nxxxx\r\n4\r\nxxxx\r\n0\r\n\r\n");return
        self.send_header("Content-Length",str(length));self.end_headers()
        try:
            if path in ("truncated","wronglength"):
                self.wfile.write(b"x"*40);self.wfile.flush();self.close_connection=True
            elif path=="cancel":
                time.sleep(0.6);self.wfile.write(b"x"*length)
            elif path!="large":self.wfile.write(b"x"*length)
        except (BrokenPipeError,ConnectionResetError,ssl.SSLError):pass

def run(exe):
    with tempfile.TemporaryDirectory() as tmp:
        p=pathlib.Path(tmp)
        def openssl(*args):
            subprocess.run(["openssl",*args],cwd=p,check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        for name in ("ca","other"):
            openssl("req","-x509","-newkey","rsa:2048","-nodes","-sha256","-days","2","-subj",f"/CN={name}",
                    "-addext","basicConstraints=critical,CA:TRUE","-addext","keyUsage=critical,keyCertSign,cRLSign",
                    "-keyout",name+".key","-out",name+".pem")
        def leaf(name,host,days):
            openssl("req","-newkey","rsa:2048","-nodes","-subj",f"/CN={host}","-keyout",name+".key","-out",name+".csr")
            (p/(name+".ext")).write_text(f"subjectAltName=DNS:{host}\nextendedKeyUsage=serverAuth\nbasicConstraints=CA:FALSE\n")
            openssl("x509","-req","-in",name+".csr","-CA","ca.pem","-CAkey","ca.key","-CAcreateserial",
                    "-out",name+".pem","-days",str(days),"-sha256","-extfile",name+".ext")
        leaf("good","localhost",2);leaf("wrong","not-localhost.invalid",2);leaf("expired","localhost",0)
        openssl("x509","-in","ca.pem","-outform","DER","-out","ca.der")
        # Build-time trust input must match the independent digest and
        # contain only complete PEM certificates or the legacy DER root.
        generator=pathlib.Path(__file__).resolve().parents[2]/"tools/gen_ra_root_header.py"
        bundle=p/"bundle.pem";bundle.write_bytes((p/"ca.pem").read_bytes()+(p/"other.pem").read_bytes())
        for ca in (p/"ca.der",bundle):
            digest=hashlib.sha256(ca.read_bytes()).hexdigest()
            subprocess.run([sys.executable,str(generator),str(ca),digest,str(p/"roots.h")],check=True)
            bad=subprocess.run([sys.executable,str(generator),str(ca),"0"*64,str(p/"bad.h")],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
            assert bad.returncode!=0
        malformed=p/"malformed.pem";malformed.write_bytes(bundle.read_bytes()+b"not a certificate")
        bad=subprocess.run([sys.executable,str(generator),str(malformed),hashlib.sha256(malformed.read_bytes()).hexdigest(),str(p/"bad.h")],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        assert bad.returncode!=0
        time.sleep(1.1)
        count=0
        def serve(cert,tests):
            nonlocal count
            server=Server(("127.0.0.1",0),Handler)
            server.hits=[]
            ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.minimum_version=ssl.TLSVersion.TLSv1_2
            ctx.load_cert_chain(p/(cert+".pem"),p/(cert+".key"))
            server.socket=ctx.wrap_socket(server.socket,server_side=True)
            thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
            try:
                for path,ca,status,n,mode,hit in tests:
                    before=len(server.hits)
                    subprocess.run([exe,f"https://localhost:{server.server_port}/{path}",str(p/ca),str(status),str(n),mode],check=True,timeout=8)
                    if hit is not None:assert len(server.hits)==before+hit,(path,server.hits[before:])
                    count+=1
                assert "/trap" not in server.hits
            finally:server.shutdown();server.server_close();thread.join()
        tests=[("ok","ca.pem",200,40,"normal",1),("ok","ca.der",200,40,"normal",1),
               ("empty","ca.pem",200,0,"normal",1),("chunked","ca.pem",200,8,"normal",1),
               ("exact","ca.pem",200,4*1024*1024,"normal",1),("large","ca.pem",-1,0,"normal",1),
               ("truncated","ca.pem",-2,0,"normal",1),("wronglength","ca.pem",-2,0,"normal",1),
               ("cancel","ca.pem",-1,0,"cancel",1),("ok","other.pem",-1,0,"normal",0)]
        tests += [(f"status{s}","ca.pem",s,40,"normal",1) for s in (401,429,503)]
        tests += [(f"redirect{s}","ca.pem",-1,0,"normal",1) for s in range(300,400)]
        tests += [("ok","ca.pem",200,40,"normal",1)]
        serve("good",tests)
        serve("wrong",[("ok","ca.pem",-1,0,"normal",0)])
        serve("expired",[("ok","ca.pem",-1,0,"normal",0)])
        print(f"Actual local HTTPS: {count} cases; redirects, trust, hostname, expiry, interruption, cancellation and limits passed")
if __name__=="__main__":
    run(str(pathlib.Path(sys.argv[1]).resolve()))
