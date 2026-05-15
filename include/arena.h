#pragma once

#include "utilities.h"
#include "vm.h"

typedef struct Arena {
    VM_Region region;
    void *memory;
    size_t capacity;
    size_t alloc_pos;
    size_t commit_pos;
    size_t commit_granularity;
    bool fixed_size;
    bool owns_self;
    bool registered;
} Arena;

typedef struct Arena_Temp {
    Arena *arena;
    size_t pos;
} Arena_Temp;

#define ARENA_DEFAULT_RESERVE_SIZE Megabytes(64)
#define ARENA_DEFAULT_COMMIT_SIZE Killobytes(16)

bool arena_init(Arena *arena, size_t capacity, size_t initial_commit_size);
Arena* arena_create(void);
Arena* arena_create_custom(size_t capacity, size_t initial_commit_size, bool fixed_size);
void arena_release(Arena *arena);
void arena_destroy(Arena *arena);

void* arena_alloc(Arena *arena, size_t size);
void* arena_alloc_aligned(Arena *arena, size_t size, size_t alignment);
void* arena_alloc_zero(Arena *arena, size_t size);
void* arena_push_array_sized(Arena *arena, size_t item_size, size_t item_count);
bool arena_commit_to(Arena *arena, size_t required_pos);
void arena_clear(Arena *arena);

Arena_Temp arena_temp_begin(Arena *arena);
void arena_temp_end(Arena_Temp temp);

#define arena_push_array(arena, item_type, count) \
    arena_push_array_sized((arena), sizeof(item_type), (count))
