// macxcutor dylib entry.
// Loaded into RobloxPlayer via DYLD_INSERT_LIBRARIES.

#include "macxcutor.hpp"
#include <mach-o/dyld.h>
#include <pthread.h>
#include <unistd.h>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>

namespace macxcutor { Runtime g_rt; }

void macxcutor::macxcutor_log(const char* fmt, ...) {
    static FILE* f = nullptr;
    if (!f) {
        const char* home = getenv("HOME");
        char path[1024];
        snprintf(path, sizeof(path), "%s/Library/Application Support/macxcutor/log.txt", home);
        f = fopen(path, "a");
        if (!f) f = fopen("/tmp/macxcutor.log", "a");
    }
    if (!f) return;
    va_list ap; va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fflush(f);
}

static uint64_t read_text_base(void) {
    for (uint32_t i = 0; i < _dyld_image_count(); i++) {
        const char* name = _dyld_get_image_name(i);
        if (!name) continue;
        if (strstr(name, "RobloxPlayer") && !strstr(name, ".dylib")) {
            uint64_t slide = _dyld_get_image_vmaddr_slide(i);
            uint64_t base  = (uint64_t)_dyld_get_image_header(i);
            macxcutor::g_rt.slide = slide;
            macxcutor::g_rt.text_base = base;
            macxcutor::macxcutor_log("[boot] image[%u] %s base=0x%llx slide=0x%llx", i, name, base, slide);
            return base;
        }
    }
    return 0;
}

static void apply_offsets(void) {
    using namespace macxcutor;
    uint64_t slide = g_rt.slide;
    auto& o = g_rt.off;
    auto& f = g_rt.fns;
    // Fixed statically-resolved callees from luaB_setfenv
    f.lua_pushvalue   = (lua_pushvalue_t)(o.lua_pushvalue   + slide);
    f.lua_isnumber    = (lua_isnumber_t)(o.lua_isnumber     + slide);
    f.lua_tonumberx   = (lua_tonumberx_t)(o.lua_tonumberx   + slide);
    f.lua_tothread    = (lua_tothread_t)(o.lua_tothread     + slide);
    f.lua_iscfunction = (lua_iscfunction_t)(o.lua_iscfunction + slide);
    f.lua_setfenv     = (lua_setfenv_t)(o.lua_setfenv       + slide);
    macxcutor_log("[boot] applied static offsets (slide 0x%llx)", slide);
}

static void* bootstrap_thread(void*) {
    using namespace macxcutor;
    macxcutor_log("[boot] worker start");
    usleep(500 * 1000);                     // wait for engine init

    if (!read_text_base()) {
        macxcutor_log("[boot] cannot find RobloxPlayer image, bail");
        return nullptr;
    }
    apply_offsets();

    if (!scan_fill_offsets()) {
        macxcutor_log("[boot] AOB scan incomplete, continuing with partial fns");
    }

    // Force FFlagLoadStringEnabled on.
    uint8_t* ff = (uint8_t*)(g_rt.off.fflag_loadstring_byte + g_rt.slide);
    *ff = 1;
    macxcutor_log("[boot] FFlagLoadStringEnabled forced -> %u", (unsigned)*ff);

    // v1.1: scheduler hook disabled.
    // The hook's naked bridge doesn't preserve x8 (indirect-result register)
    // that TaskScheduler::stepJob uses for its C++ return. Installing it
    // crashes Roblox on first job step. Needs a naked asm bridge that
    // saves/restores x0-x18, q0-q7, and critically x8, before/after the C
    // callback. Attach notification works without it, so ship v1 that way.
    if (getenv("MACXCUTOR_ENABLE_HOOK")) {
        if (!install_scheduler_hook()) {
            macxcutor_log("[boot] scheduler hook install failed");
            return nullptr;
        }
    } else {
        macxcutor_log("[boot] scheduler hook disabled (set MACXCUTOR_ENABLE_HOOK=1 to opt in)");
    }

    if (!ipc_start()) {
        macxcutor_log("[boot] ipc start failed");
        return nullptr;
    }

    send_attach_notification();
    macxcutor_log("[boot] online");
    return nullptr;
}

__attribute__((constructor))
static void macxcutor_ctor(void) {
    macxcutor::macxcutor_log("[ctor] loaded pid=%d", (int)getpid());
    pthread_t th;
    pthread_create(&th, nullptr, bootstrap_thread, nullptr);
    pthread_detach(th);
}
