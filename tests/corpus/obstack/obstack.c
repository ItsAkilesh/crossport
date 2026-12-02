/*
 * File: tests/corpus/obstack/obstack.c
 * Purpose: Exercise GNU obstacks the way GNU as and grep use them: allocation, growing an object byte by byte and in blocks, finishing it,
 *          the size and address macros that read struct obstack directly, chunk growth across many chunks, and freeing back to an object
 * Author: Akilesh
 * Date: 2026-12-01
 *
 * Every line printed is deterministic (sizes and contents, never addresses), so the Linux and translated runs compare byte for byte.
 */

#define _GNU_SOURCE
#include <obstack.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define obstack_chunk_alloc malloc
#define obstack_chunk_free free

#define SMALL_CHUNK 64
#define MANY_OBJECTS 500
#define OBJECT_BYTES 37
#define BIG_BLOCK 5000

static int g_failures;

static void *chunk_function(long length)
{
    return malloc((size_t)length);
}

static void chunk_release(void *chunk)
{
    free(chunk);
}

static void expect(int condition, const char *what)
{
    printf("%s: %s\n", what, condition ? "ok" : "FAILED");
    g_failures += condition ? 0 : 1;
}

static void test_alloc_and_finish(struct obstack *stack)
{
    char *first = obstack_alloc(stack, 10);
    memcpy(first, "0123456789", 10);
    char *second = obstack_alloc(stack, 5);
    memcpy(second, "abcde", 5);
    expect(memcmp(first, "0123456789", 10) == 0 && memcmp(second, "abcde", 5) == 0, "two allocations keep their bytes");
    expect(obstack_object_size(stack) == 0, "nothing is growing after alloc");
}

static void test_grow_by_byte_and_block(struct obstack *stack)
{
    for (int i = 0; i < 200; i++) {
        obstack_1grow(stack, (char)('a' + i % 26));
    }
    obstack_grow(stack, "|block|", 7);
    obstack_blank(stack, 3);
    expect(obstack_object_size(stack) == 210, "object size after 200 bytes, a block and a blank");
    char *object = obstack_finish(stack);
    expect(memcmp(object, "abcdefghijklmnopqrstuvwxyz", 26) == 0 && memcmp(object + 200, "|block|", 7) == 0, "a grown object is contiguous across chunk growth");
    expect(obstack_object_size(stack) == 0, "finish resets the growing object");
}

static void test_copy_helpers(struct obstack *stack)
{
    char *copy = obstack_copy0(stack, "hello", 5);
    expect(strcmp(copy, "hello") == 0, "obstack_copy0 appends a terminator");
    char *plain = obstack_copy(stack, "world", 5);
    expect(memcmp(plain, "world", 5) == 0, "obstack_copy");
}

static void test_many_objects_and_free_back(struct obstack *stack)
{
    void *mark = obstack_alloc(stack, 1);
    size_t checksum = 0;
    for (int i = 0; i < MANY_OBJECTS; i++) {
        unsigned char *object = obstack_alloc(stack, OBJECT_BYTES);
        memset(object, i & 0xff, OBJECT_BYTES);
        checksum += object[OBJECT_BYTES - 1];
    }
    printf("checksum of the last bytes: %zu\n", checksum);
    void *big = obstack_alloc(stack, BIG_BLOCK);
    memset(big, 7, BIG_BLOCK);
    expect(((unsigned char *)big)[BIG_BLOCK - 1] == 7, "a block larger than a chunk");
    obstack_free(stack, mark);
    char *after = obstack_alloc(stack, 4);
    memcpy(after, "done", 4);
    expect(memcmp(after, "done", 4) == 0, "allocation after freeing back to an object");
}

static void test_next_free_and_room(struct obstack *stack)
{
    obstack_grow(stack, "xyz", 3);
    expect((char *)obstack_next_free(stack) - (char *)obstack_base(stack) == 3, "next_free minus base is the object size");
    expect(obstack_room(stack) > 0, "room is positive");
    obstack_finish(stack);
}

int main(void)
{
    struct obstack stack;
    obstack_init(&stack);
    test_alloc_and_finish(&stack);
    test_grow_by_byte_and_block(&stack);
    test_copy_helpers(&stack);
    test_many_objects_and_free_back(&stack);
    test_next_free_and_room(&stack);
    obstack_free(&stack, NULL);

    struct obstack small;
    _obstack_begin(&small, SMALL_CHUNK, 8, chunk_function, chunk_release);
    for (int i = 0; i < 100; i++) {
        obstack_1grow(&small, 'q');
        if (i % 10 == 9) {
            obstack_1grow(&small, '\0');
            char *text = obstack_finish(&small);
            expect(strlen(text) == 10 && text[0] == 'q', "ten-byte strings in 64-byte chunks");
        }
    }
    obstack_free(&small, NULL);
    printf("failures: %d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
