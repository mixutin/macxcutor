# Attach-time notification

Goal: prove the dylib is live inside RobloxPlayer, as a visible event, before
we have the Luau C API fully wired for script execution.

## Decision

Full in-game toast via `game:GetService("StarterGui"):SetCore("SendNotification", …)`
needs `luau_load` + `lua_pcall` + a resolved `lua_State*`. `luau_load`'s
wrapper is non-trivial (two internal helpers at `0x1024b0ff8` and
`0x1024b0a7c` that take a packed LoadState struct, not the public 5-arg
signature) and binding `lua_pcall` cleanly across versions needs more
anchors. That is wired for a later pass — for now, three cheap channels that
all succeed independently and all appear while the game is running:

1. **macOS user notification** via `osascript display notification` — toast
   in Notification Center, with Glass sound. Fires regardless of Roblox UI
   state.
2. **Roblox client log append** at
   `~/Library/Logs/Roblox/{timestamp}_Player_{session}_last.log`. Roblox
   polls this file for its own log mirror and the dev console reads from the
   same stream. Writes land as `INFO [FLog::macxcutor]` lines.
3. **stderr banner** — `fprintf(stderr, …)` prefixed `*** [FLog::macxcutor]
   *** `. On debug/client builds that pipe stderr into the Roblox logger it
   surfaces there too.

Code: `dylib/notify.cpp`. Entry point: `send_attach_notification()`, called
unconditionally at the end of `bootstrap_worker` in `bootstrap.cpp`.

## RE done this round

Binary auto-updated — new SHA `eb1e993a2e68df3e226a9d8802116fdbb340b4b0c1e342db752d8307b810f868`. Re-ran
string-anchor xref:

| Anchor string | VA of anchor | Function it lives in |
|---|---|---|
| `%s: bytecode version mismatch (expected [%d..%d], got %d)` | `0x1062bfcd8` | `0x1024b157c` |
| `%s: bytecode type version mismatch (expected [%d..%d], got %d)` | `0x1062bfd12` | `0x1024b157c` |
| `read beyond end of data` | `0x1062bbbc4` | `0x102443cb4` |

So `0x1024b157c` is the internal `readByte` helper for Luau bytecode; it
raises the version-mismatch error for both version and type-version bytes.
Callers of this helper are the loader entries:

- `0x1024b0a7c` — top-level loader, takes `(L, LoadState*)` with
  LoadState struct: `+0x30 = chunkname`, `+0x38 = data`, `+0x40 = size`,
  `+0x48 = env`
- `0x1024b0ff8` — inner `loadProto` recursive helper

Neither is the public 5-arg `luau_load(L, name, data, size, env)` symbol.
Roblox has refactored to a struct-passing wrapper. The public wrapper is
likely inlined into Roblox's ScriptContext loader at `0x1014779b8`, where it
packs its own struct before calling `0x1024b0a7c`. Resolving that cleanly is
left for the v2 pass.

## Files touched

- `macxcutor/dylib/notify.cpp`           — new
- `macxcutor/dylib/macxcutor.hpp`         — declares `send_attach_notification`
- `macxcutor/dylib/bootstrap.cpp`        — calls it at end of boot
- `macxcutor/dylib/Makefile`             — adds `notify.cpp`, links Foundation
- `macxcutor/tools/xref_strings.py`      — three new luau_load anchors
- `macxcutor/tools/callers_of.py`        — new BL-caller scanner
