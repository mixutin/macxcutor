# RobloxPlayer 0.750.0.7502041 — Binary Facts

## Identity
- Path: `/Applications/Roblox.app/Contents/MacOS/RobloxPlayer`
- SHA-256: `8f4de8a135a1e41beb5ad748d6770864e04e459093370b49e24820d28882cc21`
- UUID: `012EA8AB-3018-3B6E-9677-02D7AF2A990F`
- Size: `117,013,120` bytes (113 MiB)
- Version string in binary: `0.750.0.7502041`
- Git hash: `d494cdc4abe8531331358a94c32121fd7478195a`

## Mach-O header
- `MH_MAGIC_64`, `ARM64`, `EXECUTE`
- Flags: `NOUNDEFS DYLDLINK TWOLEVEL WEAK_DEFINES BINDS_TO_WEAK PIE MH_HAS_TLV_DESCRIPTORS`
- 59 load commands, 8368 bytes of cmdsize
- **Only arm64**, not arm64e — means no pointer authentication (PAC) on function pointers inside RobloxPlayer itself. Hooks don't need `ptrauth_sign_unauthenticated`.

## Segments

| Segment      | vmaddr          | vmsize          | perm      |
|--------------|-----------------|-----------------|-----------|
| `__PAGEZERO` | `0x0000000000000000` | `0x100000000` | ---       |
| `__TEXT`     | `0x100000000`   | `0x066e4000`    | r-x       |
| `__DATA_CONST` (inside segments listing) | | | r--/rw- |
| `__DATA`     | (after text)    |                 | rw-       |
| `__LINKEDIT` | (end)           |                 | r--       |

Key section inside `__TEXT`:
- `__TEXT.__text` at **`0x1000021c0`**, size **`0x5396594`** (~87 MiB code). This is the main executable code span to scan for AOB signatures.

Additional `__TEXT` sections at `0x105398754`, `0x10539be68`, `0x10539f5a0`, `0x1053aa620`, `0x1053ae3c4`, `0x105aa0000` — Objective-C runtime tables, cstring, const data.

## Base / slide
- `vmaddr 0x100000000` is the on-disk base. ASLR adds a slide at load time.
- At runtime use `_dyld_get_image_vmaddr_slide(0)` (image 0 is the main executable) and `_dyld_get_image_header(0)` to get the live base.
- Add slide to every file-derived VA to get the runtime address.

## Encryption / signing flags (from inspect_macho)
- Mach-O flags bitmap `0x00a18085`
- No encryption segment (`cryptoff == 0`), `__TEXT` not FairPlay-encrypted.
- Signed with hardened runtime by Apple's shipped build — stripped at install time by `sign-roblox.sh`.

## Dependencies (41 total, highlights)
- `/System/Library/Frameworks/Foundation.framework/…/Foundation`
- `/System/Library/Frameworks/Metal.framework/…/Metal`
- `/System/Library/Frameworks/QuartzCore.framework/…/QuartzCore`
- `/System/Library/Frameworks/AVFoundation.framework/…/AVFoundation`
- `/System/Library/Frameworks/IOKit.framework/…/IOKit`
- **`@rpath/libmimalloc.3.dylib`** — bundled next to the binary. Sibling heap allocator. Any dylib injection bootstrap that calls `malloc` ends up going through this.
- CoreML, CoreVideo, UserNotifications, ServiceManagement, AudioToolbox, CoreAudio, CoreMedia, VideoToolbox, AudioUnit, SystemConfiguration, OpenGL, Cocoa.

## Exports
- 7 exports — Roblox stripped most non-platform symbols. Normal Mach-O dynamic exports only (`__mh_execute_header`, etc.). No `lua_*` / `luau_*` / `RBX::*` in the export table.

## Imports
- 1646+ import entries combining dyld_info binds + nm.
- All framework glue. Nothing Luau- or RBX-specific is dynamically bound.

## Stripped-symbol implication
- `nm` returns 0 Lua/Roblox symbols. All identification MUST go through:
  1. **String references** — error messages, FFlag names, log tags, class-name strings → use as anchors; follow xrefs to find the function.
  2. **Objective-C runtime tables** (`__objc_classname`, `__objc_classlist`) — tiny, Cocoa shell only.
  3. **AOB byte signatures** — characteristic constants (`0x05` Luau opcode counts, Lua bytecode magic `0x1b 0x4c`, float magic `0x1.8p9`), prologue patterns from known Luau source.
  4. **Function fingerprints** — unique instruction sequences the C++ compiler produces for small known VM functions.

## Related binaries in the bundle
- `libmimalloc.3.dylib` — 181 KiB heap allocator. Not interesting beyond the fact `free`/`malloc` go through it.
- `RobloxCrashHandler` — crashpad, 11 MiB. Not injected by us.
- `RobloxMenuBar.app/Contents/MacOS/RobloxMenuBar` — tray app.

## Operator-side observation
Roblox is live, PID `37817`, player spawned 2025-12-14 15:04, place `123974602339071` ("baseplate"). Process created `~/Library/Logs/Roblox/0.750.0.7502041_20261214T130413Z_Player_083e2_last.log` — useful to tail for identity / crash correlation while injecting.
