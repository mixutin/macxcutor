# Build and run

## Build artifacts

```
$ ./build.sh
[+] building dylib
clang++ ... -c bootstrap.cpp
clang++ ... -c scheduler_hook.cpp
clang++ ... -c scanner.cpp
clang++ ... -c ipc.cpp
clang++ ... -c script.cpp
clang++ ... -c identity.cpp
clang++ -dynamiclib -arch arm64 ... -o ../build/macxcutor.dylib *.o
codesign --force --sign - --entitlements ../scripts/dylib.entitlements --options= ../build/macxcutor.dylib
built ../build/macxcutor.dylib

[+] building loader
clang -O2 -Wall -arch arm64 -o ../build/macxcutor-inject macxcutor-inject.c
codesign --force --sign - --entitlements inject.entitlements --options= ../build/macxcutor-inject
built ../build/macxcutor-inject

[+] copying offsets → ~/Library/Application Support/macxcutor/offsets.json
[+] done
```

Produced:
- `build/macxcutor.dylib` — 56 KiB, Mach-O arm64, ad-hoc signed, entitlements:
  `cs.disable-library-validation`, `cs.allow-unsigned-executable-memory`, `cs.allow-jit`.
- `build/macxcutor-inject` — 34 KiB, Mach-O arm64, ad-hoc signed, entitlements:
  `cs.allow-dyld-environment-variables`, `cs.disable-library-validation`.

## Re-sign Roblox

```
$ sudo ./scripts/sign-roblox.sh
[+] backing up original RobloxPlayer
[+] stripping quarantine
[+] stripping signature
[+] ad-hoc resign
[+] verifying
Executable=/Applications/Roblox.app/Contents/MacOS/RobloxPlayer
Identifier=RobloxPlayer-55...
Format=Mach-O thin (arm64)
CodeDirectory v=... flags=0x3(host,adhoc) ...
Signature=adhoc
[Dict]
    [Key] com.apple.security.get-task-allow
    [Value] [Bool] true
    [Key] com.apple.security.cs.disable-library-validation
    [Value] [Bool] true
    [Key] com.apple.security.cs.allow-dyld-environment-variables
    [Value] [Bool] true
    ...
```

After this, launching `RobloxPlayer` directly still works normally (nothing
observable changed to the game). The difference is:

- `DYLD_INSERT_LIBRARIES` is honored.
- Unsigned / third-party dylibs load.
- `task_for_pid` would work if we needed it (we don't — env-var injection is
  enough).

## Attach

```
$ pkill -f RobloxPlayer
$ ./build/macxcutor-inject
spawned pid=NNNN with dylib=/Users/lollygags/Desktop/secretsauce/macxcutor/build/macxcutor.dylib
```

Join a game from the Roblox browser or from the player's own flow.

## Observe

```
$ tail -f ~/Library/Application\ Support/macxcutor/log.txt
[ctor] loaded pid=NNNN
[boot] worker start
[boot] image[0] /Applications/Roblox.app/Contents/MacOS/RobloxPlayer base=0x100000000 slide=0x0
[boot] applied static offsets (slide 0x0)
[scan] luaB_setfenv BL count=11
[scan]   BL[0] -> 0x1024ae3b4 (rel 0x1024ae3b4)   # luaL_checktype
[scan]   BL[1] -> 0x1024b026c (rel 0x1024b026c)   # getfunc
[scan]   BL[2] -> 0x1024a8efc (rel 0x1024a8efc)   # luaL_checkint-like
[scan]   BL[3] -> 0x1024aafbc (rel 0x1024aafbc)   # lua_pushvalue
[scan]   BL[4] -> 0x1024a9168 (rel 0x1024a9168)   # lua_isnumber
[scan]   BL[5] -> 0x1024a9544 (rel 0x1024a9544)   # lua_tonumberx
[scan]   BL[6] -> 0x1024aa7fc (rel 0x1024aa7fc)   # lua_tothread
[scan]   BL[7] -> 0x1024a8d08 (rel 0x1024a8d08)   # lua_pushthread (or similar)
[scan]   BL[8] -> 0x1024ab8b0 (rel 0x1024ab8b0)   # lua_setfenv
[scan]   BL[9] -> 0x1024a9070 (rel 0x1024a9070)   # lua_iscfunction
[scan]   BL[10]-> 0x1024ab8b0 (rel 0x1024ab8b0)   # lua_setfenv (reentry)
[scan] micro-bridge sig hit: 0x1014e5af8
[boot] FFlagLoadStringEnabled forced -> 1
[hook] target 0x1029616f4
[hook] installed -> 0x... (tramp 0x...)
[ipc] listening on /Users/.../exec.sock
[boot] online
```

When a game joins and TaskScheduler begins stepping jobs, the hook fires:

```
[hook] captured L=0x16... sc=0x12... via job=0x11...
[identity] candidate off=0x2c value=2
```

(The exact offsets depend on this specific Roblox build. Slide is 0x0 in the
example because PIE is disabled on re-sign; usually ASLR adds a nonzero
slide.)

## Send a script

```
$ cat example.luau
print("ollie on mac")
print(game:GetService("Players").LocalPlayer.Name)

$ python3 gui/macxcutor_cli.py example.luau
queued
```

The dylib logs:
```
[ipc] accept fd=5
[ipc] script enqueued len=73
[script] [v1-stub] run len=73 first80=print("ollie on mac")...
```

## v1 → v2 next steps

1. Confirm the last few Luau API addresses by reading the scanner log.
2. Add them to `offsets/0.750.0.7502041.json` under `functions.lua_pcall`,
   `functions.lua_newthread`, `functions.luau_load`, etc.
3. Rebuild. `bootstrap.cpp :: apply_offsets()` will bind them.
4. Replace the stub in `script.cpp :: run_script_sync()` with real
   `luau_compile → luau_load → lua_pcall` flow.
5. Add drawing API via Metal command-buffer interposing.
