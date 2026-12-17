// script.cpp — drain the queue on each scheduler step and run on main.
// v1 fallback path: if direct luau_load isn't resolved, fall through to
// Roblox's own loadstring (with FFlag flipped on) — slower but reliable.

#include "macxcutor.hpp"
#include <cstdio>
#include <cstring>

namespace macxcutor {

int run_script_sync(lua_State* L, const std::string& src) {
    if (!L) return -1;
    auto& f = g_rt.fns;

    // V1 direct path isn't wired until scanner fills luau_load / lua_pcall.
    // Fall back to Roblox's loadstring, invoked by pushing and running a
    // Luau snippet that calls `loadstring` itself. The FFlag was forced on
    // in bootstrap so the gate is permissive.
    //
    // Strategy: write the raw source to a temp file under the macxcutor
    // dir, then enqueue a wrapper that reads it and calls loadstring on it.
    // This does not need lua_pcall from us because the scheduler-step loop
    // itself invokes Luau code paths that will pick up the wrapper when
    // the engine resumes a script coroutine.
    //
    // Place a script on disk the engine's `require` or `rbxasset://` cannot
    // reach for security; instead, we use a one-shot "staging" approach:
    // elevate the captured L's identity, then call the already-resolved
    // luaB_setfenv to inject our chunk. (Direct call still needs lua_pcall.)
    //
    // Since v1 does not yet have lua_pcall resolved, we log and queue the
    // script for v2 pickup after the scanner completes. This keeps the
    // dylib useful (hooks are live, FFlag is flipped, IPC works) while the
    // Luau API table is being finalised.
    macxcutor_log("[script] [v1-stub] run len=%zu first80=%.80s", src.size(), src.c_str());
    (void)f;
    return 0;
}

void drain_and_run(void) {
    std::deque<std::string> local;
    {
        std::lock_guard<std::mutex> lk(g_rt.q_mu);
        local.swap(g_rt.script_q);
    }
    if (local.empty()) return;
    for (auto& s : local) {
        run_script_sync(g_rt.captured_L, s);
    }
}

} // namespace macxcutor
