# sadkmod — modding *Die Siedler - Aufbruch der Kulturen* from inside the game

**Want to report a bug or request a feature? Join us in our [Discord Server](https://discord.gg/Gyn5tpeR83)!**

A small C++23 library for code that runs inside `SADK.exe`, as a DLL the game loads, such as the shim
(`shim/`, the mod loader built on it). It gives such code:

- **Typed declarations of the game**, generated from the project's Ghidra map (`sourcemap/`): every named
  function as a callable, hookable object with its calling convention, every struct and class with a layout
  checked against Ghidra's offsets, typed vtables, enums, and named globals.
- **Patches** that state the bytes they replace and only apply where those bytes are found.
- **Hooks**: whole functions through MinHook, or single vtable slots.
- **Mirrors of the MSVC 2005 containers** the game passes around (`std::string`, `vector`, `list`).
- **A verify mode** that runs a mod's patch code against a copy of `SADK.exe` without starting the game.
- **The mod host** (`host.hpp`) and the **mod interface** (`mod.hpp`): the shim loads `<game>\mods\*` with it —
  data file overrides and `mod.dll` code. How to write a mod: `docs/writing-mods.md`.

Only the **DRM-free `SADK.exe`** (MD5 `d4832bc5103c14f5445471af29b8d778`) is described, also when the file is
marked large address aware (`sadk::build_md5`). Every address is specific to that build, so a mod must check
`sadk::exe_is_supported()` before patching or hooking anything.

## Example

```cpp
#include <sadkmod/sadkmod.hpp>
#include <sadkmod/game/sadk_noav/fn/S2CE.hpp>

namespace game = sadk::game;
using Load = sadk::Hook<game::fn::S2CE::CTexture::CreateFromFile>;

// Same signature as the declaration, calling convention included; anything else does not compile.
static bool SADK_THISCALL on_load(game::S2CE::CTexture *tex, void *path, bool single, bool pool, bool full)
{
    auto *name = static_cast<const sadk::msvc::string *>(path);
    sadk::log("loading %.*s", int(name->size), name->data());
    bool ok = Load::original(tex, path, single, pool, full);
    if (ok) sadk::log("  -> %ux%u", tex->width, tex->height);       // typed fields, offsets checked
    return ok;
}

void start()   // e.g. from a thread started in DllMain
{
    sadk::log_open("C:\\mymod.txt");
    if (!sadk::exe_is_supported()) return;
    Load::install(on_load);                       // the log names it: S2CE::CTexture::CreateFromFile
    // a byte patch: expected bytes, replacement, a name for the log
    sadk::patch(0x007e6240, {'a', 'd', '0'}, {'#', 'd', '0'}, "billboard literal");
}
```

Calling a game function is calling its declaration: `game::fn::_malloc(64)`,
`game::fn::NComm_Manager::SendPlayerReadyEvent(mgr, false)`.

## Parts

| Header | What |
|---|---|
| `core.hpp` | `Fn<convention, function type>` (an `Addr` with its type), `Addr` (module, address, name, body), `Var<…>`, `resolve()`, calling convention macros (`SADK_THISCALL`, `SADK_STDCALL`, `SADK_CDECL`, `SADK_FASTCALL`) |
| `hook.hpp` | `Hook<F>::install` / `::original` / `::remove` (MinHook; the log label defaults to the function's name), `hook_slot` for vtables and other function tables |
| `registry.hpp` | the host's record of every hook, table slot and patch with its owner: several detours chain on one function in the mods' load order (folder-name order, whenever each was installed; the host's own last), and any owner's changes can be taken back (`remove_owner`), also from the middle of a chain; `snapshot` lists every change with its owner (for the crash report) |
| `events.hpp` | game events, hooked once by the host and dispatched in load order: `on_frame`, `on_match_enter` (before a match's world is built), `on_match_leave`, `on_session_end` (a network session ends), `on_net_event` (every match-network event); `post(fn)` runs `fn` on the main thread at the next frame, from any thread |
| `calls.hpp` | `calls(where, what)`: every call from one game function to another, as static addresses, found by decoding `where`'s code (the map's body ranges) in the module's file; `patch_calls(where, what, detour, label, expected)` redirects them all |
| `patch.hpp` | `patch`, `patch_call` (the original call target as an address or its declaration), `Bytes` with `call_to` / `jmp_to` / `nops` |
| `msvc.hpp` | `msvc::string` (`small`, `borrow`, `view`), `msvc::owned_string` (text on the game's heap, freed when it goes: for strings the game fills in or keeps), `msvc::vector<T>`, `msvc::list<T>` |
| `ui.hpp` | `ui::room_message(text)`: a line in the pre-game room's chat |
| `mods.hpp` | the host's mods, the same in a mod and in the host: `mods::list`, `add`, `forget`, `activate`, `deactivate`, `free_pending`, `content_hash`, `redirect_mods` |
| `runtime.hpp` | `log` (`log_tap` in the host: every line also to a callback), `game_root` / `game_path`, `file_md5`, `build_md5`, `exe_is_supported`, `Ini`, `mod_settings()`, `proc<T>(dll, name)`, `game_malloc` / `game_free` |
| `verify.hpp` | `map_image`, `verify_with`, `verify_counts` |
| `mod.hpp` | the mod interface: `sadkmod_api` (version 2), `SADKMOD_MAIN(start, version, flags)` and `SADKMOD_STOP` (in `entry.hpp`), the flags `SADKMOD_CLIENT` / `SADKMOD_SERVER` / `SADKMOD_LOBBY`, `mod_name()` / `mod_dir()`; in a mod, `log`, hooks and patches go to the host |
| `host.hpp` | the mod host: `start_mods()` (flags, index, `CreateFile` redirect, lookup of files only a mod has, plain-file decrypt pass-through, mesh-cache redirect, `mod.dll` loading), `add_mod` / `activate` / `deactivate` / `free_pending` / `forget_mod`, `content_hash`, the property-database refill when mods change it, the property scripts mods add (run after the game's `data.lua`), " (modded)" in the hosted game's name; `mods_snapshot` for the crash report |
| `game/sadk_noav/…` | generated: `types.hpp`, `fn/<namespace>.hpp`, `vars.hpp`, `module.hpp`, `all.hpp` |
| `game/tincat3/…` | the same for `tincat3.dll` (namespace `sadk::tincat`) |

## Generated declarations

`gen/gen_game_headers.py` reads `sourcemap/<binary>/types.json.gz` and `sourcemap.json.gz` and writes the
headers into `build/include/sadkmod/game/` (not committed; `make` regenerates them when the sourcemap
changes). Namespaces: `sadk::game` for types, `sadk::game::fn` for functions, `sadk::game::var` for globals,
each followed by the Ghidra namespace or category. For example `S2CE::CTexture::CreateFromFile` becomes
`sadk::game::fn::S2CE::CTexture::CreateFromFile`, and the struct is `sadk::game::S2CE::CTexture`.

- **Bodies**: every function of the map carries its code ranges (`body`, `body_size`: start, end, … from Ghidra; switch
  tables are data and lie outside), which `calls.hpp` decodes.
- **Callable** (`Fn<…>`): named functions whose signature was set by hand or imported in Ghidra, with a
  known calling convention and no struct returned by value. A custom-storage `this` in ECX with stack
  parameters counts as thiscall. Other named functions are **address only** (`Addr`), and the comment
  above each one says why. Exception funclets are left out.
- **Layouts**: every field is placed at Ghidra's offset with explicit padding, and each offset and each size
  is `static_assert`ed, so a layout GCC would place differently does not compile. Unknown field types become
  raw bytes; bit fields are raw bytes with the bits listed in the comment.
- **vtables**: a slot whose Ghidra comment names a callable function gets that function's pointer type, so
  `tex->vftable->CreateFromFile(tex, …)` is typed.
- **Names**: characters that are not valid in C++ become `_`; `operator==` becomes `operator_eq`. Names that are C++
  keywords or macros of the Windows / C runtime headers get a trailing `_`; the macro list comes from the
  compiler, so the headers can be included after `<windows.h>`. Duplicate names in one namespace get
  `_<address>`. The Ghidra category `std` becomes `std_`.
- The signatures are only as good as the Ghidra map. Most names and types come from the mapping run (`[ai]`
  comments with `conf=known / inferred / guess`). Check a function in Ghidra before relying on it.

Every function and global keeps its Ghidra signature and first plate comment as a comment, and carries its Ghidra
name as `.name` (e.g. `fn::S2CE::CTexture::CreateFromFile.name` is `"S2CE::CTexture::CreateFromFile"`), which
`Hook<F>::install` uses as the log label.

`sourcemap/ExportTypesJson.java` (run inside Ghidra, headless) turns a sourcemap's `types.gdt` into
`types.json.gz`; it has to be rerun whenever the sourcemap is exported again.

## ABI rules: GCC code next to MSVC 2005 code

| What | Same in both? |
|---|---|
| struct fields, pointers, `bool` (1 byte) | yes; the generated layouts are checked |
| `this` in ECX, callee-cleaned stack (`SADK_THISCALL`) | yes; the calling convention is part of the type |
| vtables of single inheritance, as structs of function pointers | yes; that is how the declarations model them |
| C++ `virtual` classes, destructors, RTTI, exceptions | **no**: never mirror a game class with `virtual`; mods build with `-fno-exceptions -fno-rtti` |
| `std::string`, `std::vector`, … | **no**: use `sadk::msvc::…` for anything that crosses into the game |
| heap | **separate**: memory the game frees comes from `game_malloc`; never free game memory with our `free` / `delete` |
| C runtime (`FILE *`, `errno`, …) | **separate**: the game's `FILE` is `sadk::game::mbstring_h::FILE`, and only the game's own functions may use it |

## Verify mode

```cpp
static sadk::MappedImage image;
sadk::map_image("SADK.exe", image);
sadk::verify_with(sadk::Module::sadk, &image);
apply_my_patches();                      // unchanged code: patch() only compares, hooks only check the target
sadk::verify_with(sadk::Module::sadk, nullptr);
auto n = sadk::verify_counts();          // n.matched, n.mismatched; details in the log
```

A folder of mods built with `mods.mk` gets this as `make verify`: its `tests/verify_mods.cpp` calls each mod's
start function in verify mode.

## Building

Linux, mingw-w64 (`i686-w64-mingw32-g++`, GCC 13 or later), Python 3:

```
make            # build/libsadkmod.a and the generated headers
make test       # self-test under Wine; with SADK_EXE=<DRM-free SADK.exe> also against the binary
```

A mod compiles with `-std=c++23 -fno-exceptions -fno-rtti -fno-omit-frame-pointer -I<sadkmod>/include
-I<sadkmod>/build/include` and links `<sadkmod>/build/libsadkmod.a` (add `-static-libgcc -static-libstdc++` for a DLL
without runtime dependencies). The frame pointer lets the shim's crash report walk a call stack through the mod's
code (`shim/README.md`, "Crash report").

**A folder of mods.** `mods.mk` builds every mod folder next to the Makefile that includes it, each into
`build/<name>/` (`docs/writing-mods.md`, "Building mods"):

```
SADKMOD ?= ../sadkmod
SADK_PRODUCT ?= <your repository's name>
include $(SADKMOD)/mods.mk
```

**Version resource.** The shim and every `mod.dll` carry one (Properties > Details: publisher, product, version,
description; `gen/version_rc.py`). `SADK_PRODUCT` is the product name, `SADK_VERSION` the version, by default the
date of the last commit of the repository make runs in (`pch.mk`). A release build passes one value of each for all
its binaries, which code signing requires (below).

**Continuous build.** `.github/workflows/build.yml` builds the shim on GitHub's runners (Debian trixie, the same
mingw-w64 GCC 14) for every push and pull request, and signs it for a release (below).

**Precompiled header.** The generated game declarations are about 320,000 lines; parsing them took about 10 s per
source file. `make` builds them once into `build/pch/sadkmod_pch.hpp.gch` (about 20 s, again only after the
declarations are regenerated; never committed: `build/`). sadkmod, the shim and the mods include `pch.mk`, compile
with its shared flags and `-include` the header, so a source file compiles in about a second. `entry.hpp`
(`SADKMOD_MAIN`, reading `SADKMOD_NO_ENTRY`) stays out of it: GCC rejects a precompiled header when a macro it looked
at is defined differently, and the mods' verify build (`mods.mk`) defines that one. The builds run in parallel (`-j<cores>`).

## Status

- Library: the self-test passes under Wine (`make test`: string layouts, MinHook through `Hook<>`, table
  slots, patches, verify mode against the DRM-free `SADK.exe`, the registry: three owners chained on one function
  installed out of order and run in load order, one removed from the middle, chained table slots, patches undone,
  overlapping patches reported as a conflict). All generated headers compile with every layout check passing.
- Mod host: `make test` also runs `tests/test_host.cpp` from a scratch game folder (`docs/writing-mods.md`, "Status").
- The shim on sadkmod (proxy, mod host and crash report: `shim/README.md`); the mods' patches and hook targets (map sharing's 9 patches among them)
  verified in the repositories that hold the mods. In the running game (maintainer's test, 2026-10-08): the shim,
  the mod host and those mods work.

## Code signing policy

Free code signing provided by [SignPath.io](https://about.signpath.io), certificate by
[SignPath Foundation](https://signpath.org). Status: applied for; until the application is granted, the binaries are
unsigned.

- **What is signed:** the mod loader `wsock32.dll` (`shim/`), as built from this repository by the GitHub Actions
  workflow `.github/workflows/build.yml` on GitHub's runners (artifact `mod-loader-signed`). Nothing built anywhere
  else is signed.
- **Approval:** every signing request is approved by hand in SignPath.
- **Committers and reviewers:** [J4n1X](https://github.com/J4n1X), [zocker-160](https://github.com/zocker-160).
  A change from anyone else (a pull request) is reviewed by one of them.
- **Approvers:** [J4n1X](https://github.com/J4n1X).
- **Privacy:** this program will not transfer any information to other networked systems unless specifically
  requested by the user or the person installing or operating it. Its crash report writes files into the game's
  dump folder on the player's computer and sends nothing.

## Third-party

`third_party/minhook/`: [MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu (BSD 2-clause,
`LICENSE.txt`), commit in `VERSION.txt`. Only the 32-bit sources are built.
`third_party/miniz/`: [miniz](https://github.com/richgel999/miniz) 3.1.2 by Rich Geldreich (MIT, `LICENSE`), used by
the shim only (the crash report's ZIP and its table of the game's function names). The generated headers and the
shim's name table contain names, types and addresses only, no game code.

## Related repositories

- [sadklobby](https://github.com/S2-modders/sadklobby): the lobby server, with the mods its players need
  (`gamebridge`, `assetshare`, `billboards`) and the setup tool that installs the shim.
- [SAdK-Resurrected](https://github.com/J4n1X/SAdK-Resurrected): the reverse-engineering project `sourcemap/` is
  exported from, with the documentation of the game's internals and further mods.
