/*
 * File: tests/corpus/dl_module/main.c
 * Purpose: Host that opens extension modules by a path it computes at run time (next to itself, in modules/), as language runtimes do
 * Author: Akilesh
 * Date: 2026-12-01
 *
 * Differential test: the modules are not named at link time, and the path to each is built from the program's own location and
 * a name held in a table. The same program runs on Linux and, translated with --plugin-dir naming the modules' directory, on
 * Windows. It checks opening by computed path, the Init_ entry point, calls into the module, a name that does not exist, a second
 * module, and closing (dlclose returns success; it does not unload, so no destructors are tested).
 */

#include <dlfcn.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef void (*InitFunction)(void);
typedef int (*CallFunction)(int);

static int g_registered;

void host_register(const char *name, int version)
{
    g_registered++;
    printf("register: %s v%d (%d)\n", name, version, g_registered);
}

static int module_path(const char *name, char *out, size_t size)
{
    char self[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (length <= 0) {
        return 0;
    }
    self[length] = '\0';
    char *slash = strrchr(self, '/');
    if (slash == NULL) {
        return 0;
    }
    *slash = '\0';
    return snprintf(out, size, "%s/modules/%s.so", self, name) < (int)size;
}

static void *load_module(const char *name)
{
    char path[PATH_MAX];
    if (!module_path(name, path, sizeof(path))) {
        printf("load %s: no path\n", name);
        return NULL;
    }
    void *handle = dlopen(path, RTLD_LAZY | RTLD_GLOBAL);
    printf("load %s: %s\n", name, handle != NULL ? "ok" : "failed");
    if (handle == NULL) {
        return NULL;
    }
    char entry[64];
    snprintf(entry, sizeof(entry), "Init_%s", name);
    InitFunction init = (InitFunction)dlsym(handle, entry);
    printf("entry %s: %s\n", entry, init != NULL ? "found" : "missing");
    if (init != NULL) {
        init();
    }
    return handle;
}

static void call_module(void *handle, const char *name)
{
    char symbol[64];
    snprintf(symbol, sizeof(symbol), "%s_call", name);
    CallFunction call = (CallFunction)dlsym(handle, symbol);
    if (call == NULL) {
        printf("call %s: missing\n", symbol);
        return;
    }
    printf("call %s: %d %d\n", symbol, call(4), call(4));
}

int main(void)
{
    static const char *const names[] = {"ext_alpha", "ext_beta"};
    void *handles[2];
    for (int i = 0; i < 2; i++) {
        handles[i] = load_module(names[i]);
        if (handles[i] != NULL) {
            call_module(handles[i], names[i]);
        }
    }
    void *missing = load_module("ext_gamma");
    printf("missing: handle=%s\n", missing != NULL ? "set" : "null");
    for (int i = 0; i < 2; i++) {
        printf("close %s: %d\n", names[i], dlclose(handles[i]));
    }
    puts("done");
    return 0;
}
