#!/usr/bin/env python3
"""
scan_ptr.py <binary> <va_hex>
Find every 8-byte little-endian occurrence of <va_hex> in the binary.
Used to locate typeinfo struct + vtable by their name-string VA.
"""
import sys, struct
TEXT_VMADDR = 0x100000000
def main(path, va_hex):
    target = int(va_hex, 16)
    tbytes = struct.pack("<Q", target)
    with open(path, "rb") as f:
        data = f.read()
    hits = []
    off = 0
    while True:
        idx = data.find(tbytes, off)
        if idx < 0: break
        hits.append(idx); off = idx + 8
    print(f"searching for 0x{target:x} ({tbytes.hex()}) — {len(hits)} hits")
    for h in hits[:40]:
        va = TEXT_VMADDR + h   # approximation; valid for __TEXT-based data
        print(f"  file_off 0x{h:x}  ~va 0x{va:x}")
if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
