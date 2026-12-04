/*
 * File: shim/path.c
 * Purpose: Map Linux paths onto Windows paths: /tmp, /run, /dev/null, /proc/self/exe, drive paths, separators and the AppDir as the system root
 * Author: Akilesh
 * Date: 2026-12-04
 */

#include "args.h"
#include "fd.h"
#include "fork.h"
#include "libc_abi.h"

#define SEPARATOR_LINUX '/'
#define SEPARATOR_WINDOWS '\\'

static int utf8_to_wide(const char *text, wchar_t *out, size_t out_count)
{
    int written = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, out, (int)out_count);
    return written > 0 ? 0 : shim_fail(GetLastError() == ERROR_INSUFFICIENT_BUFFER ? LINUX_ENAMETOOLONG : LINUX_EINVAL);
}

static int has_prefix(const char *path, const char *prefix)
{
    size_t length = (size_t)lstrlenA(prefix);
    return strncmp(path, prefix, length) == 0 && (path[length] == '\0' || path[length] == SEPARATOR_LINUX);
}

/* The directory standing in for /run: runtime sockets (D-Bus session bus, X, Wayland) live under it. */
#define RUN_SUBDIRECTORY L"crossport-run\\"

/* Places `tail` (what follows the virtual directory) under the Windows temp directory and `subdirectory`. */
static int map_under_temp(const char *tail, const wchar_t *subdirectory, wchar_t *out, size_t out_count)
{
    wchar_t temp[MAX_PATH + 1];
    DWORD length = GetTempPathW(MAX_PATH, temp);
    if (length == 0 || length >= MAX_PATH) {
        return shim_fail(LINUX_ENOENT);
    }
    wchar_t rest[MAX_PATH];
    if (*tail == SEPARATOR_LINUX) {
        tail++;
    }
    if (utf8_to_wide(tail, rest, MAX_PATH) != 0) {
        return -1;
    }
    if ((size_t)length + (size_t)lstrlenW(subdirectory) + (size_t)lstrlenW(rest) >= out_count) {
        return shim_fail(LINUX_ENAMETOOLONG);
    }
    lstrcpyW(out, temp);
    lstrcatW(out, subdirectory);
    lstrcatW(out, rest);
    return 0;
}

/* argv[0] has no ".exe" and so names no file. A program that looks itself up by it (cmake finds its data from the path it was started by)
 * must reach the executable, so the absolute name it was given maps to the real file. A relative argv[0] is left alone: it could name anything. */
static int is_program_path(const char *path)
{
    const char *program = args_program_path();
    int has_drive_letter = ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':';
    return program != NULL && (path[0] == '/' || has_drive_letter) && strcmp(path, program) == 0;
}

/* Replaces the leading virtual directory with its real Windows location. */
static int map_virtual(const char *path, wchar_t *out, size_t out_count)
{
    if (strcmp(path, "/dev/null") == 0) {
        return lstrcpynW(out, L"NUL", (int)out_count) != NULL ? 0 : shim_fail(LINUX_ENAMETOOLONG);
    }
    if (strcmp(path, "/dev/tty") == 0) {
        return lstrcpynW(out, L"CONIN$", (int)out_count) != NULL ? 0 : shim_fail(LINUX_ENAMETOOLONG);
    }
    if (strcmp(path, "/proc/self/exe") == 0) {
        return GetModuleFileNameW(NULL, out, (DWORD)out_count) > 0 ? 0 : shim_fail(LINUX_ENOENT);
    }
    if (is_program_path(path)) {
        return GetModuleFileNameW(NULL, out, (DWORD)out_count) > 0 ? 0 : shim_fail(LINUX_ENOENT);
    }
    if (has_prefix(path, "/tmp")) {
        return map_under_temp(path + 4, L"", out, out_count);
    }
    if (has_prefix(path, "/run")) {
        return map_under_temp(path + 4, RUN_SUBDIRECTORY, out, out_count);
    }
    if (has_prefix(path, "/var/run")) {
        return map_under_temp(path + 8, RUN_SUBDIRECTORY, out, out_count);
    }
    return 1;
}

LIBC_FN char *sysv_getenv(const char *name);

/* Directories a Linux program expects under the root of its system. A converted AppDir stands in for that root:
 * a path below one of these that exists nowhere else is looked up inside APPDIR (GTK and Arch based AppImages
 * name /usr/share and /usr/lib in their own configuration). */
static const char *const OVERLAY_ROOTS[] = {"/usr", "/etc", "/lib", "/lib64", "/opt", "/var"};

static int is_overlay_path(const char *path)
{
    for (size_t i = 0; i < sizeof(OVERLAY_ROOTS) / sizeof(OVERLAY_ROOTS[0]); i++) {
        if (has_prefix(path, OVERLAY_ROOTS[i])) {
            return 1;
        }
    }
    return 0;
}

/* Returns 0 with the AppDir location in `out` when the path exists there, 1 otherwise. */
static int map_appdir(const char *path, wchar_t *out, size_t out_count)
{
    const char *appdir = sysv_getenv("APPDIR");
    char joined[SHIM_PATH_MAX];
    if (appdir == NULL || !is_overlay_path(path) || (size_t)lstrlenA(appdir) + (size_t)lstrlenA(path) + 1 > sizeof(joined)) {
        return 1;
    }
    lstrcpyA(joined, appdir);
    lstrcatA(joined, path);
    if (shim_path_to_wide(joined, out, out_count) != 0) {
        return 1;
    }
    return GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES ? 0 : 1;
}

/* True for "X:" at the start of a path: a drive letter and a colon. */
static int is_drive_prefix(const wchar_t *text)
{
    return ((text[0] >= L'A' && text[0] <= L'Z') || (text[0] >= L'a' && text[0] <= L'z')) && text[1] == L':';
}

/* In a forked child the process's current-directory handle is not usable, and CreateFileW opens a relative path against that handle
 * (ERROR_INVALID_HANDLE). The current-directory string is intact, so there a relative path is made absolute from it. */
static void make_absolute_in_clone(wchar_t *path, size_t count)
{
    wchar_t full[SHIM_PATH_MAX];
    if (!shim_fork_is_child() || path[0] == SEPARATOR_WINDOWS || is_drive_prefix(path)) {
        return;
    }
    DWORD length = GetFullPathNameW(path, SHIM_PATH_MAX, full, NULL);
    if (length > 0 && length < count) {
        CopyMemory(path, full, ((size_t)length + 1) * sizeof(wchar_t));
    }
}

static int convert_path(const char *linux_path, wchar_t *out, size_t out_count, int is_absolute_wanted)
{
    if (linux_path == NULL || *linux_path == '\0') {
        return shim_fail(LINUX_ENOENT);
    }
    int mapped = map_virtual(linux_path, out, out_count);
    if (mapped <= 0) {
        return mapped;
    }
    if (map_appdir(linux_path, out, out_count) == 0) {
        return 0;
    }
    if (utf8_to_wide(linux_path, out, out_count) != 0) {
        return -1;
    }
    for (wchar_t *at = out; *at != L'\0'; at++) {
        if (*at == SEPARATOR_LINUX) {
            *at = SEPARATOR_WINDOWS;
        }
    }
    if (out[0] == SEPARATOR_WINDOWS && is_drive_prefix(out + 1)) {
        MoveMemory(out, out + 1, ((size_t)lstrlenW(out + 1) + 1) * sizeof(wchar_t));
    }
    if (is_absolute_wanted) {
        make_absolute_in_clone(out, out_count);
    }
    return 0;
}

int shim_path_to_wide(const char *linux_path, wchar_t *out, size_t out_count)
{
    return convert_path(linux_path, out, out_count, 1);
}

int shim_path_to_wide_as_given(const char *linux_path, wchar_t *out, size_t out_count)
{
    return convert_path(linux_path, out, out_count, 0);
}

int shim_path_to_windows(const char *linux_path, char *out, size_t out_size)
{
    wchar_t wide[SHIM_PATH_MAX];
    if (shim_path_to_wide(linux_path, wide, SHIM_PATH_MAX) != 0) {
        return -1;
    }
    return WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)out_size, NULL, NULL) > 0 ? 0
                                                                                           : shim_fail(LINUX_ENAMETOOLONG);
}

int shim_wide_to_linux_path(const wchar_t *wide, char *out, size_t out_size)
{
    char text[SHIM_PATH_MAX];
    if (shim_wide_to_utf8(wide, text, sizeof(text)) != 0) {
        return -1;
    }
    int is_drive = ((text[0] >= 'A' && text[0] <= 'Z') || (text[0] >= 'a' && text[0] <= 'z')) && text[1] == ':';
    size_t prefix = is_drive ? 1 : 0;
    size_t length = strlen(text) + 1;
    if (length + prefix > out_size) {
        return shim_fail(LINUX_ENAMETOOLONG);
    }
    if (is_drive) {
        out[0] = SEPARATOR_LINUX;
    }
    for (size_t i = 0; i < length; i++) {
        out[prefix + i] = text[i] == SEPARATOR_WINDOWS ? SEPARATOR_LINUX : text[i];
    }
    return 0;
}

int shim_wide_to_utf8(const wchar_t *wide, char *out, size_t out_size)
{
    return WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)out_size, NULL, NULL) > 0 ? 0
                                                                                           : shim_fail(LINUX_ENAMETOOLONG);
}
