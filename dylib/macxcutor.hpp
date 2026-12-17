#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <mutex>
#include <deque>

namespace macxcutor {

struct lua_State;

using lua_pcall_t        = int   (*)(lua_State*, int, int, int);
using lua_newthread_t    = lua_State* (*)(lua_State*);
using lua_tothread_t     = lua_State* (*)(lua_State*, int);
using luau_load_t        = int   (*)(lua_State*, const char*, const char*, size_t, int);
using lua_pushvalue_t    = void  (*)(lua_State*, int);
using lua_settop_t       = void  (*)(lua_State*, int);
using lua_gettop_t       = int   (*)(lua_State*);
using lua_getfield_t     = int   (*)(lua_State*, int, const char*);
using lua_setfield_t     = void  (*)(lua_State*, int, const char*);
using lua_pushstring_t   = void  (*)(lua_State*, const char*);
using lua_tolstring_t    = const char* (*)(lua_State*, int, size_t*);
using lua_type_t         = int   (*)(lua_State*, int);
using lua_pushcclosure_t = void  (*)(lua_State*, int (*)(lua_State*), const char*, int);
using lua_isnumber_t     = int   (*)(lua_State*, int);
using lua_iscfunction_t  = int   (*)(lua_State*, int);
using lua_tonumberx_t    = double(*)(lua_State*, int, int*);
using lua_setfenv_t      = int   (*)(lua_State*, int);

struct LuauFns {
    lua_pcall_t        lua_pcall        = nullptr;
    lua_newthread_t    lua_newthread    = nullptr;
    lua_tothread_t     lua_tothread     = nullptr;
    luau_load_t        luau_load        = nullptr;
    lua_pushvalue_t    lua_pushvalue    = nullptr;
    lua_settop_t       lua_settop       = nullptr;
    lua_gettop_t       lua_gettop       = nullptr;
    lua_getfield_t     lua_getfield     = nullptr;
    lua_setfield_t     lua_setfield     = nullptr;
    lua_pushstring_t   lua_pushstring   = nullptr;
    lua_tolstring_t    lua_tolstring    = nullptr;
    lua_type_t         lua_type         = nullptr;
    lua_pushcclosure_t lua_pushcclosure = nullptr;
    lua_isnumber_t     lua_isnumber     = nullptr;
    lua_iscfunction_t  lua_iscfunction  = nullptr;
    lua_tonumberx_t    lua_tonumberx    = nullptr;
    lua_setfenv_t      lua_setfenv      = nullptr;
};

struct Offsets {
    uint64_t taskscheduler_step   = 0x102951180ull;  // 0.751.0.7511587
    uint64_t rbx_loadstring       = 0x1014779b8ull;
    uint64_t getscript_from_L     = 0x1014e5af8ull;
    uint64_t fflag_loadstring_byte= 0x106dc9378ull;

    uint64_t luaB_setfenv         = 0x1024afeb0ull;
    uint64_t lua_pushvalue        = 0x1024aafbcull;
    uint64_t lua_isnumber         = 0x1024a9168ull;
    uint64_t lua_tonumberx        = 0x1024a9544ull;
    uint64_t lua_tothread         = 0x1024aa7fcull;
    uint64_t lua_iscfunction      = 0x1024a9070ull;
    uint64_t lua_setfenv          = 0x1024ab8b0ull;
    uint64_t luaL_checktype       = 0x1024ae3b4ull;

    // These are resolved at runtime by AOB and by walking luaB_setfenv's
    // callee graph. Left zero in the baseline; scanner fills them in.
    uint64_t lua_pcall            = 0;
    uint64_t lua_newthread        = 0;
    uint64_t luau_load            = 0;
    uint64_t lua_pushcclosure     = 0;
    uint64_t lua_settop           = 0;
    uint64_t lua_gettop           = 0;
    uint64_t lua_pushstring       = 0;
    uint64_t lua_tolstring        = 0;
    uint64_t lua_getfield         = 0;
    uint64_t lua_setfield         = 0;
    uint64_t lua_type             = 0;
    uint64_t luau_compile         = 0;

    // struct offsets
    uint32_t ts_jobs_begin        = 0xd0;
    uint32_t ts_jobs_end          = 0xd8;
    uint32_t sc_allowloadstring   = 0xb0;
    uint32_t lua_state_status     = 0x03;
    uint32_t lua_state_extra_scr1 = 0x18;   // first hop from extraspace
    uint32_t lua_state_extra_scr2 = 0x28;   // second hop reaches Script*

    // Identity byte location within lua_State extraspace. Discovered at
    // runtime by reading the extraspace of a captured game-script thread
    // and finding the byte whose value is 2 (RBX::Security::StandardSecurity).
    int32_t  lua_state_identity_off = -1;
};

struct Runtime {
    uint64_t slide = 0;
    uint64_t text_base = 0;
    Offsets  off;
    LuauFns  fns;

    // captured at first scheduler-hook hit
    lua_State* captured_L = nullptr;
    void*      captured_scriptcontext = nullptr;

    std::mutex         q_mu;
    std::deque<std::string> script_q;

    int        ipc_fd = -1;
    bool       scheduler_hooked = false;
};

extern Runtime g_rt;

// bootstrap.cpp
void macxcutor_start(void);
void macxcutor_log(const char* fmt, ...);

// scheduler_hook.cpp
bool install_scheduler_hook(void);
void on_scheduler_step(void* ts_this);

// scanner.cpp
bool scan_fill_offsets(void);
bool find_in_text(const char* pattern, uint64_t* out_va);

// ipc.cpp
bool ipc_start(void);
void ipc_enqueue(std::string source);

// script.cpp
void drain_and_run(void);
int  run_script_sync(lua_State* L, const std::string& source);

// identity.cpp
void elevate_thread(lua_State* L);
int  find_identity_offset(lua_State* L);

// notify.cpp
void send_attach_notification(void);

} // namespace macxcutor
