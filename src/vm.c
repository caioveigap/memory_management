#include "../include/vm.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

size_t vm_page_size(void) {
    static size_t cached_page_size = 0;

    if (cached_page_size == 0) {
        long page_size = sysconf(_SC_PAGESIZE);
        cached_page_size = (page_size > 0) ? (size_t)page_size : 4096;
    }

    return cached_page_size;
}

size_t vm_align_to_page(size_t size) {
    size_t page_size = vm_page_size();
    return align_size(size, page_size);
}

bool vm_reserve(VM_Region *region, size_t size) {
    if (region == NULL || size == 0) return false;

    size_t reserved_size = vm_align_to_page(size);
    void *base = mmap(NULL, reserved_size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (base == MAP_FAILED) {
        fprintf(stderr, "vm_reserve: mmap failed: %s\n", strerror(errno));
        return false;
    }

    region->base = base;
    region->reserved_size = reserved_size;
    region->committed_size = 0;
    return true;
}

bool vm_commit(VM_Region *region, size_t offset, size_t size) {
    if (region == NULL || region->base == NULL || size == 0) return false;

    size_t page_size = vm_page_size();
    size_t aligned_offset = offset & ~(page_size - 1);
    size_t end = vm_align_to_page(offset + size);

    if (end > region->reserved_size || end < aligned_offset) {
        fprintf(stderr, "vm_commit: request outside reserved region\n");
        return false;
    }

    size_t commit_size = end - aligned_offset;
    void *commit_base = (u8*)region->base + aligned_offset;

    if (mprotect(commit_base, commit_size, PROT_READ | PROT_WRITE) != 0) {
        fprintf(stderr, "vm_commit: mprotect failed: %s\n", strerror(errno));
        return false;
    }

    if (end > region->committed_size) {
        region->committed_size = end;
    }

    return true;
}

bool vm_decommit(VM_Region *region, size_t offset, size_t size) {
    if (region == NULL || region->base == NULL || size == 0) return false;

    size_t page_size = vm_page_size();
    size_t aligned_offset = offset & ~(page_size - 1);
    size_t end = vm_align_to_page(offset + size);

    if (end > region->reserved_size || end < aligned_offset) {
        fprintf(stderr, "vm_decommit: request outside reserved region\n");
        return false;
    }

    size_t decommit_size = end - aligned_offset;
    void *decommit_base = (u8*)region->base + aligned_offset;

    if (mprotect(decommit_base, decommit_size, PROT_NONE) != 0) {
        fprintf(stderr, "vm_decommit: mprotect failed: %s\n", strerror(errno));
        return false;
    }

    if (end == region->committed_size) {
        region->committed_size = aligned_offset;
    }

    return true;
}

void vm_release(VM_Region *region) {
    if (region == NULL || region->base == NULL) return;

    munmap(region->base, region->reserved_size);
    *region = (VM_Region){0};
}
