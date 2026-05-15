#include "../include/pool.h"
#include "../include/registry.h"

#include <stdio.h>
#include <stdlib.h>

struct Pool_Block {
    Pool_Block *next;
};

static bool pool_grow(Pool *pool) {
    size_t blocks_to_add = POOL_GROW_BLOCK_TARGET;
    size_t page_size = vm_page_size();

    if (pool->block_size * blocks_to_add < page_size) {
        blocks_to_add = page_size / pool->block_size;
        if (blocks_to_add == 0) blocks_to_add = 1;
    }

    size_t bytes = blocks_to_add * pool->block_size;
    void *memory = arena_alloc_aligned(&pool->arena, bytes, pool->alignment);
    if (memory == NULL) {
        return false;
    }

    u8 *cursor = memory;
    for (size_t i = 0; i < blocks_to_add; i++) {
        Pool_Block *block = (Pool_Block*)cursor;
        block->next = pool->free_list;
        pool->free_list = block;
        cursor += pool->block_size;
    }

    pool->total_blocks += blocks_to_add;
    return true;
}

bool pool_init(Pool *pool, size_t block_size, size_t reserve_size) {
    if (pool == NULL || block_size == 0) return false;

    MemoryZeroStruct(pool, Pool);

    size_t alignment = DEFAULT_ALIGNMENT;
    if (block_size < sizeof(void*)) block_size = sizeof(void*);
    block_size = align_size(block_size, alignment);

    if (reserve_size == 0) reserve_size = POOL_DEFAULT_RESERVE_SIZE;

    if (!arena_init(&pool->arena, reserve_size, POOL_DEFAULT_INITIAL_COMMIT_SIZE)) {
        return false;
    }

    pool->block_size = block_size;
    pool->alignment = alignment;
    pool->initialized = true;

    if (!registry_register(registry_global(), pool->arena.memory, pool->arena.capacity, REGISTRY_OWNER_POOL, pool)) {
        arena_release(&pool->arena);
        MemoryZeroStruct(pool, Pool);
        return false;
    }

    pool->registered = true;

    if (!pool_grow(pool)) {
        pool_release(pool);
        return false;
    }

    return true;
}

Pool *pool_create(size_t block_size) {
    Pool *pool = calloc(1, sizeof(Pool));
    if (pool == NULL) return NULL;

    if (!pool_init(pool, block_size, POOL_DEFAULT_RESERVE_SIZE)) {
        free(pool);
        return NULL;
    }

    pool->owns_self = true;
    return pool;
}

void pool_release(Pool *pool) {
    if (pool == NULL || !pool->initialized) return;

    if (pool->registered) {
        registry_unregister(registry_global(), pool->arena.memory, pool);
        pool->registered = false;
    }

    arena_release(&pool->arena);
    MemoryZeroStruct(pool, Pool);
}

void pool_destroy(Pool *pool) {
    if (pool == NULL) return;

    bool owns_self = pool->owns_self;
    pool_release(pool);

    if (owns_self) {
        free(pool);
    }
}

void *pool_alloc(Pool *pool) {
    if (pool == NULL || !pool->initialized) return NULL;

    if (pool->free_list == NULL && !pool_grow(pool)) {
        return NULL;
    }

    Pool_Block *block = pool->free_list;
    pool->free_list = block->next;
    pool->used_blocks++;
    return block;
}

bool pool_owns(Pool *pool, void *ptr) {
    if (pool == NULL || ptr == NULL || !pool->initialized) return false;

    uintptr_t start = (uintptr_t)pool->arena.memory;
    uintptr_t end = start + pool->arena.alloc_pos;
    uintptr_t addr = (uintptr_t)ptr;

    if (addr < start || addr >= end) return false;
    return ((addr - start) % pool->block_size) == 0;
}

void pool_free_to(Pool *pool, void *ptr) {
    if (ptr == NULL) return;

    if (!pool_owns(pool, ptr)) {
        fprintf(stderr, "pool_free: pointer does not belong to pool\n");
        assert(false && "pool_free received a pointer outside its pool");
        return;
    }

    Pool_Block *block = (Pool_Block*)ptr;
    block->next = pool->free_list;
    pool->free_list = block;
    if (pool->used_blocks > 0) {
        pool->used_blocks--;
    }
}

void pool_free(void *ptr) {
    Registry_Entry *entry = registry_find(registry_global(), ptr);
    if (entry == NULL || entry->kind != REGISTRY_OWNER_POOL) {
        fprintf(stderr, "pool_free: pointer is not registered as a pool allocation\n");
        assert(false && "pool_free requires a pool-owned pointer");
        return;
    }

    pool_free_to((Pool*)entry->owner, ptr);
}
