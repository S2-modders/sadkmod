// The shim's own settings (shim.hpp): wsock32_shim.ini next to the shim, written with its defaults when missing.
#include "shim.hpp"

#include <cstring>

using sadk::log;

namespace shim {

namespace {

// The file as the shim writes it when there is none: every setting with its default and what it does.
const char DEFAULT_TEXT[] =
    "; Settings of the sadkmod shim (wsock32.dll): the mod loader and its crash report.\r\n"
    "; The shim writes this file with the defaults when it is missing: delete it to get them back.\r\n"
    "\r\n"
    "[CrashReport]\r\n"
    "; The memory dump in a crash report (crash_<time>.zip in the game's dump folder, Documents\\SAdK\\dumps):\r\n"
    ";   small  the threads' stacks, the memory they point to, the global variables of the game's own modules,\r\n"
    ";          the memory layout (a few MB)\r\n"
    ";   full   all of the game's memory (several hundred MB to 2 GB): only when asked for one to find a bug\r\n"
    ";   none   no dump, only the crash log and the logs\r\n"
    "Dump = small\r\n"
    "; How many crash reports the dump folder keeps; the oldest go first.\r\n"
    "Keep = 5\r\n";

Settings load()
{
    Settings s;
    s.path = sadk::exe_path();
    s.path.erase(s.path.find_last_of('\\') + 1);   // the folder of SADK.exe and the shim
    s.path += "wsock32_shim.ini";
    if (GetFileAttributesA(s.path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        HANDLE f = CreateFileA(s.path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD w = 0;
        bool ok = f != INVALID_HANDLE_VALUE && WriteFile(f, DEFAULT_TEXT, sizeof DEFAULT_TEXT - 1, &w, nullptr);
        DWORD error = GetLastError();
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        if (ok) log("settings: %s written with the defaults", s.path.c_str());
        else log("settings: %s is missing and cannot be written (error %lu): the defaults", s.path.c_str(), error);
    }
    sadk::Ini ini(s.path);
    std::string dump = ini.get("CrashReport", "Dump", "small");
    if (!_stricmp(dump.c_str(), "full")) s.dump = DumpKind::full;
    else if (!_stricmp(dump.c_str(), "none")) s.dump = DumpKind::none;
    else if (_stricmp(dump.c_str(), "small")) log("settings: [CrashReport] Dump = %s is not small, full or none: small", dump.c_str());
    s.keep = ini.get_int("CrashReport", "Keep", 5);
    if (s.keep < 1) {
        log("settings: [CrashReport] Keep = %d: at least 1 (the report just written)", s.keep);
        s.keep = 1;
    }
    return s;
}

}  // namespace

const Settings &settings()
{
    static const Settings s = load();
    return s;
}

const char *dump_kind_name(DumpKind k)
{
    return k == DumpKind::full ? "full" : k == DumpKind::none ? "none" : "small";
}

}  // namespace shim
