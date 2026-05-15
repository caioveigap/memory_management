#pragma once

#include "arena.h"
#include "utilities.h"

enum {
    ALLOCATOR_SMALL_LIMIT = 512
};

void allocator_init(size_t total_memory_size);
void allocator_shutdown(void);

void* sys_alloc(size_t size);
void sys_free(void *ptr);
