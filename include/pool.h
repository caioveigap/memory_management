#pragma once

#include "arena.h"

typedef struct Pool_Block Pool_Block;

#define POOL_DEFAULT_RESERVE_SIZE Megabytes(4)
#define POOL_DEFAULT_INITIAL_COMMIT_SIZE Killobytes(16)
#define POOL_GROW_BLOCK_TARGET 256

typedef struct Pool {
    Arena arena;
    Pool_Block *free_list;
    size_t block_size;
    size_t alignment;
    size_t total_blocks;
    size_t used_blocks;
    bool initialized;
    bool owns_self;
    bool registered;
} Pool;

bool pool_init(Pool *pool, size_t block_size, size_t reserve_size);
Pool *pool_create(size_t block_size);
void pool_release(Pool *pool);
void pool_destroy(Pool *pool);
void *pool_alloc(Pool *pool);
void pool_free(void *ptr);
void pool_free_to(Pool *pool, void *ptr);
bool pool_owns(Pool *pool, void *ptr);
