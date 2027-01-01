#!/usr/bin/env python3
"""Run only the standalone ROM-free native probe in an offline Azahar core.
No game image, audio, video, achievement client, or account is required.
"""
import argparse
import ctypes as C
from pathlib import Path
import shutil
import tempfile

from ra_gba_reference import ENV, VIDEO, AUDIO, BATCH, POLL, INPUT, GameInfo, CoreInfo

class Variable(C.Structure):
    _fields_=[("key", C.c_char_p),("value", C.c_char_p)]

def run(core, executable, fixture, max_frames):
    with tempfile.TemporaryDirectory(prefix="ra-azahar-") as tmp:
        root=Path(tmp)
        sd=root/"Azahar/sdmc"
        sd.mkdir(parents=True)
        shutil.copyfile(fixture,sd/"ra-probe-input.bin")
        (sd/"ra-probe-input.bin").chmod(0o600)
        result=sd/"ra-probe-result.txt"
        directory=str(root).encode()
        opts={b"citra_graphics_api":b"Software",
              b"citra_use_virtual_sd":b"enabled",
              b"citra_use_libretro_save_path":b"LibRetro Default",
              b"citra_use_audio":b"disabled",
              b"citra_use_disk_shader_cache":b"disabled"}
        errors=[]
        shutdown=False
        def environment(cmd,data):
            nonlocal shutdown
            try:
                if cmd in (9,31):
                    C.cast(data,C.POINTER(C.c_char_p))[0]=directory
                    return True
                if cmd==15:
                    v=C.cast(data,C.POINTER(Variable)).contents
                    if v.key not in opts:return False
                    v.value=opts[v.key]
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
                    shutdown=True
                    return True
                # Ignore software pixel format and timing metadata; never
                # accept a hardware render context or expose network APIs.
                return cmd in (10,16,32,37,36|0x10000,42|0x10000)
            except Exception as exc:
                errors.append(str(exc))
                return False
        lib=C.CDLL(str(core.resolve()))
        ci=CoreInfo()
        lib.retro_get_system_info.argtypes=[C.POINTER(CoreInfo)]
        lib.retro_get_system_info(C.byref(ci))
        if ci.library_name!=b"Azahar" or not ci.need_fullpath:
            raise ValueError("expected Azahar libretro core")
        callbacks=[ENV(environment),VIDEO(lambda *_: None),AUDIO(lambda *_:None),
                   BATCH(lambda _,n:n),POLL(lambda:None),INPUT(lambda *_:0)]
        for name,cb in zip(["retro_set_environment","retro_set_video_refresh",
                            "retro_set_audio_sample","retro_set_audio_sample_batch",
                            "retro_set_input_poll","retro_set_input_state"],callbacks):
            fn=getattr(lib,name)
            fn.argtypes=[type(cb)]
            fn.restype=None
            fn(cb)
        for name in ("retro_init","retro_deinit","retro_run","retro_unload_game"):
            fn=getattr(lib,name);fn.argtypes=[];fn.restype=None
        lib.retro_load_game.argtypes=[C.POINTER(GameInfo)]
        lib.retro_load_game.restype=C.c_bool
        lib.retro_init()
        loaded=False
        try:
            info=GameInfo(str(executable.resolve()).encode(),None,0,None)
            loaded=lib.retro_load_game(C.byref(info))
            if not loaded:
                raise ValueError("Azahar refused the standalone homebrew probe")
            for _ in range(max_frames):
                if shutdown:
                    break
                if result.is_file():
                    tail=result.read_bytes().splitlines()
                    if tail and tail[-1].startswith((b"PASS ",b"FAIL ")):
                        break
                lib.retro_run()
                if errors:
                    raise ValueError(errors[0])
        finally:
            if loaded:lib.retro_unload_game()
            lib.retro_deinit()
        if not result.exists():
            found=list(root.rglob("ra-probe-result.txt"))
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
