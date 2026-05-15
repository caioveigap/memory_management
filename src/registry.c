#include "../include/registry.h"

#include <stdio.h>

static Registry g_registry;

void registry_init(Registry *registry) {
    if (registry == NULL) return;
    registry->count = 0;
}

Registry *registry_global(void) {
    return &g_registry;
}

void registry_global_reset(void) {
    registry_init(&g_registry);
}

static bool ranges_overlap(void *a_base, size_t a_size, void *b_base, size_t b_size) {
    uintptr_t a_start = (uintptr_t)a_base;
    uintptr_t b_start = (uintptr_t)b_base;
    uintptr_t a_end = a_start + a_size;
    uintptr_t b_end = b_start + b_size;

    if (a_end < a_start || b_end < b_start) return true;
    return a_start < b_end && b_start < a_end;
}

bool registry_register(Registry *registry, void *base, size_t size, Registry_Owner_Kind kind, void *owner) {
    if (registry == NULL || base == NULL || size == 0 || owner == NULL) return false;
    if (registry->count >= REGISTRY_MAX_RANGES) {
        fprintf(stderr, "registry_register: registry is full\n");
        return false;
    }

    for (size_t i = 0; i < registry->count; i++) {
        Registry_Entry *entry = &registry->entries[i];
        if (ranges_overlap(base, size, entry->base, entry->size)) {
            fprintf(stderr, "registry_register: overlapping range rejected\n");
            return false;
        }
    }

    registry->entries[registry->count++] = (Registry_Entry){
        .base = base,
        .size = size,
        .kind = kind,
        .owner = owner,
    };
    return true;
}

bool registry_unregister(Registry *registry, void *base, void *owner) {
    if (registry == NULL || base == NULL || owner == NULL) return false;

    for (size_t i = 0; i < registry->count; i++) {
        Registry_Entry *entry = &registry->entries[i];
        if (entry->base == base && entry->owner == owner) {
            registry->entries[i] = registry->entries[registry->count - 1];
            registry->count--;
            return true;
        }
    }

    return false;
}

Registry_Entry *registry_find(Registry *registry, void *ptr) {
    if (registry == NULL || ptr == NULL) return NULL;

    uintptr_t addr = (uintptr_t)ptr;
    for (size_t i = 0; i < registry->count; i++) {
        Registry_Entry *entry = &registry->entries[i];
        uintptr_t start = (uintptr_t)entry->base;
        uintptr_t end = start + entry->size;

        if (addr >= start && addr < end) {
            return entry;
        }
    }

    return NULL;
}

const char *registry_owner_kind_name(Registry_Owner_Kind kind) {
    switch (kind) {
        case REGISTRY_OWNER_POOL: return "pool";
        case REGISTRY_OWNER_HEAP: return "heap";
        case REGISTRY_OWNER_ARENA: return "arena";
        case REGISTRY_OWNER_LARGE: return "large";
        case REGISTRY_OWNER_NONE:
        default: return "none";
    }
}
