#!/usr/bin/env python3
"""Run a supplied standalone native probe in isolated Azahar storage.
No game image, audio/video output, achievement client or account required.
The session class also supports an already-authorized diagnostic game.
"""
import argparse
import ctypes as C
from pathlib import Path
import shutil
import tempfile
from ra_gba_reference import ENV, VIDEO, AUDIO, BATCH, POLL, INPUT, GameInfo, CoreInfo, BUTTONS

class Variable(C.Structure):
    _fields_=[("key", C.c_char_p),("value", C.c_char_p)]

class AzaharSession:
    def __init__(self,core):
        self.temp=tempfile.TemporaryDirectory(prefix="ra-azahar-")
        self.root=Path(self.temp.name)
        self.sd=self.root/"Azahar/sdmc"
        self.sd.mkdir(parents=True)
        self.directory=str(self.root).encode()
        self.opts={b"citra_graphics_api":b"Software",
                   b"citra_use_virtual_sd":b"enabled",
                   b"citra_use_libretro_save_path":b"LibRetro Default",
                   b"citra_use_disk_shader_cache":b"disabled"}
        self.errors=[]
        self.shutdown=False
        self.keys=set()
        self.frames=0
        self.loaded=False
        self.initialized=False
        try:
            self.lib=C.CDLL(str(core.resolve()))
            ci=CoreInfo()
            self.lib.retro_get_system_info.argtypes=[C.POINTER(CoreInfo)]
            self.lib.retro_get_system_info(C.byref(ci))
            if ci.library_name!=b"Azahar" or not ci.need_fullpath:
                raise ValueError("expected Azahar libretro core")
            self.callbacks=[ENV(self.environment),VIDEO(lambda *_: None),AUDIO(lambda *_:None),
                            BATCH(lambda _,n:n),POLL(lambda:None),INPUT(self.input)]
            for name,cb in zip(["retro_set_environment","retro_set_video_refresh",
                                "retro_set_audio_sample","retro_set_audio_sample_batch",
                                "retro_set_input_poll","retro_set_input_state"],self.callbacks):
                fn=getattr(self.lib,name)
                fn.argtypes=[type(cb)]
                fn.restype=None
                fn(cb)
            for name in ("retro_init","retro_deinit","retro_run","retro_unload_game"):
                fn=getattr(self.lib,name);fn.argtypes=[];fn.restype=None
            self.lib.retro_load_game.argtypes=[C.POINTER(GameInfo)]
            self.lib.retro_load_game.restype=C.c_bool
            self.lib.retro_init()
            self.initialized=True
        except BaseException:
            self.close()
            raise

    def environment(self,cmd,data):
        try:
            if cmd in (9,31):
                C.cast(data,C.POINTER(C.c_char_p))[0]=self.directory
                return True
            if cmd==15:
                v=C.cast(data,C.POINTER(Variable)).contents
                if v.key not in self.opts:return False
                v.value=self.opts[v.key]
                return True
            if cmd in (3,17):
                C.cast(data,C.POINTER(C.c_bool))[0]=False
                return True
            if cmd==52:
                C.cast(data,C.POINTER(C.c_uint))[0]=0
                return True
            if cmd==(47|0x10000):
                C.cast(data,C.POINTER(C.c_uint))[0]=0
                return True
            if cmd==7:
                self.shutdown=True
                return True
            return cmd in (10,16,32,37,36|0x10000,42|0x10000)
        except Exception as exc:
            self.errors.append(str(exc))
            return False

    def input(self,port,device,index,button):
        if port or device!=1 or index:return 0
        if button==256:return sum(1<<b for b in self.keys)
        return int(button in self.keys)

    def load(self,executable):
        if self.loaded:raise ValueError("only one game per isolated session")
        info=GameInfo(str(executable.resolve()).encode(),None,0,None)
        self.loaded=self.lib.retro_load_game(C.byref(info))
        if not self.loaded:raise ValueError("Azahar refused the supplied 3DSX")

    def step(self,frames,buttons=()):
        if not self.loaded or not 1<=frames<=60000:raise ValueError("invalid native step")
        self.keys={BUTTONS[b] for b in buttons}
        try:
            for _ in range(frames):
                if self.shutdown:break
                self.lib.retro_run()
                self.frames+=1
                if self.errors:raise ValueError(self.errors[0])
        finally:
            self.keys.clear()

    def close(self):
        if self.loaded:
            self.lib.retro_unload_game()
            self.loaded=False
        if self.initialized:
            self.lib.retro_deinit()
            self.initialized=False
        self.temp.cleanup()

    def __enter__(self):
        return self

    def __exit__(self,*_):
        self.close()


def run(core,executable,fixture,max_frames):
    with AzaharSession(core) as session:
        shutil.copyfile(fixture,session.sd/"ra-probe-input.bin")
        (session.sd/"ra-probe-input.bin").chmod(0o600)
        result=session.sd/"ra-probe-result.txt"
        session.load(executable)
        for _ in range(max_frames):
            if session.shutdown:break
            if result.is_file():
                tail=result.read_bytes().splitlines()
                if tail and tail[-1].startswith((b"PASS ",b"FAIL ")):
                    break
            session.step(1)
        if not result.exists():
            found=list(session.root.rglob("ra-probe-result.txt"))
            if len(found)==1:result=found[0]
            else:raise ValueError("native app did not produce a result")
        text=result.read_text(encoding="ascii")
        print(text,end="")
        if not text.startswith("PASS ") or "pointer_bits=32" not in text:
            raise ValueError("native probe did not pass on ARM32")
        return text

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--core",type=Path,required=True)
    p.add_argument("--probe",type=Path,required=True)
    p.add_argument("--fixture",type=Path,required=True)
    p.add_argument("--max-frames",type=int,default=600)
    args=p.parse_args()
    if not 1<=args.max_frames<=3600: p.error("invalid frame limit")
    run(args.core,args.probe,args.fixture,args.max_frames)
