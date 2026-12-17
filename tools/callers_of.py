#!/usr/bin/env python3
"""
callers_of.py <binary> <target_va_hex>
Scan __TEXT.__text for BL instructions whose resolved target equals target_va.
Report each caller's VA and walk back to its prologue.
"""
import sys, struct, array
TEXT_VMADDR = 0x100000000
CODE_SEC_VMADDR = 0x1000021c0
CODE_SEC_SIZE  = 0x5396594  # approx; recomputed below when needed

def is_bl(w): return (w & 0xFC000000) == 0x94000000
def bl_target(w, pc):
    imm26 = w & 0x03FFFFFF
    if imm26 & (1<<25): imm26 |= ~0x03FFFFFF
    return pc + ((imm26 & 0xFFFFFFFF) << 2 if imm26 >= 0 else ((imm26 << 2) & 0xFFFFFFFF | ~0xFFFFFFFF))
def bl_target_signed(w, pc):
    imm = w & 0x03FFFFFF
    if imm & (1<<25): imm -= (1<<26)
    return pc + (imm << 2)
def is_prologue_stp_x29_x30(w):
    return (w & 0xFFC00000) == 0xA9800000 and (w & 0x1F) == 29 and ((w>>10)&0x1F) == 30 and ((w>>5)&0x1F) == 31
def is_sub_sp_sp(w):
    return (w & 0xFF800000) == 0xD1000000 and (w & 0x1F) == 31 and ((w>>5)&0x1F) == 31

def main(path, va_hex, limit=20):
    target = int(va_hex, 16)
    with open(path, "rb") as f:
        data = f.read()
    code_off = CODE_SEC_VMADDR - TEXT_VMADDR
    arr = array.array("I"); arr.frombytes(data[code_off:code_off + CODE_SEC_SIZE])
    hits = []
    for i, w in enumerate(arr):
        if is_bl(w):
            pc = CODE_SEC_VMADDR + i*4
            tgt = bl_target_signed(w, pc)
            if tgt == target:
                hits.append((pc, i))
    print(f"{len(hits)} BL callers of 0x{target:x}")
    for pc, i in hits[:int(limit)]:
        # walk back
        proto = None
        for step in range(i, max(0,i-2048), -1):
            if is_prologue_stp_x29_x30(arr[step]) or is_sub_sp_sp(arr[step]):
                proto = step; break
        fn_va = CODE_SEC_VMADDR + proto*4 if proto else pc
        print(f"  bl@0x{pc:x}  fn@0x{fn_va:x}")

if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv)>3 else 20)
