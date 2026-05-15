#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

typedef float f32;
typedef double f64;

#define Killobytes(n) ((size_t)(n) * 1024ULL)
#define Megabytes(n) (Killobytes(n) * 1024ULL)
#define Gigabytes(n) (Megabytes(n) * 1024ULL)

#define DEFAULT_ALIGNMENT (2 * sizeof(void*))

#define MemoryZero(addr, size) memset((addr), 0x0, (size))
#define MemoryZeroStruct(addr, st) MemoryZero((addr), sizeof(st))

static inline bool is_power_of_two(size_t x) {
    return x != 0 && (x & (x - 1)) == 0;
}

static inline size_t align_size(size_t size, size_t alignment) {
    assert((alignment != 0) && ((alignment & (alignment - 1)) == 0) && "alignment must be power of 2");
    return (size + (alignment - 1)) & ~(alignment - 1);
}

static inline void *align_ptr(void *ptr, size_t alignment) {
    assert((alignment != 0) && ((alignment & (alignment - 1)) == 0) && "alignment must be power of 2");
    uintptr_t addr = (uintptr_t)ptr;
    uintptr_t aligned = (addr + (alignment - 1)) & ~((uintptr_t)alignment - 1);
    return (void*)aligned;
}

static inline bool ptr_is_aligned(void *ptr, size_t alignment) {
    assert((alignment != 0) && ((alignment & (alignment - 1)) == 0) && "alignment must be power of 2");
    return (((uintptr_t)ptr) & (alignment - 1)) == 0;
}

static inline u32 fast_log2(u32 n) {
    if (n == 0) return 0; 
    return (sizeof(unsigned int) * 8) - 1 - __builtin_clz(n);
}

static inline u32 round_up_pow2(u32 n) {
    if (n <= 1) return 1; 
    return 1 << (32 - __builtin_clz(n - 1));
}
