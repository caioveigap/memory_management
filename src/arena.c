#include "../include/backend_manager.h"
#include "../include/utilities.h"
#include "../include/arena.h"
#include <string.h>
#include <pthread.h>

//DECLARAÇÕES
bool arena_commit_memory(Arena *arena, u64 commit_size);
Arena* arena_create_custom(u64 capacity, u64 init_size, bool static_flag);


Arena* arena_create(void) {
    return arena_create_custom(ARENA_MAX_SIZE, ARENA_COMMIT_SIZE, false);
}

Arena* arena_create_custom(u64 capacity, u64 init_size,bool static_flag) {
    capacity = align_size(capacity, PAGE_SIZE);
    init_size = align_size(init_size, PAGE_SIZE);

    void *mem_ptr = backend_reserve_mmap(capacity, init_size, OWNER_ARENA);
    Arena *arena = (Arena*)mem_ptr;

    u8 *memory_start = (u8*)mem_ptr + sizeof(Arena);

    arena->memory = align_ptr(memory_start, DEFAULT_ALIGNMENT);
    arena->capacity = capacity - sizeof(Arena);
    arena->alloc_pos = 0;
    arena->commit_pos = init_size - sizeof(Arena);
    arena->static_size = static_flag;
    
    return arena;
}

void* arena_alloc(Arena *arena, u64 size) {
    size = align_size(size, DEFAULT_ALIGNMENT);

    if (arena->alloc_pos + size > arena->commit_pos) {
        if (arena->static_size) {
            assert(0 && "Static-Size Arena is out of memory");
        }

        u64 commit_size = align_size(size, ARENA_COMMIT_SIZE);

        if (!arena_commit_memory(arena, commit_size)) {
            return NULL;
        }
    }

    void *memory = (void*)((u8*)arena->memory + arena->alloc_pos);

    arena->alloc_pos += size;

    return memory;
}

void* arena_alloc_zero(Arena *arena, u64 size) {
    void *result = arena_alloc(arena, size);

    if (result == NULL) return NULL;
    
    memset(result, 0x0, size);
    return result;
}

void arena_clear(Arena *arena) {
    arena->alloc_pos = 0;
}

void arena_destroy(Arena *arena) {
    backend_free_maped_allocation(arena);
}

void* arena_push_array_sized(Arena *arena, u64 item_size, u64 item_count) {
    return arena_alloc(arena, (item_size * item_count));
}

bool arena_commit_memory(Arena *arena, u64 commit_size) {
    commit_size = align_size(commit_size, ARENA_COMMIT_SIZE);
    if (arena->commit_pos + commit_size > arena->capacity) {
        assert(0 && "Arena is out of memory");
        return false;
    }

    if (!backend_commit_mmap(arena, commit_size)) {
        assert(0 && "Backend could not commit requested memory");
        return false;
    }

    arena->commit_pos += commit_size;
    return true;
}

/* 
Cada thread possuirá uma arena.
*/

__thread Arena *tl_arena = NULL;

/* 

*/

void init_thread_arena(void) {
    if (tl_arena == NULL) tl_arena = arena_create_custom(THREAD_ARENA_CAPACITY, ARENA_COMMIT_SIZE, false);
}

Arena_Temp get_scratch() {
    init_thread_arena();

    Arena_Temp scratch;
    scratch.arena = tl_arena;
    scratch.pos = tl_arena->alloc_pos;
    
    return scratch;
}

void release_scratch(Arena_Temp scratch) {
    scratch.arena->alloc_pos = scratch.pos;
}

void register_arena(Arena *arena) {
    
}