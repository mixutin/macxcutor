#!/usr/bin/env python3
"""
disasm_fn.py <binary> <va_hex> [count=40]
Disassemble `count` instructions starting at the given VA in the binary.
VA relative to the on-disk __TEXT at 0x100000000.
"""
import sys, struct
from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM

TEXT_VMADDR = 0x100000000

def main(path, va_hex, count=40):
    va = int(va_hex, 16)
    file_off = va - TEXT_VMADDR
    count = int(count)
    with open(path, "rb") as f:
        f.seek(file_off)
        data = f.read(count*4)
    md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    for ins in md.disasm(data, va):
        print(f"0x{ins.address:09x}: {ins.mnemonic:<8} {ins.op_str}")

if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv)>3 else 40)
