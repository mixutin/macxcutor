// Install an inline trampoline over TaskScheduler::stepJob that:
//   1. captures a lua_State* on first call (via the known getscript_from_L bridge
//      applied to whatever thread callback the engine passes us), and
//   2. drains the macxcutor script queue on each call.
//
// arm64 inline hook: overwrites 4 instructions (16 bytes) at the target
// with LDR x16,#8 ; BR x16 ; <target64>, saves the original 4 instructions
// to a stub trampoline so we can still call the function.

#include "macxcutor.hpp"
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <sys/mman.h>
#include <libkern/OSCacheControl.h>
#include <pthread.h>
#include <cstring>
#include <cstdio>

namespace macxcutor {

static uint8_t  g_orig_bytes[16];
static uint8_t* g_trampoline = nullptr;
static uint64_t g_step_abs   = 0;

// Signature: void TaskScheduler::stepJob(TaskScheduler* this, ...<varies>...)
// We don't care about further args; x0 is `this`, which lets us walk jobs.
using step_fn_t = void(*)(void* self, void* ret_buf);

static step_fn_t g_orig_step = nullptr;

static void write_code(void* dst, const void* src, size_t n) {
    // Writable code via RW mapping of the page containing dst.
    uintptr_t page = (uintptr_t)dst & ~0x3fff;
    size_t size = ((((uintptr_t)dst + n) - page) + 0x3fff) & ~0x3fff;
    kern_return_t kr = mach_vm_protect(mach_task_self(), page, size, false,
                                       VM_PROT_READ | VM_PROT_WRITE | VM_PROT_COPY);
    if (kr != KERN_SUCCESS) {
        macxcutor_log("[hook] mach_vm_protect RW failed kr=%d", kr);
        return;
    }
    memcpy(dst, src, n);
    kr = mach_vm_protect(mach_task_self(), page, size, false,
                         VM_PROT_READ | VM_PROT_EXECUTE);
    if (kr != KERN_SUCCESS) {
        macxcutor_log("[hook] mach_vm_protect RX failed kr=%d", kr);
    }
    sys_icache_invalidate(dst, n);
}

// our hook body
extern "C" __attribute__((used))
void macxcutor_step_hook(void* ts_self, void* ret_buf) {
    if (!g_rt.captured_L) {
        // Try to lift a Script pointer / lua_State* from the engine via the
        // getscript_from_L bridge we discovered. But we need a lua_State to
        // start with. Instead, walk the jobs vector and look for a job with
        // a plausible Luau state.
        uint8_t* ts = (uint8_t*)ts_self;
        void** jb = *(void***)(ts + g_rt.off.ts_jobs_begin);
        void** je = *(void***)(ts + g_rt.off.ts_jobs_end);
        for (void** j = jb; j && j < je; j++) {
            void* job = *j;
            if (!job) continue;
            // Each Job's layout starts with a vtable pointer. The WaitingScriptJob
            // has a ScriptContext* at a job-type-specific offset. We probe +0x60
            // first (common on this build), then +0x188 (observed in step fn).
            void* sc_cand = *(void**)((uint8_t*)job + 0x60);
            if (!sc_cand) continue;
            // ScriptContext stores lua_State* at a build-specific offset; try 0x28
            // via the getscript bridge pattern reversed: L is typically at
            // ScriptContext + 0x90 .. 0xB0 range. Probe 0x90.
            void* L_cand = *(void**)((uint8_t*)sc_cand + 0x90);
            if (L_cand) {
                g_rt.captured_L = (lua_State*)L_cand;
                g_rt.captured_scriptcontext = sc_cand;
                macxcutor_log("[hook] captured L=%p sc=%p via job=%p", L_cand, sc_cand, job);
                // Try to discover identity offset now that we have a live thread.
                find_identity_offset(g_rt.captured_L);
                break;
            }
        }
    }
    drain_and_run();
    // Tail-call the original.
    g_orig_step(ts_self, ret_buf);
}

bool install_scheduler_hook(void) {
    g_step_abs = g_rt.off.taskscheduler_step + g_rt.slide;
    macxcutor_log("[hook] target 0x%llx", g_step_abs);

    // Allocate RX trampoline page.
    g_trampoline = (uint8_t*)mmap(nullptr, 0x4000,
                                  PROT_READ | PROT_WRITE | PROT_EXEC,
                                  MAP_ANON | MAP_PRIVATE | MAP_JIT, -1, 0);
    if (g_trampoline == MAP_FAILED) {
        macxcutor_log("[hook] mmap tramp failed");
        return false;
    }

    // Save original 4 instructions (16 bytes).
    memcpy(g_orig_bytes, (void*)g_step_abs, 16);

    // Build stub: original 4 instrs, then LDR x16, #8 ; BR x16 ; <abs_return>.
    uint8_t stub[16 + 16] = {};
    memcpy(stub, g_orig_bytes, 16);
    uint32_t ldr_br[2] = { 0x58000050 /*LDR x16, #8*/, 0xd61f0200 /*BR x16*/ };
    uint64_t ret_addr = g_step_abs + 16;
    memcpy(stub + 16, ldr_br, 8);
    memcpy(stub + 24, &ret_addr, 8);
    pthread_jit_write_protect_np(0);
    memcpy(g_trampoline, stub, sizeof(stub));
    pthread_jit_write_protect_np(1);
    sys_icache_invalidate(g_trampoline, sizeof(stub));

    g_orig_step = (step_fn_t)g_trampoline;

    // Build patch at target: LDR x16, #8 ; BR x16 ; <abs hook addr>.
    uint8_t patch[16] = {};
    memcpy(patch, ldr_br, 8);
    uint64_t hook_addr = (uint64_t)&macxcutor_step_hook;
    memcpy(patch + 8, &hook_addr, 8);
    write_code((void*)g_step_abs, patch, 16);

    g_rt.scheduler_hooked = true;
    macxcutor_log("[hook] installed -> %p (tramp %p)", (void*)hook_addr, g_trampoline);
    return true;
}

} // namespace macxcutor
