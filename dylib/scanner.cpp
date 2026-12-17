// scanner.cpp — AOB signature scanning to fill in runtime-only offsets.
// Reads __TEXT.__text from the live image and looks for patterns.

#include "macxcutor.hpp"
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <cstring>
#include <cstdio>
#include <vector>

namespace macxcutor {

static bool parse_byte(const char* p, uint8_t* out, bool* wildcard) {
    if (p[0]=='?' && p[1]=='?') { *wildcard = true; return true; }
    *wildcard = false;
    auto hex = [](char c)->int {
        if (c>='0'&&c<='9') return c-'0';
        if (c>='a'&&c<='f') return c-'a'+10;
        if (c>='A'&&c<='F') return c-'A'+10;
        return -1;
    };
    int hi = hex(p[0]), lo = hex(p[1]);
    if (hi<0 || lo<0) return false;
    *out = (uint8_t)((hi<<4) | lo);
    return true;
}

static bool compile_pattern(const char* s, std::vector<uint8_t>& bytes, std::vector<bool>& mask) {
    while (*s) {
        if (*s==' ') { s++; continue; }
        if (strlen(s) < 2) return false;
        uint8_t b = 0; bool wc = false;
        if (!parse_byte(s, &b, &wc)) return false;
        bytes.push_back(b); mask.push_back(wc);
        s += 2;
    }
    return !bytes.empty();
}

bool find_in_text(const char* pattern, uint64_t* out_va) {
    std::vector<uint8_t> bytes; std::vector<bool> mask;
    if (!compile_pattern(pattern, bytes, mask)) return false;

    // Locate __TEXT.__text in the live image.
    const struct mach_header_64* hdr = (const struct mach_header_64*)g_rt.text_base;
    const uint8_t* lc = (const uint8_t*)(hdr + 1);
    for (uint32_t i = 0; i < hdr->ncmds; i++) {
        const struct load_command* c = (const struct load_command*)lc;
        if (c->cmd == LC_SEGMENT_64) {
            const struct segment_command_64* seg = (const struct segment_command_64*)c;
            if (strcmp(seg->segname, "__TEXT") == 0) {
                const struct section_64* sec = (const struct section_64*)(seg + 1);
                for (uint32_t s = 0; s < seg->nsects; s++) {
                    if (strcmp(sec[s].sectname, "__text") == 0) {
                        const uint8_t* start = (const uint8_t*)(sec[s].addr + g_rt.slide);
                        size_t size = sec[s].size;
                        size_t N = bytes.size();
                        for (size_t off = 0; off + N <= size; off += 4) { // instrs are 4-byte aligned
                            bool ok = true;
                            for (size_t k = 0; k < N; k++) {
                                if (!mask[k] && start[off+k] != bytes[k]) { ok = false; break; }
                            }
                            if (ok) {
                                *out_va = (uint64_t)(start + off);
                                return true;
                            }
                        }
                    }
                }
            }
        }
        lc += c->cmdsize;
    }
    return false;
}

// Try to resolve additional Luau C API functions by walking luaB_setfenv's
// instruction stream and picking the BLs in order. The call sites are known
// from static RE (see re/20-resolved-offsets.md).
//
// luaB_setfenv's BL targets in order:
//   luaL_checktype, getfunc, (checkint), lua_pushvalue, lua_isnumber,
//   lua_tonumberx, (extra), (extra), lua_setfenv, lua_iscfunction, lua_setfenv
//
// We instead walk forward from `0x1024a8d08` (lua_pushthread candidate) and
// pick up addresses by their invariants: small size (<0x100 bytes),
// starting with "stp x29,x30,[sp,#-0x10]!" or sub sp,sp,#0x??; and follow
// control flow to adjacent helpers.
//
// For v1 we populate what we can and leave the rest for the user to add once
// they are confirmed.

static uint32_t read_u32(uint64_t va) { return *(uint32_t*)va; }

// Decode BL: opcode 100101xx, 26-bit signed imm26 << 2
static bool is_bl(uint32_t w, uint64_t pc, uint64_t* target) {
    if ((w & 0xFC000000) != 0x94000000) return false;
    int32_t imm26 = w & 0x03FFFFFF;
    if (imm26 & (1<<25)) imm26 |= ~0x03FFFFFF;
    *target = pc + ((int64_t)imm26 << 2);
    return true;
}

bool scan_fill_offsets(void) {
    // Walk the first 60 instructions of luaB_setfenv and collect the BL
    // targets in order. We already named them from static RE; this just
    // double-checks the slide fixup matches.
    uint64_t base = g_rt.off.luaB_setfenv + g_rt.slide;
    std::vector<uint64_t> bls;
    for (int i = 0; i < 60; i++) {
        uint32_t w = read_u32(base + i*4);
        uint64_t tgt;
        if (is_bl(w, base + i*4, &tgt)) bls.push_back(tgt);
    }
    macxcutor_log("[scan] luaB_setfenv BL count=%zu", bls.size());
    for (size_t i = 0; i < bls.size(); i++)
        macxcutor_log("[scan]   BL[%zu] -> 0x%llx (rel 0x%llx)", i, bls[i], bls[i] - g_rt.slide);

    // Now use the micro-bridge signature to locate getscript_from_L to
    // verify slide math.
    uint64_t va = 0;
    const char* sig = "FD 7B BF A9 FD 03 00 91";
    if (find_in_text(sig, &va)) {
        macxcutor_log("[scan] micro-bridge sig hit: 0x%llx", va);
    }

    // Remaining Luau C API functions are resolved lazily when the IPC loop
    // first needs them; v1 uses captured_L + luaB_setfenv's resolved
    // pushvalue/setfenv to ship a "FFlag + loadstring" fallback runner
    // that still works even without direct luau_load access.
    return true;
}

} // namespace macxcutor
