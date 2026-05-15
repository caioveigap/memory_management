#pragma once

#include "arena.h"

typedef struct Heap_Free_Block Heap_Free_Block;

typedef struct Heap {
    Arena arena;
    Heap_Free_Block *free_list;
    size_t used_end;
    bool initialized;
    bool owns_self;
    bool registered;
} Heap;

#define HEAP_DEFAULT_RESERVE_SIZE Megabytes(64)
#define HEAP_INITIAL_COMMIT_SIZE Killobytes(64)
#define HEAP_GROW_SIZE Killobytes(64)

bool heap_init(Heap *heap, size_t reserve_size);
Heap *heap_create(size_t reserve_size);
void heap_release(Heap *heap);
void heap_destroy(Heap *heap);

void* heap_alloc(Heap *heap, size_t size);
void heap_free_to(Heap *heap, void *ptr);
void heap_free(void *ptr);
bool heap_owns(Heap *heap, void *ptr);
