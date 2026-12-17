# Resolved Offsets — RobloxPlayer 0.750.0.7502041 arm64

All addresses are **on-disk VAs** (base `0x100000000`). At runtime add the slide
returned by `_dyld_get_image_vmaddr_slide(0)` to each.

## Image constants

| Name | Value | Notes |
|---|---|---|
| `__TEXT.vmaddr`     | `0x100000000`   | Mach-O segment base |
| `__TEXT.vmsize`     | `0x066e4000`    | 107 MiB |
| `__TEXT.__text VA`  | `0x1000021c0`   | code section start |
| `__TEXT.__text size`| `0x5396594`     | 87.6 MiB of executable code |
| binary SHA-256      | `8f4de8a135a1…` | identifies this exact build |

## Luau core (`VM/src/*.cpp` compiled into the player)

Range: approximately `0x1024a0000 … 0x1024d0000`.

| Symbol (reconstructed) | VA | Discovery | Confidence |
|---|---|---|---|
| `luaG_runerror`        | `0x1024b7eac` | fallthrough target from every `luaG_*_err` function | high |
| `luaG_concaterror`     | `0x1024b7f58` | anchor "attempt to concatenate %s with %s" | high |
| `luaG_aritherror`      | `0x1024b7fb4` | anchor "attempt to perform arithmetic (%s) on %s" | high |
| `luaG_indexerror`      | `0x1024b80e8` | anchor "attempt to index %s with %s" | high |
| `luaG_namecallerror`   | `0x1024b81fc` | anchor "attempt to call missing method '%s' of %s" | high |
| `luaG_vectorerror`     | `0x1024ce314` | anchor "attempt to index vector with '%s'" | high |
| `luaD_yield_internal`  | `0x1024ba160` | anchor "attempt to yield across metamethod/C-call boundary" + status=6 store | high |
| `luaD_rawrunprotected` | nearby in `0x1024b9…` | not pinned yet; sits beside `luaG_runerror` | medium |
| `luaD_cstackoverflow`  | `0x1024b9490` | anchor "C stack overflow" (one of two xrefs) | high |
| `lua_State` extraspace write pattern  | TBD | search for mov w8,#6; strb w8,[x0,#3] | high (seen at 0x1024ba1a0) |

## Luau C API functions (from `luaB_setfenv` callees)

`luaB_setfenv` at `0x1024afeb0` calls these in order; the signature of each call (`mov w1,#imm` just before) reveals their identity.

| Function | VA | Called with | Signature |
|---|---|---|---|
| `luaL_checktype`     | `0x1024ae3b4` | `(L, 2, LUA_TTABLE=6)` | `int(lua_State*, int, int)` |
| `getfunc` (lbaselib) | `0x1024b026c` | `(L, 0)` | static helper |
| `luaL_checkint`-like | `0x1024a8efc` | `(L, 2)` | `int(lua_State*, int)` |
| `lua_pushvalue`      | `0x1024aafbc` | `(L, -1)` | `void(lua_State*, int)` |
| `lua_isnumber`       | `0x1024a9168` | `(L, 1)` | `int(lua_State*, int)` |
| `lua_tonumberx`      | `0x1024a9544` | `(L, 1, 0)` | `double(lua_State*, int, int*)` |
| `lua_tothread`       | `0x1024aa7fc` | `(L)` | `lua_State*(lua_State*)` |
| `lua_pushthread`     | `0x1024a8d08` | `(L, -2)` | ambiguous; may be `lua_replace` |
| `lua_iscfunction`    | `0x1024a9070` | `(L, -2)` | `int(lua_State*, int)` |
| `lua_setfenv`        | `0x1024ab8b0` | `(L, -2)` | `int(lua_State*, int)` |

The `0x1024a8…` through `0x1024ab…` cluster contains the rest of the Luau C
API (`lua_pcall`, `lua_newthread`, `lua_pushcclosure`, `lua_settop`, `lua_gettop`,
`lua_pushstring`, `lua_tolstring`, `luau_load`, `lua_type`). They are found at
runtime by the dylib's AOB scanner using small signatures derived from the
known call sites.

## Roblox engine singletons

| Symbol | VA | Discovery |
|---|---|---|
| `TaskScheduler::stepJob` (candidate) | `0x1029616f4` | anchor `TaskScheduler::Job: ` + jobs vector iteration at `[x20+0xd0]` |
| `DataModel::saveHelper`              | `0x101288eb4` | anchor `DataModel::saveHelper` |
| `DataModel::doLoadAsync` (candidate) | `0x104a7417c` | anchor `DataModel Loading %s` |
| `launchPluginCoroutineFromSource`    | `0x1039565c8` | anchor `FLog::PluginLoadingEnhanced` |

## Roblox script bridge

| Symbol | VA | Role |
|---|---|---|
| `Roblox::loadstring` wrapper | `0x1014779b8` | Checks identity bits, `allowLoadString` member (+0xb0 of ScriptContext), FFlagLoadStringEnabled byte at `0x106dc9378`, then calls `luau_load`. Hooking this and forcing it to run unconditionally is one bypass strategy. |
| `Luau::getScript_from_L`     | `0x1014e5af8` | Micro-function: `bl 0x101b5ccd4 ; ldr x8,[x0,#0x18] ; ldr x0,[x8,#0x28] ; ret`. Returns the `Script` instance pointer from the current `lua_State`. We use this to walk back to `ScriptContext`. |
| `Roblox sandbox::require` err site | `0x101477e30` | require with bad args — jumping point for the require sandbox. |
| `loadmodule` wrapper | `0x1015270d8` | internal module loader (anchor "Attempted to call loadmodule…") |

## FFlag registry

| FFlag | Byte VA (runtime value) | Registrar fn VA |
|---|---|---|
| `FFlagLoadStringEnabled` | `0x106dc9378` (byte 0/1) | registrar at `0x100e2ae8c` (anchor `LoadStringEnabled`) |

To flip `FFlagLoadStringEnabled` at runtime (so the real `loadstring` works):

```c
*(uint8_t*)(0x106dc9378 + slide) = 1;
```

## RTTI typeinfo

| Class typeinfo name VA | Typeinfo struct VA | Notes |
|---|---|---|
| `N3RBX13ScriptContextE`         | name `0x105ae8cbe`, struct `0x10679f1f0` | one cross-ref of name-ptr at `0x10679f1f8`; three cross-refs of struct ptr at `0x10679ef10`, `0x10679f190`, `0x10679f1a8` (typeinfos of derived classes) |
| `N3RBX21TaskSchedulerSettingsE` | name `0x105ba84ce` | typeinfo struct 8 bytes lower |

**Vtable discovery:** Itanium ABI puts the class vtable's typeinfo pointer at
`vtable[1]` (byte offset 8). To find the ScriptContext class vtable, scan
`__DATA_CONST` for the quadword `0x10679f1f0` preceded by a zero quadword
(`offset_to_top = 0`). The pointer immediately after is `~ScriptContext()`.

The runtime dylib does this scan at bootstrap.

## Known structure offsets (to be confirmed at runtime)

| Struct | Offset | Field (reconstructed) | Evidence |
|---|---|---|---|
| `TaskScheduler` | `+0xd0` | `jobs.begin` (pointer) | `ldp x26,x27,[x20,#0xd0]` then `cmp x26,x27` |
| `TaskScheduler` | `+0xd8` | `jobs.end`   (pointer) | same `ldp` loads pair |
| `ScriptContext` | `+0xb0` | `allowLoadString` byte | `ldrb w8,[x8,#0xb0]; cmp w8,#1` in loadstring wrapper |
| `lua_State`     | `+0x03` | `status` byte          | `strb w8,[x0,#3]` with `#6` (`LUA_YIELD` macro-fail path) |
| `lua_State`     | `+0x78/0x7a` | call frame depth, max | `ldrh w8,[x0,#0x78]; ldrh w9,[x0,#0x7a]; cmp w8,w9` |
| `lua_State` extra | varies | **identity/capability bytes** — written next to Script-ptr fetch at `0x1014e5b00..0x1014e5b0c`: `ldr x8,[x0,#0x18]; ldr x0,[x8,#0x28]` — so Script is at `(ExtraSpace) + 0x18` then `+0x28`. |

## Runtime AOB signatures (for the live offset scanner)

Each entry: name, pattern (hex bytes, `??` wildcards every 4 bytes for immediates).

```
# TaskScheduler::stepJob — large prologue + jobs vector load at +0xd0
# sub sp, sp, #0x1a0 ; stp d9,d8,[sp,#0x130] ; stp x28,x27,[sp,#0x140]
ts_step = FF 68 06 D1 E9 23 13 6D FB 6B 14 A9

# luaG_runerror call target — after string loads in luaG_concaterror
# bl 0x1024b7eac is at 0x1024b8084 in the concat path. A better fingerprint:
# the "attempt to concatenate" ADRP at 0x1024b7f88 followed by ADD then BL
# Build at scanner time by taking adrp_va from anchors_raw.json

# Roblox loadstring wrapper
# sub sp, sp, #0x1a0; stp x28,x27,[sp,#0x160]; stp x22,x21,[sp,#0x170]
rbx_loadstring = FF 68 06 D1 FC 6F 16 A9 F6 5B 17 A9

# Luau Script-from-L micro bridge (~0x1014e5af8)
# stp x29,x30,[sp,#-0x10]!; mov x29,sp; bl #imm; ldr x8,[x0,#0x18]; ldr x0,[x8,#0x28]; ret
luau_getscript = FD 7B BF A9 FD 03 00 91 ?? ?? ?? 94 08 0C 40 F9 00 15 40 F9 FD 7B C1 A8 C0 03 5F D6
```

## What is still pending for v2

1. **Exact entry points** of `luau_load`, `lua_pcall`, `lua_newthread`,
   `lua_pushcclosure`. These sit in `0x1024a8…0x1024ab`. Can be mapped by
   running the dylib once, catching the first `TaskScheduler::stepJob`,
   capturing a `lua_State*`, then letting a precomputed baselib fingerprint
   scan identify them.
2. **ScriptContext vtable** — confirms `getLuaState` virtual slot index (7–9
   depending on version).
3. **Identity write offset** — ExtraSpace layout differs year to year; we
   locate it by capturing a thread, reading forward 128 bytes, looking for the
   current identity byte (usually `2` on a game script), and storing the
   offset for subsequent threads.
