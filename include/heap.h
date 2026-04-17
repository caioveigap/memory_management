#pragma once
#include "../include/utilities.h"

#define TOTAL_BINS 39

typedef struct Heap_Chunk Heap_Chunk;
typedef struct Heap_Free_Block Heap_Free_Block;
typedef struct Heap_Allocator Heap_Allocator;


struct Heap_Allocator {
    Heap_Chunk *chunks;
    Heap_Free_Block *bins[TOTAL_BINS];
    u64 bin_bitmap;
    size_t total_bytes_allocated;

    void* (*heap_alloc) (Heap_Allocator*, u64 size);
    void (*heap_free) (Heap_Allocator*, void *ptr);
};

void heap_allocator_init();
void* heap_alloc(size_t size);
void heap_free(void *ptr);