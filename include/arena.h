#pragma once

#include "utilities.h"


typedef struct Arena {
    void *memory;
    u64 capacity;
    u64 alloc_pos;
    u64 commit_pos;
    bool static_size;
    
    struct Arena *next;
} Arena;

#define ARENA_MAX_SIZE Gigabytes(1)
#define ARENA_COMMIT_SIZE Killobytes(8)

Arena* arena_create(void);
Arena* arena_create_sized(u64 capacity); 
void* arena_alloc(Arena *arena, u64 size);
void* arena_alloc_zero(Arena *arena, u64 size);
void arena_clear(Arena *arena);
void* arena_push_array_sized(Arena *arena, u64 item_size, u64 item_count);

#define arena_push_array(arena, item_type, count) \
    arena_push_array_sized(arena, sizeof(item_type), count)

typedef struct Arena_Temp {
    Arena *arena;
    u64 pos;
} Arena_Temp;

#define THREAD_ARENA_CAPACITY Megabytes(16)

Arena_Temp get_scratch();
void release_scratch(Arena_Temp scratch);

typedef struct Arena_Allocator {
    Arena *arena_list;
    u32 total_arenas;
} Arena_Allocator;