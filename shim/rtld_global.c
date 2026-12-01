/*
 * File: shim/rtld_global.c
 * Purpose: The glibc dynamic loader's read-only global (_rtld_global_ro), with the fields translated libraries read
 * Author: Akilesh
 * Date: 2026-12-01
 *
 * glibc's libmvec (the vector math library that Graphviz and other programs link) picks its AVX2 or AVX-512
 * implementations from ifunc resolvers that read the CPU feature words of _rtld_global_ro, a GLIBC_PRIVATE data
 * object of ld.so. The layout is that of glibc 2.39 (Ubuntu 24.04, x86-64): the object is 952 bytes, and
 * struct cpu_features (`_dl_x86_cpu_features`) starts at offset 0x70. The offsets below were derived from the
 * disassembly of libmvec.so.1 and of ld.so's _dl_x86_get_cpu_features, and checked against a dump of the live
 * object on a native machine next to the CPUID output.
 *
 * Filled: _dl_pagesize (0x18), and in cpu_features the basic block (kind, max_cpuid, family, model, stepping),
 * the CPUID words of leaves 1 and 7 and the "active" (usable) words of those two leaves. Active bits are the CPUID
 * bits that also pass the operating system check (XGETBV), as glibc computes them.
 * Left zero: everything else, among them the preferred-feature flags (byte 0x1c5 is tested by libmvec for a
 * "prefer no AVX-512" style flag; zero means no such preference), the cache sizes, the xsave sizes and
 * _dl_minsigstacksize, none of which any staged library reads.
 */

#include "libc_abi.h"
#include "startinfo.h"

#include <string.h>

enum {
    RTLD_GLOBAL_RO_WORDS = 119,
    RTLD_PAGESIZE_OFFSET = 0x18,
    CPU_FEATURES_OFFSET = 0x70,
    CPU_BASIC_KIND_OFFSET = 0x0,
    CPU_BASIC_MAX_CPUID_OFFSET = 0x4,
    CPU_BASIC_FAMILY_OFFSET = 0x8,
    CPU_BASIC_MODEL_OFFSET = 0xc,
    CPU_BASIC_STEPPING_OFFSET = 0x10,
    CPU_FEATURE_LEAF1_OFFSET = 0x14,
    CPU_FEATURE_LEAF7_OFFSET = 0x34,
    CPU_FEATURE_ACTIVE_DELTA = 0x10,
    CPU_KIND_INTEL = 1,
    CPU_KIND_AMD = 2,
    CPU_KIND_OTHER = 4,
    PAGE_SIZE_BYTES = 4096,
    CPUID_FAMILY_SHIFT = 8,
    CPUID_FAMILY_MASK = 0xf,
    CPUID_EXT_FAMILY_SHIFT = 20,
    CPUID_EXT_FAMILY_MASK = 0xff,
    CPUID_BASE_FAMILY = 0xf,
    CPUID_MODEL_SHIFT = 4,
    CPUID_MODEL_MASK = 0xf,
    CPUID_EXT_MODEL_SHIFT = 16,
    CPUID_EXT_MODEL_MASK = 0xf,
    CPUID_STEPPING_MASK = 0xf,
    XCR0_SSE_YMM_MASK = 0x6,
    XCR0_AVX512_MASK = 0xe6,
    LEAF1_ECX_OSXSAVE = 1u << 27,
    LEAF1_ECX_AVX = 1u << 28,
    LEAF1_ECX_FMA = 1u << 12,
    LEAF7_EBX_AVX2 = 1u << 5,
    LEAF7_EBX_AVX512_MASK = (1u << 16) | (1u << 17) | (1u << 21) | (1u << 26) | (1u << 27) | (1u << 28) | (1u << 30) | (1u << 31),
    LEAF7_ECX_AVX512_MASK = (1u << 1) | (1u << 6) | (1u << 11) | (1u << 12) | (1u << 14),
    LEAF7_EDX_AVX512_MASK = (1u << 2) | (1u << 3) | (1u << 8) | (1u << 23),
    MAX_BASIC_LEAF_FOR_7 = 7,
    VENDOR_AMD_EBX = 0x68747541,
    VENDOR_AMD_EDX = 0x69746e65,
    VENDOR_AMD_ECX = 0x444d4163,
    VENDOR_INTEL_EBX = 0x756e6547,
    VENDOR_INTEL_EDX = 0x49656e69,
    VENDOR_INTEL_ECX = 0x6c65746e,
};

/* The object itself (119 words of 8 bytes = 952 bytes): 8-byte aligned like the original, and named so the .def generator exports _rtld_global_ro. */
LIBC_DATA(uint64_t, _rtld_global_ro[RTLD_GLOBAL_RO_WORDS]);

typedef struct {
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
} CpuidWords;

static CpuidWords cpuid_leaf(uint32_t leaf, uint32_t subleaf)
{
    CpuidWords words;
    __asm__ volatile("cpuid" : "=a"(words.eax), "=b"(words.ebx), "=c"(words.ecx), "=d"(words.edx) : "0"(leaf), "2"(subleaf));
    return words;
}

static uint64_t read_xcr0(void)
{
    uint32_t low;
    uint32_t high;
    __asm__ volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
    return ((uint64_t)high << 32) | low;
}

static void store32(uint8_t *base, size_t offset, uint32_t value)
{
    memcpy(base + offset, &value, sizeof(value));
}

static uint32_t cpu_kind(const CpuidWords *vendor)
{
    if (vendor->ebx == VENDOR_AMD_EBX && vendor->edx == VENDOR_AMD_EDX && vendor->ecx == VENDOR_AMD_ECX) {
        return CPU_KIND_AMD;
    }
    if (vendor->ebx == VENDOR_INTEL_EBX && vendor->edx == VENDOR_INTEL_EDX && vendor->ecx == VENDOR_INTEL_ECX) {
        return CPU_KIND_INTEL;
    }
    return CPU_KIND_OTHER;
}

static void store_basic(uint8_t *features, const CpuidWords *vendor, const CpuidWords *leaf1)
{
    uint32_t family = (leaf1->eax >> CPUID_FAMILY_SHIFT) & CPUID_FAMILY_MASK;
    uint32_t model = (leaf1->eax >> CPUID_MODEL_SHIFT) & CPUID_MODEL_MASK;
    if (family == CPUID_BASE_FAMILY) {
        family += (leaf1->eax >> CPUID_EXT_FAMILY_SHIFT) & CPUID_EXT_FAMILY_MASK;
    }
    model += ((leaf1->eax >> CPUID_EXT_MODEL_SHIFT) & CPUID_EXT_MODEL_MASK) << CPUID_MODEL_SHIFT;
    store32(features, CPU_BASIC_KIND_OFFSET, cpu_kind(vendor));
    store32(features, CPU_BASIC_MAX_CPUID_OFFSET, vendor->eax);
    store32(features, CPU_BASIC_FAMILY_OFFSET, family);
    store32(features, CPU_BASIC_MODEL_OFFSET, model);
    store32(features, CPU_BASIC_STEPPING_OFFSET, leaf1->eax & CPUID_STEPPING_MASK);
}

static void store_feature_words(uint8_t *features, size_t offset, const CpuidWords *cpuid, const CpuidWords *active)
{
    store32(features, offset, cpuid->eax);
    store32(features, offset + 4, cpuid->ebx);
    store32(features, offset + 8, cpuid->ecx);
    store32(features, offset + 12, cpuid->edx);
    store32(features, offset + CPU_FEATURE_ACTIVE_DELTA, active->eax);
    store32(features, offset + CPU_FEATURE_ACTIVE_DELTA + 4, active->ebx);
    store32(features, offset + CPU_FEATURE_ACTIVE_DELTA + 8, active->ecx);
    store32(features, offset + CPU_FEATURE_ACTIVE_DELTA + 12, active->edx);
}

/* Leaf 1: the AVX family needs OSXSAVE and the operating system saving YMM state. */
static CpuidWords active_leaf1(CpuidWords leaf1, uint64_t xcr0)
{
    CpuidWords active = leaf1;
    int has_ymm = (leaf1.ecx & LEAF1_ECX_OSXSAVE) != 0 && (xcr0 & XCR0_SSE_YMM_MASK) == XCR0_SSE_YMM_MASK;
    if (!has_ymm) {
        active.ecx &= ~(LEAF1_ECX_AVX | LEAF1_ECX_FMA);
    }
    return active;
}

/* Leaf 7: AVX2 needs YMM state, the AVX-512 family needs opmask and ZMM state as well. */
static CpuidWords active_leaf7(CpuidWords leaf7, uint64_t xcr0, int has_ymm)
{
    CpuidWords active = leaf7;
    int has_zmm = has_ymm && (xcr0 & XCR0_AVX512_MASK) == XCR0_AVX512_MASK;
    if (!has_ymm) {
        active.ebx &= ~LEAF7_EBX_AVX2;
    }
    if (!has_zmm) {
        active.ebx &= ~LEAF7_EBX_AVX512_MASK;
        active.ecx &= ~LEAF7_ECX_AVX512_MASK;
        active.edx &= ~LEAF7_EDX_AVX512_MASK;
    }
    return active;
}

void shim_rtld_global_init(void)
{
    uint8_t *object = (uint8_t *)shim_data_home(&crossport_data__rtld_global_ro);
    uint8_t *features = object + CPU_FEATURES_OFFSET;
    CpuidWords vendor = cpuid_leaf(0, 0);
    CpuidWords leaf1 = cpuid_leaf(1, 0);
    CpuidWords leaf7 = {0};
    uint64_t xcr0 = 0;
    if (vendor.eax >= MAX_BASIC_LEAF_FOR_7) {
        leaf7 = cpuid_leaf(MAX_BASIC_LEAF_FOR_7, 0);
    }
    if ((leaf1.ecx & LEAF1_ECX_OSXSAVE) != 0) {
        xcr0 = read_xcr0();
    }
    CpuidWords active1 = active_leaf1(leaf1, xcr0);
    int has_ymm = (active1.ecx & LEAF1_ECX_AVX) != 0;
    uint64_t page_size = PAGE_SIZE_BYTES;
    memcpy(object + RTLD_PAGESIZE_OFFSET, &page_size, sizeof(page_size));
    store_basic(features, &vendor, &leaf1);
    store_feature_words(features, CPU_FEATURE_LEAF1_OFFSET, &leaf1, &active1);
    CpuidWords active7 = active_leaf7(leaf7, xcr0, has_ymm);
    store_feature_words(features, CPU_FEATURE_LEAF7_OFFSET, &leaf7, &active7);
}
