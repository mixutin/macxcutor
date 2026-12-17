# String Anchors for AOB / xref Discovery

These are strings pulled out of the shipped `RobloxPlayer` with `strings -a`. Each one is unique enough to use as a landmark: find the `adrp/add` or `adr` pair that materializes its VA, walk back to the enclosing function, and that function is what the string identifies.

## 1. Luau VM internals (confirms Luau ships complete)

The Luau opcode names and dispatch strings are all present, which means `lvm.cpp`'s `lua_execute` is intact:

- `FALLBACK_GETGLOBAL`
- `INVOKE_FASTPCALL`
- `GETGLOBAL R%d K%d [`
- `FASTPCALL %s L%d`
- `attempt to call missing method '%s' of %s`
- `attempt to compare %s %s %s`
- `attempt to concatenate %s with %s`
- `attempt to index %s with %s`
- `attempt to index %s with '%s'`
- `attempt to index vector with '%s'`
- `attempt to perform arithmetic (%s) on %s`
- `attempt to perform arithmetic (%s) on %s and %s`
- `attempt to yield across metamethod/C-call boundary`
- `#base: interleaved coroutine calls`
- `'setfenv' cannot change environment of given object`
- `ModuleScript cannot resume non-suspended awaiting coroutine`

### Mapping these to functions (upstream Luau source)
- "attempt to call missing method" → `lua_callerror` / namecall fallback in `lvm.cpp`.
- "attempt to compare" / "attempt to concatenate" / "attempt to index" / "attempt to perform arithmetic" → `luaG_typeerror`, `luaG_concaterror`, `luaG_aritherror`, `luaG_ordererror` in `ldebug.cpp`.
- "attempt to yield across metamethod/C-call boundary" → `lua_yield` / `luaD_yield` in `ldo.cpp`.
- "#base: interleaved coroutine calls" → `luaE_resumeerror` or `luaD_resume` in `ldo.cpp`.
- "'setfenv' cannot change environment of given object" → `luaB_setfenv` in `lbaselib.cpp`.

These give a direct xref path to the core VM entry points (`luaD_pcall`, `luaD_rawrunprotected`, `luaD_call`, `lua_resume`) because they are used right after the `lua_pushfstring(…error…)`.

## 2. Roblox engine singletons

- `DataModel`, `DataModel Loading %s`, `DataModel::saveHelper`, `DataModel is expired`, `DataModel is null`, `DataModel.OnClose (deprecated)` — anchors to `DataModel::DataModel` constructor, `DataModel::saveHelper`, `DataModel::close`.
- `TaskScheduler::Job: ` — anchor to `TaskScheduler::stepJob` / `Job::step`.
- `RBX::IMessageBus` — service registry base class.
- `RBX::worker_thread`, `RBX::Time::sleep` — scheduler worker entry points.
- `[FLog::PluginLoadingEnhanced] Plugin '{}' script '{}' being passed to launchPluginCoroutineFromSource` — anchor to `launchPluginCoroutineFromSource` which calls `luau_load` right after.
- `LuauHeapMemoryReport::processCoroutineBody` — anchor to the heap-report path which touches every `lua_State*` via `global_State::allgc`.

## 3. ScriptContext (less visible — single string hit)

`strings -a` shows service-config references but not `ScriptContext::` directly in these passes. Probing more precisely (next run):

```bash
strings -a /Applications/Roblox.app/Contents/MacOS/RobloxPlayer |
  grep -iE "ScriptContext|getLuaState|identity|getCapability" > scriptcontext_anchors.txt
```

This is where the live process memory becomes more useful than the binary strings dump — ScriptContext vtable entries get their names from mangled RTTI in `__DATA.__objc_classname` / `__TEXT.__cstring`, not the C++ typeinfo (Roblox strips typeinfo on Mac the same way they do on Windows).

## 4. FFlag names (useful as FFlag table anchors)

- `LoadStringEnabled`, `ModStudioBlockAllHttpCallsEnabled`, `DataModelAPIUsageMetricsThrottle`, `AnimationTrackStopCalledFromAnimateCount`, many more.

Finding `LoadStringEnabled`'s string VA and xref'ing gives you `RBX::FFlagsLoadStringEnabled`'s address table entry, which in turn gives you the FFlag registry — useful because the registry is indexed by hashes that match Roblox DevForum'd public FFlag names.

## 5. Metrics / telemetry hooks (defang candidates)

- `HttpRbxApiService::isHttpCallAllowedToUrl` — where "allow" decisions get made; patching the ret value bypasses the client-side allowlist for HTTP access.
- `BatchManager::httpCallback` — telemetry queue.
- `SignalRCoreHubConnectionStopCalledCount_OSX` — platform-named counter.

## Workflow to turn a string into a function

1. `strings -t x <binary> | grep -F '<unique anchor>'` → file offset.
2. Add `__TEXT` file offset base to get the VA (`0x100000000` + file offset is the on-disk VA; at runtime add slide).
3. Scan `__TEXT.__text` (`0x1000021c0` … `0x1053985b4`) for `ADRP/ADD` (or `ADR`) that materializes the VA. The first such pair is almost always inside the function that uses the string. (For Roblox's build, the anchor string often lives in `__cstring` at >0x105398754.)
4. Walk backwards to the previous `stp x29, x30, [sp, …]` or `sub sp, sp, #…` — that's the function prologue → function entry.
5. Record `entry - __TEXT.base - slide` as the file-relative offset. This is what goes into `offsets.json`.

## Scripted version

`tools/scan_offsets.py` (next doc) implements this. It uses `capstone` to disassemble and resolve adrp/add pairs. No Ghidra needed for anchor-string resolution.
