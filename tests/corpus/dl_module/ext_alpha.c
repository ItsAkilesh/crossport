/*
 * File: tests/corpus/dl_module/ext_alpha.c
 * Purpose: Extension module "ext_alpha", named like a Ruby C extension (no lib prefix); registers itself with the host from Init_ext_alpha
 * Author: Akilesh
 * Date: 2026-12-01
 */

#include <stdio.h>

void host_register(const char *name, int version);

static int g_calls;

__attribute__((constructor)) static void announce(void)
{
    puts("ext_alpha: loaded");
}

void Init_ext_alpha(void)
{
    host_register("alpha", 1);
}

int ext_alpha_call(int value)
{
    g_calls++;
    return value * 10 + g_calls;
}
