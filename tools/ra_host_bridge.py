"""Host smoke of production C bridge using actual reference RAM and synthetic
relocated native allocations. No native gameplay claim and no memory dump.
"""
import ctypes as C
import json
import re
from pathlib import Path

from ra_checkpoint_compare import DYNAMIC, MINIGAMES, fingerprint, flatten, guest, compare, validate_pointer

# Selected checked ranges from the native adapter. Their values are copied
# from a live original checkpoint into a disposable host fixture.
SPANS = {
    "gSaveblock1": [(0,4),(4,8),(0x234,1),(0x238,600),(0x490,4),(0x494,2),
                    (0x496,2),(0x1270,0x12c),(0x139c,0x200),(0x159c,4)],
    "gSaveblock2": [(0x08,1),(0x0a,4),(0x28,0x34),(0x5c,0x34),(0xac,4),
                    (0xca8,1),(0xcb2,2),(0xcdc,4),(0xce0,2),(0xd00,2),
                    (0xd0c,2),(0xdc8,2),(0xdda,2),(0xde2,2),(0xe04,2),
                    (0xe1a,2),(0xe6a,2),(0xeb8,2)],
    "gPokemonStorage": [(0,1),(4,14*30*80)],
}

class Region(C.Structure):
    _fields_ = [("address",C.c_uint32),("size",C.c_uint32),("bytes",C.c_void_p)]

class Map(C.Structure):
    _fields_ = [("regions",Region*128),("count",C.c_size_t),("valid",C.c_bool),
                ("minigameProjectionEnabled",C.c_bool),("slotActive",C.c_bool),
                ("blenderActive",C.c_bool),("slotState",C.c_uint8),
                ("slotPayout",C.c_uint8*2),("blenderEndState",C.c_uint8),
                ("blenderPlayers",C.c_uint8*2)]


def note_probes(path):
    """Read documented SaveBlock1 relative offsets, never achievement logic.
    Widthless notes are single-byte probes, not a claim about actual operand
    widths; explicit byte/bit sizes are honored. Ignore other note types."""
    if path.stat().st_size > 4 * 1024 * 1024:
        raise ValueError("oversized code-note response")
    data = json.loads(path.read_text())
    if data.get("Success") is not True:
        raise ValueError("invalid public code notes")
    result = set()
    for note in data.get("CodeNotes", []):
        first = note["Note"].splitlines()[0].strip()
        if not first.lower().startswith("[offset]"):
            continue
        offset = int(note["Address"], 16) - 0x8000
        # The notes use the low 24 bits of the SaveBlock1 pointer plus a
        # flattened-address offset (0x8000 denotes the block start).
        if not -0x1000 <= offset < 0x3D88:
            continue
        m = re.search(r"\[(\d+)[ -]?(bit|byte)s?\b", first, re.I)
        width = 1 if not m else ((int(m[1])+7)//8 if m[2].lower()=="bit" else int(m[1]))
        if 1 <= width <= 1024:
            result.add((offset,width))
    return sorted(result)


def exercise(reference, symbols, library: Path, direct_reads=(), probes=(), native_cases=None):
    lib = C.CDLL(str(library.resolve()))
    lib.RaHostBridge_Size.argtypes, lib.RaHostBridge_Size.restype = [], C.c_size_t
    if lib.RaHostBridge_Size() != C.sizeof(Map):
        raise ValueError("host bridge ABI mismatch")
    pmap = C.POINTER(Map)
    def signature(name, types, result):
        fn = getattr(lib,name)
        fn.argtypes, fn.restype = types, result
        return fn
    init = signature("CtrRaMemory_Init", [pmap],None)
    add = signature("CtrRaMemory_Add",[pmap,C.c_uint32,C.c_void_p,C.c_uint32],C.c_bool)
    ptr = signature("CtrRaMemory_GuestPointer",[C.c_uint32,C.c_uint32,C.c_size_t,C.c_size_t,
                    C.c_uint32,C.c_void_p],C.c_bool)
    mini = signature("CtrRaMemory_AddMinigames",[pmap,C.c_bool,C.c_uint8,C.c_uint16,
                     C.c_bool,C.c_uint8,C.c_uint16],C.c_bool)
    digest = signature("CtrRaMemory_Fingerprint",[pmap,C.c_uint32,C.c_uint32,
                       C.POINTER(C.c_uint64)],C.c_bool)
    read = signature("CtrRaMemory_Read",[pmap,C.c_uint32,C.c_void_p,C.c_uint32],C.c_uint32)
    skip = {x[0] for x in DYNAMIC} | {x[1] for x in DYNAMIC}
    reports = []
    for shift in (0,124):
        memory = Map()
        init(C.byref(memory))
        buffers = []
        native_ptrs = []
        for allocation, pointer, block in DYNAMIC:
            base,alloc_size = symbols[allocation]
            paddr,plen = symbols[pointer]
            original = int.from_bytes(reference.read(paddr,plen),"little")
            validate_pointer(symbols,allocation,block,original)
            native = C.create_string_buffer(alloc_size)
            buffers.append(native)
            live = C.addressof(native)+shift
            for off,n in SPANS[allocation]:
                C.memmove(live+off,reference.read(original+off,n),n)
            translated = (C.c_uint8*4)()
            buffers.append(translated)
            if not ptr(base,block,C.addressof(native),live,alloc_size,translated):
                raise ValueError("bridge rejected relocated fixture")
            g = int.from_bytes(bytes(translated),"little")
            native_ptrs.append(g)
            if not add(C.byref(memory),paddr,translated,4):
                raise ValueError("bridge rejected pointer slot")
            for off,n in SPANS[allocation]:
                if not add(C.byref(memory),g+off,live+off,n):
                    raise ValueError("bridge rejected field")
        for name,(addr,n) in symbols.items():
            if name in skip:
                continue
            b = C.create_string_buffer(reference.read(addr,n))
            buffers.append(b)
            if not add(C.byref(memory),addr,b,n):
                raise ValueError("bridge rejected fixed field")
        if not mini(C.byref(memory),False,0,0,False,0,0):
            raise ValueError("bridge rejected inactive minigame projection")
        regs = []
        for i in range(memory.count):
            r = memory.regions[i]
            h = C.c_uint64()
            if not digest(C.byref(memory),r.address,r.size,C.byref(h)):
                raise ValueError("bridge digest failed")
            regs.append((r.address,r.size,h.value))
        # Make sure a known gap cannot be filled by adjacent reads.
        bad = (C.c_uint8*8)(*([0xa5]*8))
        if read(C.byref(memory),0xADE1,bad,1) or bytes(bad) != b"\xa5"*8:
            raise ValueError("bridge returned an unmapped heap byte")
        # Replay every supplied official direct operand; original pointer
        # results are normalized to the relocated fixture and inactive
        # semantic projections are tested explicitly, not compared to junk.
        direct_count = 0
        expected_reads = []
        for addr, n in direct_reads:
            b = (C.c_uint8*n)()
            if read(C.byref(memory),addr,b,n) != n:
                raise ValueError(f"direct operand unsupported: 0x{addr:x}+{n}")
            for i, (_, name, _) in enumerate(DYNAMIC):
                paddr, plen = symbols[name]
                flat = flatten(paddr,plen)
                if flat <= addr and addr+n <= flat+plen:
                    expected = native_ptrs[i].to_bytes(4,"little")[addr-flat:addr-flat+n]
                    break
            else:
                if addr in MINIGAMES and n == MINIGAMES[addr][1]:
                    expected = bytes(n)
                else:
                    expected = reference.read(guest(addr,n),n)
            if bytes(b) != expected:
                raise ValueError(f"direct operand mismatch: 0x{addr:x}+{n}")
            direct_count += 1
            expected_reads.append((addr, n, fingerprint(expected)))
        # Indirect code-note probes exercise documented pointer arithmetic
        # with a real GBA checkpoint, not the 194 achievements' actual
        # condition programs. Uncovered notes are counted, not fabricated.
        original_save1 = int.from_bytes(reference.read(symbols["gSaveBlock1Ptr"][0],4),"little")
        native_save1 = flatten(native_ptrs[0],1)
        probe_checks = 0
        for offset,n in probes:
            addr = native_save1 + offset
            b = (C.c_uint8*n)(*([0xa5]*n))
            count = read(C.byref(memory),addr,b,n)
            if not count:
                if bytes(b) != b"\xa5"*n:
                    raise ValueError("incomplete indirect note read altered buffer")
                continue
            if count != n or bytes(b) != reference.read(original_save1+offset,n):
                raise ValueError("documented indirect reference mismatch")
            probe_checks += 1
            expected_reads.append((addr, n, fingerprint(bytes(b))))
        report = compare(reference,symbols,("host-fixture","other",tuple(native_ptrs),regs))
        if report["mismatched"]:
            raise ValueError("reference-backed host bridge mismatch")
        if native_cases is not None:
            # Private, ephemeral selected RAM vectors for the standalone ARM
            # self-test. No ROM bytes, no full memory/save dump, no publishing.
            fixture_regions = []
            for i in range(memory.count):
                r = memory.regions[i]
                if r.address not in MINIGAMES:
                    fixture_regions.append((guest(r.address, r.size),
                                            C.string_at(r.bytes, r.size)))
            native_cases.append((shift, fixture_regions,
                                 expected_reads + [(a,n,h) for a,n,h in regs]))
        reports.append({"synthetic_relocation":shift,"matched":report["matched"],
                        "logical_pointer_slots":report["pointer_slots_verified"],
                        "inactive_skipped":report["inactive_minigame_skipped"],
                        "official_direct_reads":direct_count,
                        "indirect_note_probes":probe_checks,"indirect_notes_not_in_fixture":len(probes)-probe_checks})
    return reports
