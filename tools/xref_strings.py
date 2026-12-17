#!/usr/bin/env python3
"""
xref_strings.py — find ADRP/ADD or ADR pairs that materialize the VA of an
anchor string (or any data VA), and walk back to the enclosing function
prologue. Emits JSON for offsets.json consumption.
"""
import sys, struct, array, json
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

ANCHORS = {
    # --- Luau VM core (ldebug.cpp / ldo.cpp / lvm.cpp) ---
    "luaD_yield_err":           b"attempt to yield across metamethod/C-call boundary\x00",
    "luaG_concat_err":          b"attempt to concatenate %s with %s\x00",
    "luaG_arith_err":           b"attempt to perform arithmetic (%s) on %s\x00",
    "luaG_index_err":           b"attempt to index %s with %s\x00",
    "luaG_namecall_err":        b"attempt to call missing method '%s' of %s\x00",
    "luaG_vector_err":          b"attempt to index vector with '%s'\x00",
    "luaD_cstack_overflow":     b"C stack overflow\x00",
    "lua_stack_overflow":       b"stack overflow (too many arguments)\x00",
    "lua_fn_or_thread":         b"function or thread expected\x00",
    # --- Luau base lib (lbaselib.cpp) ---
    "luaB_setfenv_err":         b"'setfenv' cannot change environment of given object\x00",
    # --- Luau opcode / VM dispatch ---
    "lvm_fallback_opcodes":     b"FALLBACK_GETGLOBAL\x00",
    # --- Roblox engine ---
    "taskscheduler_job_log":    b"TaskScheduler::Job: \x00",
    "datamodel_savehelper":     b"DataModel::saveHelper\x00",
    "datamodel_loading":        b"DataModel Loading %s\x00",
    "launch_plugin_coroutine":  b"[FLog::PluginLoadingEnhanced] Plugin '{}' script '{}' being passed to launchPluginCoroutineFromSource\x00",
    "fflag_loadstring_name":    b"LoadStringEnabled\x00",
    # Roblox loadstring wrapper
    "loadstring_not_avail_rbx": b"loadstring() is not available in RobloxScript context.\x00",
    "loadstring_not_avail":     b"loadstring() is not available\x00",
    "loadstring_name":          b"loadstring\x00",
    "robloxScript_require":     b"Attempted to call require with invalid argument(s).\x00",
    "robloxScript_loadmodule":  b"Attempted to call loadmodule with invalid argument(s).\x00",
    # --- RTTI typeinfo names (Itanium-mangled) → class vtables ---
    "typeinfo_ScriptContext":   b"N3RBX13ScriptContextE\x00",
    "typeinfo_TSSettings":      b"N3RBX21TaskSchedulerSettingsE\x00",
    # luau_load internal errors — resolves luau_load entry
    "luau_load_ver_mismatch":   b"%s: bytecode version mismatch (expected [%d..%d], got %d)\x00",
    "luau_load_type_mismatch":  b"%s: bytecode type version mismatch (expected [%d..%d], got %d)\x00",
    "luau_load_read_beyond":    b"read beyond end of data\x00",
    # Luau compiler RTTI
    "typeinfo_BytecodeBuilder": b"N4Luau15BytecodeBuilderE\x00",
}

TEXT_VMADDR = 0x100000000
TEXT_FILEOFF = 0
CODE_SEC_VMADDR = 0x1000021c0
CODE_SEC_SIZE  = 0x5396594

def find_all(data, needle):
    off = 0; out = []
    while True:
        idx = data.find(needle, off)
        if idx < 0: break
        out.append(idx); off = idx + 1
    return out

def is_adrp(w):    return (w & 0x9F000000) == 0x90000000
def is_adr(w):     return (w & 0x9F000000) == 0x10000000
def is_add_imm_64(w): return (w & 0xFF800000) == 0x91000000
def is_ldr_imm_u64(w):
    # LDR (immediate, unsigned offset, 64-bit): 1111 1001 01 imm12 Rn Rt
    return (w & 0xFFC00000) == 0xF9400000

def adrp_imm(w, pc):
    immlo = (w >> 29) & 0x3
    immhi = (w >> 5) & 0x7FFFF
    imm = (immhi << 2) | immlo
    if imm & (1 << 20): imm -= (1 << 21)
    return (pc & ~0xFFF) + (imm << 12), w & 0x1F

def add_imm_fields(w):
    rd = w & 0x1F
    rn = (w >> 5) & 0x1F
    imm12 = (w >> 10) & 0xFFF
    sh = (w >> 22) & 1
    if sh: imm12 <<= 12
    return rd, rn, imm12

def ldr_imm_fields(w):
    rt = w & 0x1F
    rn = (w >> 5) & 0x1F
    imm12 = (w >> 10) & 0xFFF
    return rt, rn, imm12 * 8  # 64-bit scale

def is_prologue_stp_x29_x30(w):
    return (w & 0xFFC00000) == 0xA9800000 and (w & 0x1F) == 29 and ((w>>10)&0x1F) == 30 and ((w>>5)&0x1F) == 31
def is_sub_sp_sp(w):
    return (w & 0xFF800000) == 0xD1000000 and (w & 0x1F) == 31 and ((w>>5)&0x1F) == 31

def find_prologue(arr, i_hit):
    for step in range(i_hit, max(0, i_hit-2048), -1):
        w = arr[step]
        if is_prologue_stp_x29_x30(w) or is_sub_sp_sp(w):
            return step
    return None

def scan_pair_adrp_add(arr, target_va):
    """Find ADRP/ADD pairs that compute `target_va`."""
    out = []
    target_page = target_va & ~0xFFF
    for i, w in enumerate(arr):
        if is_adrp(w):
            page_va = CODE_SEC_VMADDR + i*4
            tgt, rd = adrp_imm(w, page_va)
            if tgt == target_page and i+1 < len(arr):
                w2 = arr[i+1]
                if is_add_imm_64(w2):
                    rd2, rn2, imm = add_imm_fields(w2)
                    if rn2 == rd and (tgt + imm) == target_va:
                        out.append(i)
    return out

def scan_pair_adrp_ldr(arr, target_va):
    """Find ADRP/LDR(imm) pairs that load from `target_va` — used for global pointer loads."""
    out = []
    target_page = target_va & ~0xFFF
    for i, w in enumerate(arr):
        if is_adrp(w):
            page_va = CODE_SEC_VMADDR + i*4
            tgt, rd = adrp_imm(w, page_va)
            if tgt == target_page and i+1 < len(arr):
                w2 = arr[i+1]
                if is_ldr_imm_u64(w2):
                    rt2, rn2, off = ldr_imm_fields(w2)
                    if rn2 == rd and (tgt + off) == target_va:
                        out.append(i)
    return out

def main(path):
    with open(path, "rb") as f:
        data = f.read()
    code_off_in_file = CODE_SEC_VMADDR - TEXT_VMADDR + TEXT_FILEOFF
    code_bytes = data[code_off_in_file: code_off_in_file + CODE_SEC_SIZE]
    arr = array.array("I"); arr.frombytes(code_bytes)
    print(f"__TEXT.__text 0x{CODE_SEC_VMADDR:x}..0x{CODE_SEC_VMADDR+CODE_SEC_SIZE:x}  ({len(arr):,} instructions)\n")

    hits = {}
    for name, needle in ANCHORS.items():
        occs = find_all(data, needle)
        if not occs:
            print(f"[miss] {name}")
            continue
        for occ in occs[:1]:
            va = TEXT_VMADDR + occ
            matched = scan_pair_adrp_add(arr, va)
            if not matched:
                print(f"[no-xref] {name} va=0x{va:x} (occ {len(occs)})")
                continue
            for mi in matched[:2]:
                adrp_va = CODE_SEC_VMADDR + mi*4
                proto_i = find_prologue(arr, mi)
                func_va = CODE_SEC_VMADDR + proto_i*4 if proto_i is not None else adrp_va
                func_off = func_va - TEXT_VMADDR
                hits.setdefault(name, []).append({
                    "string_va": f"0x{va:x}",
                    "adrp_va":   f"0x{adrp_va:x}",
                    "func_va":   f"0x{func_va:x}",
                    "func_file_off": f"0x{func_off:x}",
                })
                print(f"[hit] {name:30s} str@0x{va:09x} adrp@0x{adrp_va:09x} fn@0x{func_va:09x}")

    out = {"__TEXT.base": "0x100000000",
           "__TEXT.text":  "0x1000021c0",
           "__TEXT.size":  "0x5396594",
           "anchors": hits}
    with open("/Users/lollygags/Desktop/secretsauce/macxcutor/offsets/anchors_raw.json", "w") as f:
        json.dump(out, f, indent=2)
    print(f"\nwrote {sum(len(v) for v in hits.values())} xref entries covering {len(hits)} anchors")

if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv)>1 else "/Applications/Roblox.app/Contents/MacOS/RobloxPlayer")
