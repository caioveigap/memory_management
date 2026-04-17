#pragma once



#define MIN_ALLOCATION_SIZE 8
#define MAX_GENERIC_POOLS 7
#define MAX_CUSTOM_POOLS 32
#define MAX_HEAP_SIZE 1024 * 1024 * 64
#define MAX_POOL_BLOCK_SIZE 512
#define CHUNK_USAGE_TRESHOLD 0.75
#define TARGET_BLOCK_COUNT 512

#define MIN_CHUNK_SIZE Killobytes(16)
#define MAX_CHUNK_SIZE Killobytes(256)


typedef struct Pool {
    Pool_Chunk *head_chunk;
    Pool_Chunk *active_chunk;

    size_t capacity; // Número total de blocos
    size_t block_size;

    u16 alignment;
    u16 chunk_order;
} Pool;

typedef struct Pool_Allocator {
    size_t total_memory;
    struct Pool generic_pools[MAX_GENERIC_POOLS]; 
    struct Pool custom_pools[MAX_CUSTOM_POOLS];
} Pool_Allocator;


Pool *pool_create(size_t block_size);
void pool_destroy(Pool *pool);
void *pool_alloc(Pool *p);
void pool_free(void *ptr);
void *palloc(size_t size);