#pragma once

#include "utilities.h"

typedef struct VM_Region {
    void *base;
    size_t reserved_size;
    size_t committed_size;
} VM_Region;

size_t vm_page_size(void);
size_t vm_align_to_page(size_t size);

bool vm_reserve(VM_Region *region, size_t size);
bool vm_commit(VM_Region *region, size_t offset, size_t size);
bool vm_decommit(VM_Region *region, size_t offset, size_t size);
void vm_release(VM_Region *region);
