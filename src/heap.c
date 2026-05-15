#include "../include/heap.h"
#include "../include/registry.h"

#include <stdio.h>
#include <stdlib.h>

typedef struct Heap_Block_Header {
    size_t size;
    size_t prev_size;
} Heap_Block_Header;

struct Heap_Free_Block {
    Heap_Block_Header header;
    Heap_Free_Block *next;
    Heap_Free_Block *prev;
};

#define HEAP_FLAG_ALLOCATED ((size_t)0x1)
#define HEAP_SIZE_MASK (~((size_t)DEFAULT_ALIGNMENT - 1))

static size_t heap_min_block_size(void) {
    return align_size(sizeof(Heap_Free_Block), DEFAULT_ALIGNMENT);
}

static size_t heap_block_size(Heap_Free_Block *block) {
    return block->header.size & HEAP_SIZE_MASK;
}

static bool heap_block_is_allocated(Heap_Free_Block *block) {
    return (block->header.size & HEAP_FLAG_ALLOCATED) != 0;
}

static void heap_set_block_size(Heap_Free_Block *block, size_t size, bool allocated) {
    block->header.size = size | (allocated ? HEAP_FLAG_ALLOCATED : 0);
}

static Heap_Free_Block *heap_next_block(Heap *heap, Heap_Free_Block *block) {
    uintptr_t base = (uintptr_t)heap->arena.memory;
    uintptr_t addr = (uintptr_t)block;
    size_t offset = (size_t)(addr - base);
    size_t next_offset = offset + heap_block_size(block);

    if (next_offset >= heap->used_end) return NULL;
    return (Heap_Free_Block*)(base + next_offset);
}

static Heap_Free_Block *heap_prev_block(Heap_Free_Block *block) {
    if (block->header.prev_size == 0) return NULL;
    return (Heap_Free_Block*)((u8*)block - block->header.prev_size);
}

static void heap_remove_free_block(Heap *heap, Heap_Free_Block *block) {
    if (block->prev != NULL) {
        block->prev->next = block->next;
    } else {
        heap->free_list = block->next;
    }

    if (block->next != NULL) {
        block->next->prev = block->prev;
    }

    block->next = NULL;
    block->prev = NULL;
}

static void heap_insert_free_block(Heap *heap, Heap_Free_Block *block) {
    block->next = heap->free_list;
    block->prev = NULL;

    if (heap->free_list != NULL) {
        heap->free_list->prev = block;
    }

    heap->free_list = block;
}

static Heap_Free_Block *heap_find_free_block(Heap *heap, size_t request_size) {
    for (Heap_Free_Block *block = heap->free_list; block != NULL; block = block->next) {
        if (heap_block_size(block) >= request_size) {
            return block;
        }
    }
    return NULL;
}

static Heap_Free_Block *heap_last_block(Heap *heap) {
    if (heap->used_end == 0) return NULL;

    Heap_Free_Block *block = (Heap_Free_Block*)heap->arena.memory;
    Heap_Free_Block *last = block;

    while (block != NULL) {
        last = block;
        block = heap_next_block(heap, block);
    }

    return last;
}

static void heap_update_next_prev_size(Heap *heap, Heap_Free_Block *block) {
    Heap_Free_Block *next = heap_next_block(heap, block);
    if (next != NULL) {
        next->header.prev_size = heap_block_size(block);
    }
}

static bool heap_grow(Heap *heap, size_t required_size) {
    size_t grow_size = vm_align_to_page(required_size);
    if (grow_size < HEAP_GROW_SIZE) grow_size = HEAP_GROW_SIZE;

    if (heap->used_end >= heap->arena.capacity) return false;

    size_t available = heap->arena.capacity - heap->used_end;
    if (grow_size > available) grow_size = available;
    if (grow_size < required_size) return false;

    Heap_Free_Block *previous_last = heap_last_block(heap);
    size_t old_end = heap->used_end;

    if (!arena_commit_to(&heap->arena, old_end + grow_size)) {
        return false;
    }

    heap->used_end += grow_size;

    Heap_Free_Block *new_block = (Heap_Free_Block*)((u8*)heap->arena.memory + old_end);
    new_block->header.prev_size = previous_last ? heap_block_size(previous_last) : 0;
    heap_set_block_size(new_block, grow_size, false);
    new_block->next = NULL;
    new_block->prev = NULL;

    if (previous_last != NULL && !heap_block_is_allocated(previous_last)) {
        heap_remove_free_block(heap, previous_last);
        heap_set_block_size(previous_last, heap_block_size(previous_last) + grow_size, false);
        heap_update_next_prev_size(heap, previous_last);
        heap_insert_free_block(heap, previous_last);
    } else {
        heap_insert_free_block(heap, new_block);
    }

    return true;
}

bool heap_init(Heap *heap, size_t reserve_size) {
    if (heap == NULL) return false;

    MemoryZeroStruct(heap, Heap);
    if (reserve_size == 0) reserve_size = HEAP_DEFAULT_RESERVE_SIZE;

    if (!arena_init(&heap->arena, reserve_size, 0)) {
        return false;
    }

    heap->initialized = true;

    if (!registry_register(registry_global(), heap->arena.memory, heap->arena.capacity, REGISTRY_OWNER_HEAP, heap)) {
        arena_release(&heap->arena);
        MemoryZeroStruct(heap, Heap);
        return false;
    }

    heap->registered = true;

    if (!heap_grow(heap, HEAP_INITIAL_COMMIT_SIZE)) {
        heap_release(heap);
        return false;
    }

    return true;
}

Heap *heap_create(size_t reserve_size) {
    Heap *heap = calloc(1, sizeof(Heap));
    if (heap == NULL) return NULL;

    if (!heap_init(heap, reserve_size)) {
        free(heap);
        return NULL;
    }

    heap->owns_self = true;
    return heap;
}

void heap_release(Heap *heap) {
    if (heap == NULL || !heap->initialized) return;

    if (heap->registered) {
        registry_unregister(registry_global(), heap->arena.memory, heap);
        heap->registered = false;
    }

    arena_release(&heap->arena);
    MemoryZeroStruct(heap, Heap);
}

void heap_destroy(Heap *heap) {
    if (heap == NULL) return;

    bool owns_self = heap->owns_self;
    heap_release(heap);

    if (owns_self) {
        free(heap);
    }
}

void* heap_alloc(Heap *heap, size_t size) {
    if (heap == NULL || !heap->initialized || size == 0) return NULL;
    if (size > SIZE_MAX - sizeof(Heap_Block_Header)) return NULL;

    size_t request_size = align_size(size + sizeof(Heap_Block_Header), DEFAULT_ALIGNMENT);
    if (request_size < heap_min_block_size()) {
        request_size = heap_min_block_size();
    }

    Heap_Free_Block *block = heap_find_free_block(heap, request_size);
    while (block == NULL) {
        if (!heap_grow(heap, request_size)) {
            return NULL;
        }
        block = heap_find_free_block(heap, request_size);
    }

    heap_remove_free_block(heap, block);

    size_t block_size = heap_block_size(block);
    size_t remainder_size = block_size - request_size;

    if (remainder_size >= heap_min_block_size()) {
        heap_set_block_size(block, request_size, true);

        Heap_Free_Block *remainder = (Heap_Free_Block*)((u8*)block + request_size);
        remainder->header.prev_size = request_size;
        heap_set_block_size(remainder, remainder_size, false);
        remainder->next = NULL;
        remainder->prev = NULL;

        heap_update_next_prev_size(heap, remainder);
        heap_insert_free_block(heap, remainder);
    } else {
        heap_set_block_size(block, block_size, true);
        heap_update_next_prev_size(heap, block);
    }

    return (u8*)block + sizeof(Heap_Block_Header);
}

bool heap_owns(Heap *heap, void *ptr) {
    if (heap == NULL || ptr == NULL || !heap->initialized) return false;

    uintptr_t base = (uintptr_t)heap->arena.memory;
    uintptr_t end = base + heap->used_end;
    uintptr_t addr = (uintptr_t)ptr;

    if (addr < base + sizeof(Heap_Block_Header) || addr >= end) return false;

    uintptr_t header_addr = addr - sizeof(Heap_Block_Header);
    if ((header_addr - base) % DEFAULT_ALIGNMENT != 0) return false;

    Heap_Free_Block *block = (Heap_Free_Block*)header_addr;
    size_t block_size = heap_block_size(block);

    if (block_size < heap_min_block_size()) return false;
    if (header_addr + block_size > end) return false;

    return true;
}

void heap_free_to(Heap *heap, void *ptr) {
    if (ptr == NULL) return;

    if (!heap_owns(heap, ptr)) {
        fprintf(stderr, "heap_free: pointer does not belong to heap\n");
        assert(false && "heap_free received a pointer outside its heap");
        return;
    }

    Heap_Free_Block *block = (Heap_Free_Block*)((u8*)ptr - sizeof(Heap_Block_Header));
    if (!heap_block_is_allocated(block)) {
        fprintf(stderr, "heap_free: double free or corrupted block\n");
        assert(false && "heap_free received a free block");
        return;
    }

    size_t final_size = heap_block_size(block);

    Heap_Free_Block *next = heap_next_block(heap, block);
    if (next != NULL && !heap_block_is_allocated(next)) {
        heap_remove_free_block(heap, next);
        final_size += heap_block_size(next);
    }

    Heap_Free_Block *prev = heap_prev_block(block);
    if (prev != NULL && !heap_block_is_allocated(prev)) {
        heap_remove_free_block(heap, prev);
        final_size += heap_block_size(prev);
        block = prev;
    }

    heap_set_block_size(block, final_size, false);
    heap_update_next_prev_size(heap, block);
    heap_insert_free_block(heap, block);
}

void heap_free(void *ptr) {
    Registry_Entry *entry = registry_find(registry_global(), ptr);
    if (entry == NULL || entry->kind != REGISTRY_OWNER_HEAP) {
        fprintf(stderr, "heap_free: pointer is not registered as a heap allocation\n");
        assert(false && "heap_free requires a heap-owned pointer");
        return;
    }

    heap_free_to((Heap*)entry->owner, ptr);
}
