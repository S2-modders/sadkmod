# wsock32 shim

A proxy `wsock32.dll` that loads mods into the game and reports its crashes. Mods: `docs/writing-mods.md`; the
library both are built on: `README.md`.

`tincat3.dll` imports all of its sockets from `WSOCK32.dll` by ordinal; `SADK.exe` uses `WS2_32.dll`
directly. `WSOCK32.dll` is not a KnownDLL, so Windows loads a copy from the game folder before the system one
(live 2026-10-07: loaded, all exports resolved).

- **Forwarding:** every export is a 6-byte thunk, `JMP DWORD PTR [real_ptrs + 4*i]`, to the system `wsock32.dll`'s
  export of the same ordinal (`gen.py` generates `thunks.S`, `wsock32.def` and `ordinals.h` from `exports.txt`).
  Mods may hook these exports: they carry exactly TinCat's sockets (the `gamebridge` mod hooks `connect`,
  `send`, `listen`, `closesocket`). Mods get the shim's module handle as `sadkmod_api::host_module`.
- **Mod host:** DllMain only opens the log (`wsock32_shim.txt` next to the game exe; mods log there too), loads the
  real `wsock32.dll` and puts a jump on `SADK.exe`'s entry point (the shim is loaded with the process: `SADK.exe`
  imports `tincat3.dll`, which imports `WSOCK32`). The jump runs once on the main thread before any game code: it
  restores the entry point, checks the exe, starts the crash report and loads the mods (`sadk::host::start_mods`),
  then jumps to the real entry point with the stack as the loader left it, so no frame of the shim stays below the
  game's.
- **Crash report:** the shim's own, always loaded with it (below).
- **Settings:** `wsock32_shim.ini` next to the shim (below).
- **Requires the DRM-free `SADK.exe`** (MD5 `d4832bc5103c14f5445471af29b8d778`), also when the file is marked large
  address aware (`sadk::build_md5`: that bit and the PE checksum are left out of the comparison). On any other build
  the shim stays a pure pass-through: no mods, no crash report. The start-up line in `wsock32_shim.txt` says whether
  the exe is large address aware.
- Everything else lives in mods: hosting through the lobby server is the `gamebridge` mod, map sharing
  `assetshare` (both in sadklobby).
- Build (Linux, mingw-w64, Python 3): `make` -> `wsock32.dll` (builds `sadkmod` first; about 1.1 MB, most of it the
  table of the game's function names). `make test` loads it into a test program under Wine (forwarding works, and it
  stays inactive outside `SADK.exe`), then runs the crash report outside the game; `make test-game` runs it in the
  real game (below).
- Install: copy it into the game's `bin` folder, next to `SADK.exe` (SAdK-ServerConfig does this, with the mods).
  Remove it to undo.

## Crash report

`crash.hpp` (handlers and files), `crash_report.cpp` (analysis), `symbols.cpp` (names).

**What it catches.** The game catches a crash on its main thread in `WinMain` with the filter
`Crash_HandleException` S 006e63d0 and writes a small dump (stacks only) and a log of bare addresses, the same two
file names every time (sadk-resurrected `docs/sim/app-shell.md` §3.12). The shim takes that filter over and also
catches what it never sees:

| Path | How |
|---|---|
| a crash on the main thread inside `WinMain` | hook on `Crash_HandleException`; it returns 1, so `WinMain`'s handler (S 00407f3a) still logs `EXCEPTION OCCURED` with the call-stack text at `g_CrashReport` +4, which now holds the cause and the report's path |
| a crash on another thread, or before `WinMain` | the shim's `SetUnhandledExceptionFilter`; a hook on that function keeps it against later callers (the C runtime's start-up sets its own) |
| `__invoke_watson` S 006f25e2, `___report_gsfailure` S 007001bc | they call `UnhandledExceptionFilter` directly, which runs the shim's filter |
| `_abort` S 006fdfcc, `__purecall` S 006f371b, `__amsg_exit` S 006f99ed | hooks; the report is written before the C runtime's message box |

**Files.** In the game's dump folder (`g_CrashDirectory` S 00882808: `-log_path`, or `<My Documents>\SAdK\dumps`,
also before the game has set it): `crash_<time>.zip` with `crashlog_<time>.txt`, `crashdump_<time>.dmp`, the
session's errors file if there is one, `Logfile_0.txt` and `wsock32_shim.txt`. The ZIP is written as
`crash_<time>.zip.tmp` and renamed when complete; the loose files are deleted then, and stay if packing fails. The
newest 5 crashes (`Keep`) and 10 errors files are kept. The dump is a minidump carrying the crash log as its
comment stream, of the kind `Dump` in `wsock32_shim.ini` names; every kind has the memory layout, handles, thread
times and unloaded modules, and DbgHelp gets fewer parts when it refuses some:
- `small` (the default): the stacks of every thread, the memory their values point to (DbgHelp takes 1 KB around
  each pointer it finds on a stack), the threads' PEB and TEB, and the global variables (writable sections) of the
  modules from the game folder: `SADK.exe`, `tincat3.dll` and the game's other DLLs, the shim, the mods. A callback
  (`small_dump_filter`) leaves out those of Windows and the drivers. Measured on Windows 11 (build 26300) with the
  tests' program: 0.65 MB, 40 KB packed, against 52 MB and 18 MB for `full`; the program's and the mod's writable
  sections are in it whole, none of the 27 system DLLs'. Under Wine the dump has the stacks only (Wine's DbgHelp
  ignores the other flags): 18 KB. [TODO] its size in the real game on Windows.
- `full`: all of the game's memory, every object. Players' reports on Windows: 357 to 431 MB dumps written in 3 to
  5 s and packed in 15 s when the game closed, 1.8 GB written in 7 s and packed in 34 s in a late match; under Wine
  with the game in its start-up 173 MB, 57 MB packed.
- `none`: no dump; the crash log says `Dump: none`.

The shim loads the system's `dbghelp.dll` by its path: the game's own copy in `bin` (6.5, 2005) cannot write all of
a dump.

**Settings.** `bin\wsock32_shim.ini` (`settings.cpp`), read once at start-up (by the crash helper too). The shim
writes it with the defaults and a line on each setting when it is missing (logged in `wsock32_shim.txt`); a player
who deletes it gets the defaults back. The start-up line of the crash report in `wsock32_shim.txt` shows what was
read.

| Section, key | Values | Default |
|---|---|---|
| `[CrashReport] Dump` | `small`, `full`, `none` (above); anything else is logged and read as `small` | `small` |
| `[CrashReport] Keep` | how many crash reports the dump folder keeps (ZIPs, and loose files of reports that could not be packed); at least 1 | `5` |

**The crash helper.** In the game the dump and the ZIP are written by a second `SADK.exe`, started with
`-sadkmod-crash-helper <pid> <thread> <exception pointers> <event> "<folder>" <time> "<errors file>"`. The shim
recognises the switch in its entry-point detour and runs the helper instead of the game (`run_helper` never
returns). The helper opens the crashed game, takes over its event (`DuplicateHandle`) and writes the minidump from
outside (`MiniDumpWriteDump` on the game's process, the exception pointers in the game's memory). It adds the
`Dump:` line to the crash log and sets the event; the game then ends. The helper waits up to 30 s for the game to
end, so that the game's logs are complete, and packs the report at below-normal priority. So the game no longer
waits for the packing, and the dump no longer needs the crashed game's address space: one player's game had about
56 MB left, and every dump type failed in-process (0x8007001F). The game starts the helper outside a launcher's
job where the job allows it, so the helper outlives the game. It writes everything itself, as before, when the
helper does not start (no process, or another thread holds the loader lock, which starting a process could wait
for), ends without a dump, or takes more than 2 minutes. Outside the game (the tests' program) there is no helper.

**The cause** (the report's first lines), from the walked call stack:
- the faulting code is a mod's (`<game>\mods\<folder>\…`, its `mod.dll` or a helper DLL): that mod;
- bytes a mod patched (the registry's records): that mod;
- the shim's code: the mod loader;
- in a system DLL: decided by the first frame in the game's, a mod's or the shim's code above it;
- the game's code: a mod frame above it that called the game directly makes it "probably" that mod; a mod frame
  that only passed the call on through its hook (the frame below it is the hooked function, or the next detour on
  it) does not count, so the shim's own frame hook under every frame does not either. Otherwise the game itself.
The report lists the mods and every change to the game's code by owner, so a native crash with mods active can
still be narrowed down by switching them off.

**Changes the mod loader did not make.** For a fatal crash the report compares the code sections of `SADK.exe` and
`tincat3.dll` in memory with their files on disk (only a module at the base its file asks for; the file is read in
64 KB pieces into static buffers, so a crash with the address space used up can still do it). A difference that is
not a hook's JMP or a patch of the registry is listed as `other`, by function name, with its old and new bytes: it
was made by something else in the process, usually another patch that loads as a proxy DLL, or a mod writing past
the registry. If one of those functions is of the same class (the map's `namespace::class`) as a sure frame of the
call stack, a crash that would otherwise be the game's own is blamed on it ("probably a change to the game's code
that the mod loader did not make"). The module list marks the DLLs of the game folder (outside `mods\`, other than
the shim) that carry the name of a Windows DLL and are not Microsoft's, with their version resource: such a proxy
brings in another program's code the way the shim does. Players' installs carry such patches
(`docs/BINARY_PATCHES.md`, third-party patches); one of them made the game crash at every exit.

**The call stack.** The game was built with frame pointer omission and has no symbols, so DbgHelp's walker loses
frames. The shim walks it itself: a function of the Ghidra map keeps EBP as its frame pointer only if it starts with
`PUSH EBP; MOV EBP,ESP` and the crash lies past that (a system DLL's function: by its exports). sadkmod's code keeps
frames (`-fno-omit-frame-pointer` in `pch.mk`) except in leaf functions; a mod built before that is recognised by the
prologue of its exported `sadkmod_init`, and its frame pointer is then followed only where a direct call proves the
step. Without a frame the next return address above ESP is taken: first
one whose direct call provably leads to the function, else the nearest whose call could have. For the game's code
the proof is the call's target (through JMP thunks) being the entry of the function the map puts the address in; a
target elsewhere shortly before it is only possible (a tail call), so a call of the function before it is not taken
for proof. A frame is marked `?`
when it was found without such evidence (perhaps left over from an earlier call); `?` frames never decide the cause.
Names come from the Ghidra map (`gen_symbols.py`: every function of `SADK.exe` and `tincat3.dll` with its code
ranges, built into the shim compressed, about 0.5 MB), a mod's frames as `mods\<folder>\mod.dll+0x…`, a system
DLL's by its exports.

**Errors the game survives.** A vectored exception handler sees every exception first. One with error severity
raised in the game's, the shim's or a mod's code (a C++ throw by its type information) is copied with its stack;
once it is 300 ms old and no fatal crash claimed it, the report thread writes it with cause and call stack to
`errors_<start of the session>.txt`. Each place is written once and only counted after that; the counts are summed up
when the game closes or crashes. The file is made at the first error. Exceptions that system DLLs raise and catch
themselves are left out.

**The game's log.** A hook on `Log_Printf` S 006e5950 keeps its last 200 lines at every level (the game writes only
level 1 to `Logfile_0.txt`), formatted by the shim: a level the game never formatted must not crash it now, so
strings are read without faulting (`(bad pointer)`) and every other value on its own. A repeated line is counted.

**Threads.** Everything is written by a thread of the shim's own, started with the report, while the crashed
thread waits (a stack overflow leaves it almost no stack); in the game that thread starts the helper and waits for
its dump. A second thread that crashes meanwhile waits for the first report.

**Tests.** `make test`: a test program plays the game, a DLL in `mods\crashmod\` a mod (`tests/crash_test.cpp`,
`tests/crash_mod.cpp`): an error the mod survives twice (one record, "2 times"), a crash in the mod, in the program's
own code, in the program's code called by the mod, in a thread of the mod, and the crash and the call again with the
mod built without frame pointers (`crash_mod_old.dll`), and the native crash once with `Dump = full` and once with
`Dump = none` in `wsock32_shim.ini`; each checked for its cause, the ZIP's content, the dump of the kind asked for
(the small one under 32 MB) and the settings file the shim writes when it is missing (`tests/crash_check.py`).
`make test-game GAME=<install>`: the real `SADK.exe` under Wine and
xvfb, from a folder of links to the install (with a stand-in `PhysXLoader.dll`), crashed by `tests/game/crashtest`
early in its start-up in seven ways (survived error, mod, native, called by the mod, thread, `abort`, pure virtual
call; `tests/game_crash_check.py`) [PROVEN under Wine, 2026-11-12: all seven, causes and names as expected].
[TODO] crashes in a running match on Windows.
