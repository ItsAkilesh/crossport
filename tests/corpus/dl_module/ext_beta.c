/*
 * File: tests/corpus/dl_module/ext_beta.c
 * Purpose: Extension module "ext_beta", named like a Ruby C extension (no lib prefix); registers itself with the host from Init_ext_beta
 * Author: Akilesh
 * Date: 2026-12-01
 */

#include <stdio.h>

void host_register(const char *name, int version);

static int g_calls;

__attribute__((constructor)) static void announce(void)
{
    puts("ext_beta: loaded");
}

void Init_ext_beta(void)
{
    host_register("beta", 2);
}

int ext_beta_call(int value)
{
    g_calls++;
    return value * 100 + g_calls;
}
