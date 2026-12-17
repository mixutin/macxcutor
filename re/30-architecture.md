# macxcutor — System Architecture

```
┌──────────────────────────┐    local UDS     ┌──────────────────────────────┐
│  macxcutor.app (SwiftUI)  │ ─────────────── │   RobloxPlayer process       │
│  - editor                │                  │   (hardened runtime stripped)│
│  - script hub            │                  │ ┌─────────────────────────┐  │
│  - attach / detach       │                  │ │ macxcutor.dylib          │  │
│  - stdout pane           │                  │ │                         │  │
└──────────────────────────┘                  │ │ constructor →           │  │
                                              │ │   resolve slide         │  │
             │ 1. launches Roblox with        │ │   resolve offsets       │  │
             │    DYLD_INSERT_LIBRARIES=…     │ │   AOB scan Luau C API   │  │
             │                                │ │   hook TaskScheduler    │  │
             │                                │ │   open UDS listener     │  │
             ▼                                │ │                         │  │
   ~/Library/Application Support/macxcutor/    │ │ scheduler hook →        │  │
   ├── offsets.json  (loaded by dylib)        │ │   drain script queue    │  │
   ├── exec.sock     (dylib listens here)     │ │   elevate identity      │  │
   └── log.txt       (both write here)        │ │   luau_load + lua_pcall │  │
                                              │ └─────────────────────────┘  │
                                              │                              │
                                              │  Luau VM (reused engine)     │
                                              │  TaskScheduler (jobs loop)   │
                                              │  DataModel / ScriptContext   │
                                              └──────────────────────────────┘
```

## Lifecycle

### Install (one time)
1. `scripts/sign-roblox.sh`:
   - backs up `RobloxPlayer` → `RobloxPlayer.orig`
   - `xattr -dr com.apple.quarantine /Applications/Roblox.app`
   - `codesign --remove-signature /Applications/Roblox.app`
   - re-signs with entitlements `com.apple.security.get-task-allow`,
     `com.apple.security.cs.disable-library-validation`,
     `com.apple.security.cs.allow-dyld-environment-variables`,
     `com.apple.security.cs.allow-unsigned-executable-memory`,
     `--options=` (strips hardened runtime flag)
2. `build.sh`:
   - builds `macxcutor.dylib` (C++ w/ Luau compiler bundled)
   - builds `macxcutor-inject` (Swift CLI, codesign helper)
   - builds `macxcutor.app` (SwiftUI GUI)
3. `tools/scan_offsets.py`:
   - runs once per Roblox update
   - produces `offsets.json` under `~/Library/Application Support/macxcutor/`

### Attach
1. User clicks Attach in GUI.
2. GUI spawns `RobloxPlayer` with:
   - `DYLD_INSERT_LIBRARIES=<path-to-macxcutor.dylib>`
   - `MACXCUTOR_HOME=~/Library/Application Support/macxcutor`
3. dyld maps the dylib; `__attribute__((constructor))` runs immediately.
4. Constructor spawns a worker thread (so we don't block dyld):
   - `usleep(500ms)` — wait for engine init
   - `_dyld_get_image_vmaddr_slide(0)` → slide
   - load `offsets.json` from `MACXCUTOR_HOME`
   - resolve absolute VAs for each entry = `slide + file_off`
   - run AOB signatures on `__TEXT.__text` for anything `offsets.json` didn't name
   - install trampoline on `TaskScheduler::stepJob`
   - `socket(AF_UNIX, SOCK_STREAM)`, `bind` to `MACXCUTOR_HOME/exec.sock`
   - spawn IPC accept loop

### Script run
1. GUI sends over the socket: `<4-byte length><Luau source text>`
2. IPC thread pushes the source onto a lock-free SPSC queue (producer side).
3. Scheduler hook (consumer side) drains the queue each `stepJob` invocation
   because that call is guaranteed to be on the engine's main worker thread.
4. For each queued script:
   - capture a `lua_State*` from a known good thread we captured earlier
     (dylib remembers the first `lua_State*` it saw in `stepJob`'s callbacks)
   - call `lua_newthread(L)` → `co`
   - write identity byte (`8`) + capability mask (`0xFFFFFFFFFFFFFFFF`) into
     `co`'s extraspace at the offset discovered at bootstrap
   - call Luau's bundled compiler: `Luau::compile(source, options)` → bytecode
   - call `luau_load(co, "=macxcutor", bytecode.data(), bytecode.size(), 0)`
   - call `lua_pcall(co, 0, 0, 0)`
   - on error: `lua_tolstring(co, -1, &len)` → push back over IPC

### Teardown
- Dylib never calls `dlclose` on itself.
- On process exit, Mach kills us normally.
- GUI on quit: closes its socket end; dylib's accept loop sees EOF and
  loops back to accept.

## Threading

| Thread | Owned by | Job |
|---|---|---|
| main (engine) | Roblox | runs TaskScheduler; our hook runs here |
| dylib-bootstrap | macxcutor | one-shot: resolve + AOB + hook install, then exits |
| dylib-ipc-accept | macxcutor | lives forever: `accept()` loop |
| dylib-ipc-conn-N | macxcutor | per connection: read script, enqueue, write response |
| GUI main | macxcutor.app | AppKit run loop, Swift concurrency for IPC |

## Why this works on this build

- The Mac player has no Byfron/Hyperion on it. Its integrity surface is
  Apple's hardened runtime + library validation + SIP.
- `sign-roblox.sh` removes every one of those for *this one installed copy*
  of Roblox on this one machine.
- Roblox's own engine does not walk its `__TEXT` for modifications, does
  not fingerprint loaded images, does not verify that injected dylibs are
  absent.
- Roblox's client-side identity gating is a byte in `lua_State` extraspace
  and a vtable check on the Script pointer. Both are rewritable from in-process.
- Detection remains server-side behavioral — the dylib can't make an
  "invalid teleport" look like a valid one.

## Non-goals of this build

- Drawing API (ESP, overlay rendering) — skipped from v1; add in `dylib/draw.cpp`.
- Script hub / sUNC compatibility — v1 is "paste + run"; 90%+ UNC is a
  separate module.
- Auto-update of offsets across Roblox builds — v1 requires rerunning
  `scan_offsets.py` after every update.
- Multi-instance — v1 assumes one Roblox process.
