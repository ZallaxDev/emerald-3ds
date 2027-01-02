#!/usr/bin/env python3
"""Build a code-only, offline 3DS benchmark; no game data or credentials.

The baseline revision must be a compatible predecessor of the current RA
memory/preview implementation. Only two C sources are read from that revision.
No downloads are performed; supply an installed SDK and pinned rcheevos checkout.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rcheevos",type=Path,required=True)
    parser.add_argument("--baseline-ref",required=True)
    parser.add_argument("--monocypher",type=Path,help="Optional pinned Monocypher checkout for synthetic RNG/storage validation")
    parser.add_argument("--v3",action="store_true",help="Compare requested normal and fast CPU modes; include vault and optional TLS smoke")
    parser.add_argument("--tls-roots",type=Path,help="Header of independently verified public CA DER roots for opt-in TLS HEAD smoke")
    parser.add_argument("--source-repo",type=Path,help="Git checkout for baseline source; defaults to project root")
    parser.add_argument("--devkitpro",type=Path,default=Path(os.environ.get("DEVKITPRO","/opt/devkitpro")))
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    if args.v3 and not args.monocypher:
        parser.error("--v3 requires --monocypher")
    if args.tls_roots and (not args.v3 or not args.tls_roots.is_file()):
        parser.error("--tls-roots requires --v3 and a verified generated header")
    root=Path(__file__).resolve().parents[1]
    port=root/"3ds_port"
    rc=args.rcheevos.resolve()
    sdk=args.devkitpro.resolve()
    out=args.out.resolve()
    cc=sdk/"devkitARM/bin/arm-none-eabi-gcc"
    tool=sdk/"tools/bin/3dsxtool"
    flags=["-march=armv6k","-mtune=mpcore","-mfloat-abi=hard","-mtp=soft",
           "-O2","-g","-std=gnu99","-D__3DS__","-DRC_NO_THREADS",
           "-I"+str(port/"include"),"-I"+str(root/"tools"),"-I"+str(rc/"include"),
           "-I"+str(rc/"src/rcheevos"),"-I"+str(sdk/"libctru/include")]
    if args.v3:
        flags += ["-DRA_BENCH_V3=1","-DRA_BENCH_FRAMES=300"]
    symbols=set()
    for name in ("3ds_ra_memory.h","3ds_ra_preview.h"):
        symbols.update(re.findall(r"\b(CtrRa(?:Memory|Preview)_[A-Za-z0-9_]+)\s*\(",
                                  (port/"include"/name).read_text()))
    rename=["-D"+n+"=Baseline"+n for n in sorted(symbols)]
    sources=[rc/"src"/n for n in ("rc_client.c","rc_compat.c","rc_util.c",
                                  "rc_version.c","rhash/md5.c")]
    sources += sorted(p for p in (rc/"src/rcheevos").glob("*.c") if p.name!="rc_validate.c")
    sources += sorted((rc/"src/rapi").glob("*.c"))
    out.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="ra-hardware-") as tmp:
        work=Path(tmp)
        objects=[]
        def compile_one(src, name, extra=(), before=()):
            obj=work/(name+".o")
            subprocess.run([str(cc),*before,*flags,*extra,"-c",str(src),"-o",str(obj)],check=True)
            objects.append(obj)
        for i,src in enumerate(sources):
            compile_one(src,f"rc-{i}")
        for name in ("3ds_ra_memory.c","3ds_ra_preview.c"):
            baseline=work/("baseline-"+name)
            baseline.write_bytes(subprocess.check_output(["git","show",
                f"{args.baseline_ref}:3ds_port/src/{name}"],cwd=args.source_repo or root))
            compile_one(baseline,"baseline-"+name,rename)
            compile_one(port/"src"/name,"optimized-"+name)
        variant=root/"tools/ra_hardware_benchmark_variant.c"
        compile_one(variant,"baseline-bench",[*rename,"-DRA_BENCH_ENTRY=RaBenchBaseline"])
        compile_one(variant,"optimized-bench",["-DRA_BENCH_ENTRY=RaBenchOptimized"])
        if args.monocypher:
            mono=args.monocypher.resolve()/ "src"
            if not (mono/"monocypher.c").is_file():
                parser.error("--monocypher must contain src/monocypher.c")
            strict=["-Wall","-Wextra","-Werror"]
            compile_one(mono/"monocypher.c","monocypher",["-I"+str(mono)])
            compile_one(port/"src/3ds_ra_vault.c","vault",["-I"+str(mono),*strict])
            compile_one(port/"src/3ds_save_io.c","save-io",strict,
                        ["-I"+str(root/"tools/ra_hardware_vault_stub")])
            compile_one(root/"tools/ra_hardware_vault.c","hardware-vault",["-I"+str(mono),*strict])
        main_flags=["-DRA_BENCH_VAULT=1"] if args.monocypher else []
        if args.tls_roots:
            (work/"ra_tls_roots.h").write_bytes(args.tls_roots.read_bytes())
            main_flags += ["-DRA_BENCH_TLS=1"]
            compile_one(root/"tools/ra_hardware_tls.c","hardware-tls",
                        ["-I"+str(work),"-Wall","-Wextra","-Werror"])
        compile_one(root/"tools/ra_hardware_benchmark.c","main",main_flags)
        elf=work/"ra-hardware.elf"
        subprocess.run([str(cc),*flags,"-specs=3dsx.specs",*[str(p) for p in objects],
            "-L"+str(sdk/"libctru/lib"),"-lctru","-lm","-o",str(elf)],check=True)
        subprocess.run([str(tool),str(elf),str(out)],check=True)
    print(f"Built offline benchmark: {out.name} ({out.stat().st_size} bytes)")


if __name__=="__main__":
    main()

