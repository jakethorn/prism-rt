#include "delay_load.h"

#if defined(_WIN32) && defined(PRISM_DELAY_LOAD)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <delayimp.h>

#include <string>

namespace prism::delay_load {
namespace {

HMODULE LoadModule(const char* name)
{
    if (HMODULE loaded = GetModuleHandleA(name)) return loaded;
    // prism.dll's directory first: a front end may load it from a directory
    // that is not on the DLL search path (a USD plug-in directory).
    HMODULE self = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&LoadModule), &self)) {
        std::wstring path(MAX_PATH, L'\0');
        DWORD length = 0;
        while ((length = GetModuleFileNameW(self, path.data(), DWORD(path.size()))) == path.size())
            path.resize(path.size() * 2);
        path.resize(length);
        const size_t slash = path.find_last_of(L"\\/");
        if (slash != std::wstring::npos) {
            path.resize(slash + 1);
            for (const char* c = name; *c; ++c) path.push_back(wchar_t(*c));
            if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
                if (HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH))
                    return module;
        }
    }
    if (HMODULE module = LoadLibraryA(name)) return module;
    // Directories added with AddDllDirectory (Python's os.add_dll_directory:
    // a wheel whose libraries live in another package), which the plain
    // search above does not include.
    return LoadLibraryExA(name, nullptr, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
}

FARPROC WINAPI Notify(unsigned reason, PDelayLoadInfo info)
{
    if (reason == dliNotePreLoadLibrary && info && info->szDll)
        return reinterpret_cast<FARPROC>(LoadModule(info->szDll));
    return nullptr;
}

} // namespace

bool Load(const char* name) { return LoadModule(name) != nullptr; }

} // namespace prism::delay_load

extern "C" const PfnDliHook __pfnDliNotifyHook2 = prism::delay_load::Notify;

#else

namespace prism::delay_load {
bool Load(const char*) { return true; }
} // namespace prism::delay_load

#endif
