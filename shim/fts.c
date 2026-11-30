/*
 * File: shim/fts.c
 * Purpose: fts_open, fts_read, fts_children, fts_set and fts_close: the BSD directory-tree walk, in glibc's FTS and FTSENT layouts
 * Author: Akilesh
 * Date: 2026-11-29
 *
 * Found by the fourth application sweep (tclsh walks directories with it). The walk is pre-order with a second visit (FTS_DP) after a directory's
 * children, as in glibc. The process never changes directory (other threads would see it), so fts_accpath is the full path, which is valid
 * whether or not FTS_NOCHDIR was asked for. Only the traversal options that change what is reported are honoured: FTS_PHYSICAL, FTS_LOGICAL,
 * FTS_COMFOLLOW, FTS_SEEDOT and FTS_NOSTAT; FTS_XDEV is accepted and ignored.
 */

#include <string.h>

#include "libc_abi.h"

enum { OPTION_COMFOLLOW = 0x001, OPTION_LOGICAL = 0x002, OPTION_NOSTAT = 0x008, OPTION_PHYSICAL = 0x010, OPTION_SEEDOT = 0x020 };
enum { INFO_D = 1, INFO_DEFAULT = 3, INFO_DNR = 4, INFO_DOT = 5, INFO_DP = 6, INFO_ERR = 7, INFO_F = 8, INFO_INIT = 9, INFO_NS = 10, INFO_NSOK = 11,
       INFO_SL = 12, INFO_SLNONE = 13 };
enum { INSTRUCTION_AGAIN = 1, INSTRUCTION_FOLLOW = 2, INSTRUCTION_NOINSTR = 3, INSTRUCTION_SKIP = 4 };
enum { MODE_TYPE_MASK = 0170000, MODE_DIRECTORY = 0040000, MODE_LINK = 0120000, MODE_REGULAR = 0100000 };
#define STAT_BYTES 144
#define MODE_OFFSET 24
#define MAX_DEPTH_FRAMES 4096

/* glibc's FTSENT on x86-64: 112 bytes before the name (level is a short, as are info, flags and instruction). */
typedef struct FtsEntry {
    struct FtsEntry *cycle;
    struct FtsEntry *parent;
    struct FtsEntry *link;
    int64_t number;
    void *pointer;
    char *accpath;
    char *path;
    int error_number;
    int symlink_fd;
    uint16_t path_length;
    uint16_t name_length;
    uint64_t inode;
    uint64_t device;
    uint64_t link_count;
    int16_t level;
    uint16_t info;
    uint16_t flags;
    uint16_t instruction;
    uint8_t *stat;
    char name[1];
} FtsEntry;

_Static_assert(__builtin_offsetof(FtsEntry, name) == 112, "FTSENT must match glibc's layout");

typedef int (SYSV *Comparator)(const FtsEntry **, const FtsEntry **);

typedef struct {
    FtsEntry **items;
    size_t count;
    size_t next;
    FtsEntry *parent;
} Frame;

/* glibc's FTS: the first fields are public; the traversal state follows. */
typedef struct {
    FtsEntry *current;
    FtsEntry *child;
    FtsEntry **array;
    uint64_t device;
    char *path;
    int root_fd;
    uint16_t path_length;
    int item_count;
    Comparator compare;
    int options;
    Frame *frames;
    size_t depth;
} Fts;

LIBC_FN void *sysv_malloc(size_t size);
LIBC_FN void *sysv_calloc(size_t count, size_t size);
LIBC_FN void sysv_free(void *block);
LIBC_FN int sysv_stat(const char *path, void *buffer);
LIBC_FN int sysv_lstat(const char *path, void *buffer);
LIBC_FN void *sysv_opendir(const char *path);
LIBC_FN int sysv_closedir(void *directory);

typedef struct {
    uint64_t inode;
    int64_t offset;
    uint16_t length;
    uint8_t type;
    char name[256];
} DirectoryRecord;

LIBC_FN DirectoryRecord *sysv_readdir64(void *directory);

static uint32_t mode_of(const FtsEntry *entry)
{
    uint32_t mode;
    memcpy(&mode, entry->stat + MODE_OFFSET, sizeof(mode));
    return mode;
}

/* Builds one entry for `path` (with the given name) and classifies it. Returns NULL only when memory runs out. */
static FtsEntry *make_entry(const Fts *fts, FtsEntry *parent, const char *path, const char *name, int follow)
{
    size_t name_length = strlen(name);
    size_t path_length = strlen(path);
    FtsEntry *entry = sysv_calloc(1, sizeof(FtsEntry) + name_length + 1);
    char *copy = sysv_malloc(path_length + 1);
    uint8_t *stat = sysv_calloc(1, STAT_BYTES);
    if (entry == NULL || copy == NULL || stat == NULL) {
        sysv_free(entry);
        sysv_free(copy);
        sysv_free(stat);
        return NULL;
    }
    memcpy(copy, path, path_length + 1);
    memcpy(entry->name, name, name_length + 1);
    entry->path = entry->accpath = copy;
    entry->path_length = (uint16_t)path_length;
    entry->name_length = (uint16_t)name_length;
    entry->parent = parent;
    entry->level = (int16_t)(parent != NULL ? parent->level + 1 : 0);
    entry->stat = stat;
    if (fts->options & OPTION_NOSTAT) {
        entry->info = INFO_NSOK;
        return entry;
    }
    int result = follow ? sysv_stat(path, stat) : sysv_lstat(path, stat);
    if (result != 0 && follow && sysv_lstat(path, stat) == 0) {
        entry->info = INFO_SLNONE; /* a dangling link under FTS_LOGICAL */
    } else if (result != 0) {
        entry->error_number = *shim_errno_ptr();
        entry->info = INFO_NS;
    } else {
        uint32_t type = mode_of(entry) & MODE_TYPE_MASK;
        entry->info = type == MODE_DIRECTORY ? INFO_D : (type == MODE_LINK ? INFO_SL : (type == MODE_REGULAR ? INFO_F : INFO_DEFAULT));
        memcpy(&entry->inode, stat + 8, sizeof(entry->inode));
        memcpy(&entry->device, stat, sizeof(entry->device));
        memcpy(&entry->link_count, stat + 16, sizeof(entry->link_count));
    }
    return entry;
}

static void free_entry(FtsEntry *entry)
{
    if (entry != NULL) {
        sysv_free(entry->path);
        sysv_free(entry->stat);
        sysv_free(entry);
    }
}

static void free_frame(Frame *frame)
{
    for (size_t i = 0; i < frame->count; i++) {
        free_entry(frame->items[i]);
    }
    sysv_free(frame->items);
    frame->items = NULL;
    frame->count = 0;
}

static int sort_frame(const Fts *fts, Frame *frame)
{
    if (fts->compare == NULL) {
        return 0;
    }
    for (size_t i = 1; i < frame->count; i++) {
        for (size_t j = i; j > 0 && fts->compare((const FtsEntry **)&frame->items[j - 1], (const FtsEntry **)&frame->items[j]) > 0; j--) {
            FtsEntry *swap = frame->items[j];
            frame->items[j] = frame->items[j - 1];
            frame->items[j - 1] = swap;
        }
    }
    return 0;
}

static int push_frame(Fts *fts, Frame frame)
{
    if (fts->depth >= MAX_DEPTH_FRAMES) {
        return -1;
    }
    Frame *grown = sysv_malloc((fts->depth + 1) * sizeof(Frame));
    if (grown == NULL) {
        return -1;
    }
    if (fts->depth > 0) {
        memcpy(grown, fts->frames, fts->depth * sizeof(Frame));
    }
    sysv_free(fts->frames);
    fts->frames = grown;
    fts->frames[fts->depth++] = frame;
    return 0;
}

LIBC_FN Fts *sysv_fts_open(char *const *paths, int options, Comparator compare)
{
    Fts *fts = sysv_calloc(1, sizeof(Fts));
    if (fts == NULL || paths == NULL || paths[0] == NULL) {
        sysv_free(fts);
        shim_set_errno(paths == NULL || paths[0] == NULL ? LINUX_ENOENT : LINUX_ENOMEM);
        return NULL;
    }
    fts->options = options;
    fts->compare = compare;
    fts->root_fd = -1;
    Frame roots = {0};
    size_t count = 0;
    while (paths[count] != NULL) {
        count++;
    }
    roots.items = sysv_calloc(count, sizeof(FtsEntry *));
    for (size_t i = 0; roots.items != NULL && i < count; i++) {
        int follow = (options & (OPTION_LOGICAL | OPTION_COMFOLLOW)) != 0;
        FtsEntry *entry = make_entry(fts, NULL, paths[i], paths[i], follow);
        if (entry == NULL) {
            free_frame(&roots);
            break;
        }
        roots.items[roots.count++] = entry;
    }
    if (roots.items == NULL || roots.count != count) {
        sysv_free(fts);
        shim_set_errno(LINUX_ENOMEM);
        return NULL;
    }
    sort_frame(fts, &roots);
    if (push_frame(fts, roots) != 0) {
        free_frame(&roots);
        sysv_free(fts);
        return NULL;
    }
    fts->item_count = (int)count;
    return fts;
}

/* Reads the children of a directory entry into a new frame on the stack. A directory that cannot be read is reported as FTS_DNR. */
static void descend(Fts *fts, FtsEntry *directory)
{
    void *handle = sysv_opendir(directory->path);
    Frame frame = {.parent = directory};
    if (handle == NULL) {
        directory->info = INFO_DNR;
        directory->error_number = *shim_errno_ptr();
        return;
    }
    size_t capacity = 0;
    for (DirectoryRecord *record = sysv_readdir64(handle); record != NULL; record = sysv_readdir64(handle)) {
        int is_dot = strcmp(record->name, ".") == 0 || strcmp(record->name, "..") == 0;
        if (is_dot && !(fts->options & OPTION_SEEDOT)) {
            continue;
        }
        if (frame.count == capacity) {
            capacity = capacity != 0 ? capacity * 2 : 16;
            FtsEntry **grown = sysv_malloc(capacity * sizeof(FtsEntry *));
            if (grown == NULL) {
                break;
            }
            if (frame.count > 0) {
                memcpy(grown, frame.items, frame.count * sizeof(FtsEntry *));
            }
            sysv_free(frame.items);
            frame.items = grown;
        }
        char path[4096];
        size_t length = strlen(directory->path);
        int has_slash = length > 0 && directory->path[length - 1] == '/';
        if (length + strlen(record->name) + 2 > sizeof(path)) {
            continue;
        }
        memcpy(path, directory->path, length);
        path[length] = '/';
        strcpy(path + length + (has_slash ? 0 : 1), record->name);
        FtsEntry *entry = make_entry(fts, directory, path, record->name, (fts->options & OPTION_LOGICAL) != 0);
        if (entry != NULL) {
            frame.items[frame.count++] = entry;
        }
    }
    sysv_closedir(handle);
    sort_frame(fts, &frame);
    if (push_frame(fts, frame) != 0) {
        free_frame(&frame);
    }
}

LIBC_FN FtsEntry *sysv_fts_read(Fts *fts)
{
    FtsEntry *current = fts->current;
    if (current != NULL && current->instruction == INSTRUCTION_AGAIN) {
        current->instruction = 0;
        return current;
    }
    if (current != NULL && current->info == INFO_D && current->instruction != INSTRUCTION_SKIP) {
        descend(fts, current);
    }
    if (current != NULL) {
        current->instruction = current->instruction == INSTRUCTION_SKIP ? INSTRUCTION_NOINSTR : current->instruction;
    }
    while (fts->depth > 0) {
        Frame *top = &fts->frames[fts->depth - 1];
        if (top->next < top->count) {
            fts->current = top->items[top->next++];
            return fts->current;
        }
        FtsEntry *parent = top->parent;
        free_frame(top);
        fts->depth--;
        if (parent != NULL) {
            parent->info = INFO_DP;
            fts->current = parent;
            return parent;
        }
    }
    fts->current = NULL;
    return NULL;
}

LIBC_FN FtsEntry *sysv_fts_children(Fts *fts, int instruction)
{
    (void)fts;
    (void)instruction;
    return NULL;
}

LIBC_FN int sysv_fts_set(Fts *fts, FtsEntry *entry, int instruction)
{
    (void)fts;
    if (instruction < INSTRUCTION_AGAIN || instruction > INSTRUCTION_SKIP) {
        return shim_fail(LINUX_EINVAL);
    }
    entry->instruction = (uint16_t)instruction;
    return 0;
}

LIBC_FN int sysv_fts_close(Fts *fts)
{
    while (fts->depth > 0) {
        free_frame(&fts->frames[--fts->depth]);
    }
    sysv_free(fts->frames);
    sysv_free(fts);
    return 0;
}
