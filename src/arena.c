#include "../include/arena.h"
#include "../include/registry.h"

#include <stdlib.h>
#include <string.h>

bool arena_init(Arena *arena, size_t capacity, size_t initial_commit_size) {
    if (arena == NULL || capacity == 0) return false;

    MemoryZeroStruct(arena, Arena);

    capacity = vm_align_to_page(capacity);
    initial_commit_size = vm_align_to_page(initial_commit_size);
    if (initial_commit_size > capacity) initial_commit_size = capacity;

    if (!vm_reserve(&arena->region, capacity)) {
        return false;
    }

    arena->memory = arena->region.base;
    arena->capacity = arena->region.reserved_size;
    arena->commit_granularity = ARENA_DEFAULT_COMMIT_SIZE;

    if (initial_commit_size > 0 && !arena_commit_to(arena, initial_commit_size)) {
        vm_release(&arena->region);
        MemoryZeroStruct(arena, Arena);
        return false;
    }

    return true;
}

Arena* arena_create(void) {
    return arena_create_custom(ARENA_DEFAULT_RESERVE_SIZE, ARENA_DEFAULT_COMMIT_SIZE, false);
}

Arena* arena_create_custom(size_t capacity, size_t initial_commit_size, bool fixed_size) {
    Arena *arena = calloc(1, sizeof(Arena));
    if (arena == NULL) return NULL;

    if (!arena_init(arena, capacity, initial_commit_size)) {
        free(arena);
        return NULL;
    }

    arena->fixed_size = fixed_size;
    arena->owns_self = true;

    if (!registry_register(registry_global(), arena->memory, arena->capacity, REGISTRY_OWNER_ARENA, arena)) {
        arena_release(arena);
        free(arena);
        return NULL;
    }

    arena->registered = true;
    return arena;
}

void arena_release(Arena *arena) {
    if (arena == NULL) return;

    if (arena->registered) {
        registry_unregister(registry_global(), arena->memory, arena);
        arena->registered = false;
    }

    vm_release(&arena->region);
    MemoryZeroStruct(arena, Arena);
}

void arena_destroy(Arena *arena) {
    if (arena == NULL) return;

    bool owns_self = arena->owns_self;
    arena_release(arena);

    if (owns_self) {
        free(arena);
    }
}

bool arena_commit_to(Arena *arena, size_t required_pos) {
    if (arena == NULL || arena->memory == NULL) return false;
    if (required_pos <= arena->commit_pos) return true;
    if (required_pos > arena->capacity) return false;
    if (arena->fixed_size) return false;

    size_t target = vm_align_to_page(required_pos);
    size_t granularity = vm_align_to_page(arena->commit_granularity);
    if (target < arena->commit_pos + granularity) {
        target = arena->commit_pos + granularity;
    }
    if (target > arena->capacity) target = arena->capacity;

    size_t commit_size = target - arena->commit_pos;
    if (!vm_commit(&arena->region, arena->commit_pos, commit_size)) {
        return false;
    }

    arena->commit_pos = target;
    return true;
}

void* arena_alloc_aligned(Arena *arena, size_t size, size_t alignment) {
    if (arena == NULL || size == 0) return NULL;
    if (!is_power_of_two(alignment)) return NULL;

    uintptr_t base = (uintptr_t)arena->memory;
    uintptr_t current = base + arena->alloc_pos;
    uintptr_t aligned = (current + (alignment - 1)) & ~((uintptr_t)alignment - 1);
    size_t aligned_pos = (size_t)(aligned - base);

    if (aligned_pos > arena->capacity || size > arena->capacity - aligned_pos) {
        return NULL;
    }

    size_t next_pos = aligned_pos + size;
    if (!arena_commit_to(arena, next_pos)) {
        return NULL;
    }

    arena->alloc_pos = next_pos;
    return (void*)aligned;
}

void* arena_alloc(Arena *arena, size_t size) {
    size = align_size(size, DEFAULT_ALIGNMENT);
    return arena_alloc_aligned(arena, size, DEFAULT_ALIGNMENT);
}

void* arena_alloc_zero(Arena *arena, size_t size) {
    void *result = arena_alloc(arena, size);
    if (result != NULL) {
        memset(result, 0, size);
    }
    return result;
}

void* arena_push_array_sized(Arena *arena, size_t item_size, size_t item_count) {
    if (item_count != 0 && item_size > SIZE_MAX / item_count) return NULL;
    return arena_alloc(arena, item_size * item_count);
}

void arena_clear(Arena *arena) {
    if (arena == NULL) return;
    arena->alloc_pos = 0;
}

Arena_Temp arena_temp_begin(Arena *arena) {
    Arena_Temp temp = {0};
    temp.arena = arena;
    temp.pos = arena ? arena->alloc_pos : 0;
    return temp;
}

void arena_temp_end(Arena_Temp temp) {
    if (temp.arena == NULL) return;
    assert(temp.pos <= temp.arena->alloc_pos && "Arena_Temp released out of order");
    temp.arena->alloc_pos = temp.pos;
}
