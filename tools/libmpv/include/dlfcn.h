// What FFmpeg's `ladspa` filter needs of POSIX's dlfcn.h, on Windows: it loads EchoPlay's voice cleaner (tools/voice).
// "./name.dll" is looked for beside the program, and only there: never in the folder the program happens to run in.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <string.h>
#include <wchar.h>
#include <windows.h>

#define RTLD_LOCAL 0
#define RTLD_NOW 0

static inline void *dlopen(const char *name, int flags)
{
    wchar_t path[1024];
    DWORD size;
    (void)flags;
    if (name[0] != '.' || name[1] != '/' || strchr(name + 2, '/') || strchr(name + 2, '\\')) return NULL;
    size = GetModuleFileNameW(NULL, path, 1024);
    if (size == 0 || size >= 1024) return NULL;
    while (size > 0 && path[size - 1] != L'\\') --size;
    if (!MultiByteToWideChar(CP_UTF8, 0, name + 2, -1, path + size, (int)(1024 - size))) return NULL;
    return (void *)LoadLibraryExW(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
}
static inline void *dlsym(void *module, const char *name) { return (void *)GetProcAddress((HMODULE)module, name); }
static inline int dlclose(void *module) { return !FreeLibrary((HMODULE)module); }
static inline const char *dlerror(void) { return "not found"; }
