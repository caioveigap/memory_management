#include "../include/memory.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            abort(); \
        } \
    } while (0)

static void write_pattern(void *ptr, size_t size, u8 seed) {
    u8 *bytes = ptr;
    for (size_t i = 0; i < size; i++) {
        bytes[i] = (u8)(seed + i);
    }
}

static void check_pattern(void *ptr, size_t size, u8 seed) {
    u8 *bytes = ptr;
    for (size_t i = 0; i < size; i++) {
        CHECK(bytes[i] == (u8)(seed + i));
    }
}

static void test_small_allocations(void) {
    const size_t sizes[] = {1, 8, 16, 17, 31, 32, 33, 64, 100, 255, 512};
    enum { count = sizeof(sizes) / sizeof(sizes[0]) };
    void *ptrs[count];

    for (size_t i = 0; i < count; i++) {
        ptrs[i] = sys_alloc(sizes[i]);
        CHECK(ptrs[i] != NULL);
        CHECK(ptr_is_aligned(ptrs[i], DEFAULT_ALIGNMENT));
        write_pattern(ptrs[i], sizes[i], (u8)(10 + i));
    }

    for (size_t i = 0; i < count; i++) {
        check_pattern(ptrs[i], sizes[i], (u8)(10 + i));
        sys_free(ptrs[i]);
    }
}

static void test_pool_reuse(void) {
    enum { count = 128 };
    void *ptrs[count];
    void *freed[count / 2];
    void *reused[count / 2];

    for (size_t i = 0; i < count; i++) {
        ptrs[i] = sys_alloc(64);
        CHECK(ptrs[i] != NULL);
        write_pattern(ptrs[i], 64, (u8)i);
    }

    for (size_t i = 0; i < count; i += 2) {
        check_pattern(ptrs[i], 64, (u8)i);
        freed[i / 2] = ptrs[i];
        sys_free(ptrs[i]);
        ptrs[i] = NULL;
    }

    size_t reuse_hits = 0;
    for (size_t i = 0; i < count / 2; i++) {
        reused[i] = sys_alloc(64);
        CHECK(reused[i] != NULL);
        write_pattern(reused[i], 64, (u8)(200 + i));

        for (size_t j = 0; j < count / 2; j++) {
            if (reused[i] == freed[j]) {
                reuse_hits++;
                break;
            }
        }
    }

    CHECK(reuse_hits > 0);

    for (size_t i = 1; i < count; i += 2) {
        check_pattern(ptrs[i], 64, (u8)i);
        sys_free(ptrs[i]);
    }

    for (size_t i = 0; i < count / 2; i++) {
        check_pattern(reused[i], 64, (u8)(200 + i));
        sys_free(reused[i]);
    }
}

static void test_heap_allocations(void) {
    const size_t sizes[] = {600, 1024, 4096, 8192, 16384};
    enum { count = sizeof(sizes) / sizeof(sizes[0]) };
    void *ptrs[count];

    for (size_t i = 0; i < count; i++) {
        ptrs[i] = sys_alloc(sizes[i]);
        CHECK(ptrs[i] != NULL);
        CHECK(ptr_is_aligned(ptrs[i], DEFAULT_ALIGNMENT));
        write_pattern(ptrs[i], sizes[i], (u8)(30 + i));
    }

    sys_free(ptrs[1]);
    sys_free(ptrs[3]);

    check_pattern(ptrs[0], sizes[0], 30);
    check_pattern(ptrs[2], sizes[2], 32);
    check_pattern(ptrs[4], sizes[4], 34);

    sys_free(ptrs[4]);
    sys_free(ptrs[0]);
    sys_free(ptrs[2]);
}

static void test_heap_coalescing(void) {
    void *a = sys_alloc(4096);
    void *b = sys_alloc(4096);
    void *c = sys_alloc(4096);

    CHECK(a != NULL && b != NULL && c != NULL);
    write_pattern(a, 4096, 1);
    write_pattern(b, 4096, 2);
    write_pattern(c, 4096, 3);

    sys_free(b);
    sys_free(a);
    sys_free(c);

    void *merged = sys_alloc(12000);
    CHECK(merged != NULL);
    CHECK(merged == a);
    write_pattern(merged, 12000, 77);
    check_pattern(merged, 12000, 77);
    sys_free(merged);
}

static void test_stress(void) {
    enum { slot_count = 256, iterations = 8000 };
    const size_t sizes[] = {1, 15, 16, 17, 63, 64, 65, 127, 128, 129, 511, 512, 600, 1000, 2048, 8192};
    enum { size_count = sizeof(sizes) / sizeof(sizes[0]) };

    void *ptrs[slot_count] = {0};
    size_t ptr_sizes[slot_count] = {0};
    u8 seeds[slot_count] = {0};

    for (size_t i = 0; i < iterations; i++) {
        size_t idx = (i * 37) % slot_count;

        if (ptrs[idx] != NULL) {
            check_pattern(ptrs[idx], ptr_sizes[idx], seeds[idx]);
            sys_free(ptrs[idx]);
            ptrs[idx] = NULL;
            ptr_sizes[idx] = 0;
            continue;
        }

        size_t size = sizes[(i * 13) % size_count];
        ptrs[idx] = sys_alloc(size);
        CHECK(ptrs[idx] != NULL);
        CHECK(ptr_is_aligned(ptrs[idx], DEFAULT_ALIGNMENT));
        ptr_sizes[idx] = size;
        seeds[idx] = (u8)(i & 0xff);
        write_pattern(ptrs[idx], size, seeds[idx]);
    }

    for (size_t i = 0; i < slot_count; i++) {
        if (ptrs[i] != NULL) {
            check_pattern(ptrs[i], ptr_sizes[i], seeds[i]);
            sys_free(ptrs[i]);
        }
    }
}

static void test_arena(void) {
    Arena *arena = arena_create_custom(Megabytes(1), Killobytes(4), false);
    CHECK(arena != NULL);

    void *a = arena_alloc(arena, 7);
    void *b = arena_alloc(arena, 33);
    CHECK(a != NULL && b != NULL);
    CHECK(ptr_is_aligned(a, DEFAULT_ALIGNMENT));
    CHECK(ptr_is_aligned(b, DEFAULT_ALIGNMENT));

    write_pattern(a, 7, 90);
    write_pattern(b, 33, 100);
    check_pattern(a, 7, 90);
    check_pattern(b, 33, 100);

    Arena_Temp temp = arena_temp_begin(arena);
    void *temp_block = arena_alloc(arena, 256);
    CHECK(temp_block != NULL);
    write_pattern(temp_block, 256, 123);
    arena_temp_end(temp);

    void *temp_block_again = arena_alloc(arena, 256);
    CHECK(temp_block_again == temp_block);

    arena_clear(arena);
    void *after_clear = arena_alloc(arena, 64);
    CHECK(after_clear == arena->memory);

    arena_destroy(arena);
}

int main(void) {
    allocator_init(Megabytes(64));

    CHECK(sys_alloc(0) == NULL);
    sys_free(NULL);

    test_small_allocations();
    test_pool_reuse();
    test_heap_allocations();
    test_heap_coalescing();
    test_stress();
    test_arena();

    allocator_shutdown();

    printf("integration_allocator_test: ok\n");
    return 0;
}
