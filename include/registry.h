#pragma once

#include "utilities.h"

#define REGISTRY_MAX_RANGES 128

typedef enum Registry_Owner_Kind {
    REGISTRY_OWNER_NONE = 0,
    REGISTRY_OWNER_POOL,
    REGISTRY_OWNER_HEAP,
    REGISTRY_OWNER_ARENA,
    REGISTRY_OWNER_LARGE
} Registry_Owner_Kind;

typedef struct Registry_Entry {
    void *base;
    size_t size;
    Registry_Owner_Kind kind;
    void *owner;
} Registry_Entry;

typedef struct Registry {
    Registry_Entry entries[REGISTRY_MAX_RANGES];
    size_t count;
} Registry;

void registry_init(Registry *registry);
Registry *registry_global(void);
void registry_global_reset(void);

bool registry_register(Registry *registry, void *base, size_t size, Registry_Owner_Kind kind, void *owner);
bool registry_unregister(Registry *registry, void *base, void *owner);
Registry_Entry *registry_find(Registry *registry, void *ptr);
const char *registry_owner_kind_name(Registry_Owner_Kind kind);
