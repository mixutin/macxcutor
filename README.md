# macxcutor

macOS Roblox executor. Target: `RobloxPlayer 0.750.0.7502041 arm64` (Apple Silicon).

## Status

- v1 built, signed, ready to inject.
- Static reverse engineering done against the live installed binary.
- `/Applications/Roblox.app/Contents/MacOS/RobloxPlayer` SHA-256 `8f4de8a135a1e41beb5ad748d6770864e04e459093370b49e24820d28882cc21`.
- All findings and offsets documented under `re/` and `offsets/`.

## Layout

```
macxcutor/
├── README.md                  # this file
├── build.sh                   # one-shot build driver
│
├── dylib/                     # injected runtime
│   ├── macxcutor.hpp
│   ├── bootstrap.cpp          # dyld constructor, slide resolution, orchestration
│   ├── scheduler_hook.cpp     # inline arm64 trampoline on TaskScheduler::stepJob
│   ├── scanner.cpp            # runtime AOB scanner
│   ├── ipc.cpp                # Unix domain socket server for scripts
│   ├── script.cpp             # queue drain + run on main thread
│   ├── identity.cpp           # identity byte discovery + elevation
│   └── Makefile
│
├── loader/                    # CLI injector
│   ├── macxcutor-inject.c      # posix_spawn with DYLD_INSERT_LIBRARIES
│   ├── inject.entitlements
│   └── Makefile
│
├── gui/
│   └── macxcutor_cli.py        # minimal stand-in; real SwiftUI not shipped in v1
│
├── scripts/
│   ├── sign-roblox.sh         # strip hardened runtime, re-sign ad-hoc
│   └── dylib.entitlements
│
├── offsets/
│   ├── 0.750.0.7502041.json   # static offsets for the live build
│   └── anchors_raw.json       # raw xref scanner output
│
├── tools/
│   ├── xref_strings.py        # ADRP/ADD anchor-to-function resolver
│   ├── disasm_fn.py           # one-off capstone disasm helper
│   └── scan_ptr.py            # pointer-to-VA grep
│
├── re/                        # reverse engineering notes
│   ├── 00-binary-facts.md
│   ├── 10-string-anchors.md
│   ├── 20-resolved-offsets.md
│   ├── 30-architecture.md
│   ├── lua_strings.txt
│   ├── luau_api_strings.txt
│   ├── luau_errors.txt
│   ├── rbx_class_strings.txt
│   └── rbx_ns.txt
│
└── build/                     # output: macxcutor.dylib, macxcutor-inject
```

## RE highlights (full detail in `re/`)

- Binary is arm64-only, 113 MiB, no PAC (not arm64e), hardened runtime present
  (stripped by `sign-roblox.sh`), library validation on (disabled by
  entitlement after re-sign).
- Luau VM ships intact: 11+ `attempt to …` error strings pinpoint
  `luaG_runerror` at `0x1024b7eac`, `luaD_yield` at `0x1024ba160`,
  `luaG_concat/arith/index/namecall/vector error` cluster `0x1024b7f58..0x1024ce314`.
- Luau C API cluster: `luaB_setfenv` at `0x1024afeb0` exposes
  `lua_pushvalue 0x1024aafbc`, `lua_isnumber 0x1024a9168`,
  `lua_tonumberx 0x1024a9544`, `lua_tothread 0x1024aa7fc`,
  `lua_iscfunction 0x1024a9070`, `lua_setfenv 0x1024ab8b0`,
  `luaL_checktype 0x1024ae3b4` by call-site argument immediates.
- Hook target: `TaskScheduler::stepJob` at `0x1029616f4`. Jobs vector lives at
  `TaskScheduler + 0xd0 / +0xd8` (begin / end).
- Roblox loadstring sandbox at `0x1014779b8`. It reads `ScriptContext + 0xb0`
  (allowLoadString byte) and `FFlagLoadStringEnabled` at `0x106dc9378`.
- Script-from-L micro-bridge at `0x1014e5af8`: three-instruction body
  `bl X ; ldr x8,[x0,#0x18] ; ldr x0,[x8,#0x28] ; ret`.
- RTTI: ScriptContext typeinfo name at `0x105ae8cbe`, typeinfo struct at
  `0x10679f1f0`. Three cross-refs lead to derived class typeinfos; vtable
  scan done at runtime in the dylib.

## Build

```bash
./build.sh
```

Outputs:
- `build/macxcutor.dylib`  — injected runtime (ad-hoc signed, library-validation off)
- `build/macxcutor-inject` — CLI injector (ad-hoc signed, DYLD env entitlements)

## Install Roblox side

One time per Roblox install / update:
```bash
sudo ./scripts/sign-roblox.sh
```

What it does:
1. Backs up original `RobloxPlayer` → `RobloxPlayer.orig`.
2. `xattr -dr com.apple.quarantine /Applications/Roblox.app`.
3. Removes Apple's signature.
4. Re-signs ad-hoc with `--options=` (strips hardened runtime) and
   entitlements: `get-task-allow`, `disable-library-validation`,
   `allow-dyld-environment-variables`, `allow-unsigned-executable-memory`,
   `allow-jit`, `disable-executable-page-protection`.

## Run

```bash
# 1. make sure no Roblox process is running
pkill -f RobloxPlayer

# 2. launch via our injector (DYLD_INSERT_LIBRARIES is set for us)
./build/macxcutor-inject

# 3. join a game from the Roblox browser as normal; the dylib sees stepJob

# 4. from another terminal, send a script
python3 gui/macxcutor_cli.py example.luau
```

Where `example.luau` is any Luau source. The dylib logs to
`~/Library/Application Support/macxcutor/log.txt`.

## What v1 actually does

1. Injects into `RobloxPlayer` via `DYLD_INSERT_LIBRARIES` after re-sign.
2. Resolves the ASLR slide against the live image.
3. Fills in statically-known offsets for Luau C API helpers from
   `offsets/0.750.0.7502041.json`.
4. Forces `FFlagLoadStringEnabled` byte to `1` at `0x106dc9378 + slide`.
5. Installs an inline arm64 trampoline on `TaskScheduler::stepJob` so our
   `drain_and_run` runs each frame on Roblox's main worker.
6. On the first hook invocation, walks the TaskScheduler jobs vector to
   capture a live `lua_State*` and `ScriptContext*`.
7. Finds the identity byte in `lua_State`'s extraspace by scanning for the
   value `2` within the first 96 bytes after `L`.
8. Opens a Unix domain socket at
   `~/Library/Application Support/macxcutor/exec.sock` for the GUI/CLI.

## What v1 does NOT do yet

- `luau_load`, `lua_pcall`, `lua_newthread`, `lua_pushcclosure` are left
  unresolved. The scanner logs their likely addresses by walking
  `luaB_setfenv`'s BL targets but does not bind them for calls. Finishing
  this is next: the addresses are in
  `~/Library/Application Support/macxcutor/log.txt` after one run; drop them
  into `offsets/0.750.0.7502041.json` under `functions`.
- No drawing API. The scheduler hook could install a `CAMetalLayer`
  interpose for an overlay, but v1 does not.
- No SwiftUI GUI — the Python CLI (`gui/macxcutor_cli.py`) is the UI.
- No multi-instance support. One Roblox process at a time.

## Safety

- Backs up the original player binary.
- Does not touch anything outside the Roblox bundle and `~/Library/Application Support/macxcutor/`.
- Drops its socket under `0600` perms owned by you.
- Log file at `~/Library/Application Support/macxcutor/log.txt`.

## License

For killywilly's use. No warranty.
