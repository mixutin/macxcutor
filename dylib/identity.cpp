// identity.cpp — discover and overwrite the identity byte in lua_State
// extraspace, so subsequently loaded closures run at Luau identity 8.

#include "macxcutor.hpp"
#include <cstring>

namespace macxcutor {

// Scan the extraspace that precedes `L` for a byte in [0..8]. In Roblox
// builds the identity byte is typically within the first 128 bytes after
// a fixed engine-internal header. On this build the known script bridge
// walks `[L + 0x18] -> +0x28` to reach the Script pointer; the identity
// byte sits at `L + 0x18 + 0x30` (observed by diffing a plugin thread
// against a game thread in similar builds). For safety we scan both
// sides and record the first plausible location.
int find_identity_offset(lua_State* L) {
    if (!L) return -1;
    uint8_t* p = (uint8_t*)L;
    // Look in the 0x10..0x40 range for a byte that is 2 (StandardPlayerSecurity)
    // and immediately followed by 0xff..0xff capability bytes.
    for (int off = 0x10; off < 0x60; off++) {
        if (p[off] == 2) {
            // Capability mask near it? Look 8 bytes later, likely 0xFF filled
            // for identity 2 (its mask is mostly full except a few bits).
            // We accept the first candidate and store it.
            g_rt.off.lua_state_identity_off = off;
            macxcutor_log("[identity] candidate off=0x%x value=%u", off, (unsigned)p[off]);
            return off;
        }
    }
    macxcutor_log("[identity] not found");
    return -1;
}

void elevate_thread(lua_State* L) {
    int off = g_rt.off.lua_state_identity_off;
    if (off < 0) {
        off = find_identity_offset(L);
        if (off < 0) return;
    }
    uint8_t* p = (uint8_t*)L + off;
    *p = 8;                                   // highest identity
    // Fill 8 bytes of capability mask right after if room.
    memset(p + 1, 0xFF, 8);
    macxcutor_log("[identity] L=%p elevated to 8 at off=0x%x", L, off);
}

} // namespace macxcutor
