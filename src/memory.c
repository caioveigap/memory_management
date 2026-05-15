#include "../include/memory.h"

#include "../include/heap.h"
#include "../include/pool.h"
#include "../include/registry.h"
#include "../include/vm.h"

#include <stdio.h>

enum {
    POOL_CLASS_COUNT = 6
};

static const size_t g_pool_class_sizes[POOL_CLASS_COUNT] = {
    16, 32, 64, 128, 256, 512
};

static Pool g_pools[POOL_CLASS_COUNT];
static Heap g_heap;
static bool g_allocator_initialized = false;

static int pool_class_index(size_t size) {
    for (int i = 0; i < POOL_CLASS_COUNT; i++) {
        if (size <= g_pool_class_sizes[i]) return i;
    }
    return -1;
}

static void allocator_release_partial(void) {
    for (int i = 0; i < POOL_CLASS_COUNT; i++) {
        pool_release(&g_pools[i]);
    }

    heap_release(&g_heap);
    registry_global_reset();
    g_allocator_initialized = false;
}

void allocator_init(size_t total_memory_size) {
    if (g_allocator_initialized) return;

    registry_global_reset();

    size_t total = total_memory_size ? vm_align_to_page(total_memory_size) : Megabytes(128);
    size_t pool_reserve_each = vm_align_to_page(total / 32);
    if (pool_reserve_each < Megabytes(1)) {
        pool_reserve_each = Megabytes(1);
    }

    size_t pool_total = pool_reserve_each * POOL_CLASS_COUNT;
    size_t heap_reserve = (total > pool_total) ? (total - pool_total) : HEAP_DEFAULT_RESERVE_SIZE;
    if (heap_reserve < Megabytes(8)) {
        heap_reserve = Megabytes(8);
    }

    for (int i = 0; i < POOL_CLASS_COUNT; i++) {
        if (!pool_init(&g_pools[i], g_pool_class_sizes[i], pool_reserve_each)) {
            allocator_release_partial();
            return;
        }
    }

    if (!heap_init(&g_heap, heap_reserve)) {
        allocator_release_partial();
        return;
    }

    g_allocator_initialized = true;
}

void allocator_shutdown(void) {
    allocator_release_partial();
}

void* sys_alloc(size_t size) {
    if (size == 0) return NULL;

    if (!g_allocator_initialized) {
        allocator_init(0);
        if (!g_allocator_initialized) return NULL;
    }

    int pool_index = pool_class_index(size);
    if (pool_index >= 0) {
        return pool_alloc(&g_pools[pool_index]);
    }

    return heap_alloc(&g_heap, size);
}

void sys_free(void *ptr) {
    if (ptr == NULL) return;

    Registry_Entry *entry = registry_find(registry_global(), ptr);
    if (entry == NULL) {
        fprintf(stderr, "sys_free: pointer does not belong to this allocator\n");
        assert(false && "sys_free received an unknown pointer");
        return;
    }

    switch (entry->kind) {
        case REGISTRY_OWNER_POOL:
            pool_free_to((Pool*)entry->owner, ptr);
            break;

        case REGISTRY_OWNER_HEAP:
            heap_free_to((Heap*)entry->owner, ptr);
            break;

        case REGISTRY_OWNER_ARENA:
            fprintf(stderr, "sys_free: Arena allocations do not support individual free\n");
            assert(false && "Arena allocation passed to sys_free");
            break;

        case REGISTRY_OWNER_LARGE:
        case REGISTRY_OWNER_NONE:
        default:
            fprintf(stderr, "sys_free: unsupported registry owner kind: %s\n", registry_owner_kind_name(entry->kind));
            assert(false && "Unsupported sys_free owner");
            break;
    }
}
