#include "../include/backend_manager.h"
#include "../include/utilities.h"


#define MIN_HEAP_BLOCK_SIZE 32
#define HEAP_CHUNK_SIZE (size_t)Killobytes(256)
#define HEAP_ALLOCATION_SIZE_LIMIT (size_t)Killobytes(128)
#define TOTAL_BINS 40
#define MAX_SMALL_BIN_SIZE 512
#define SMALL_BIN_COUNT 31
#define SMALL_BIN_STEP 16

#define BINMAP_LSHIFT(binmap, n) (binmap >> n)
#define BIN_AT(binmap, index) ((binmap >> index) & 0x1) 
#define SET_BIN(binmap, index) (binmap |= (0x1 << index))
#define CLEAR_BIN(binmap, index) (binmap &= ~(0x1 << index))
#define SIZE_MASK (~0x1F) // Zera os 5 últimos bits
#define GET_SIZE(header) (size_t)((header).size & SIZE_MASK)
#define GET_FLAGS(header) (size_t)((header).size & ~(SIZE_MASK))
#define SET_FLAGS(header, flags) (header.size |= flags)
#define CLEAR_FLAGS(header, flags) (header.size &= ~(flags))
#define SET_PREV_INUSE(header) ((header).size |= FLAG_PREV_INUSE)
#define CLEAR_PREV_INUSE(header) ((header).size &= ~(FLAG_PREV_INUSE))
#define HAS_PREV_INUSE(header) ((header).size & FLAG_PREV_INUSE)
#define SET_ALLOCATED(header)  ((header).size |= FLAG_IS_ALLOCATED)
#define CLEAR_ALLOCATED(header)((header).size &= ~FLAG_IS_ALLOC)

// FLAGS DE CONTROLE
#define FLAG_PREV_INUSE 0x01
#define FLAG_IS_MMAPED 0x02
#define FLAG_IS_ALLOCATED 0x04
/* 
==============================
    ESTRUTURAS PRINCIPAIS
==============================
*/
 

typedef struct Heap_Block_Header {
    size_t prev_size;    
    size_t size;
} Heap_Block_Header;

typedef struct Heap_Free_Block {
    Heap_Block_Header header;
    struct Heap_Free_Block *next;
    struct Heap_Free_Block *prev;
} Heap_Free_Block;

typedef struct Heap_Chunk {
    struct Heap_Chunk *next;
    struct Heap_Chunk *prev;
    size_t capacity;
} Heap_Chunk;

typedef struct Heap_Allocator {
    Heap_Chunk *chunks;
    Heap_Free_Block *bins[TOTAL_BINS];
    
    u64 bin_bitmap;
    size_t total_bytes_allocated;
} Heap_Allocator;


// DECLARAÇÕES

static Heap_Allocator *global_heap_alloc = NULL;

/* 
==============================
    FUNÇÕES PRINCIPAIS
==============================
*/

void heap_init() {
    void *root_mem = backend_alloc(PAGE_SIZE, OWNER_HEAP);

    if (root_mem == NULL) {
        fprintf(stderr, "Error: Could not initialize heap allocator");
    }

    Heap_Allocator *allocator = (Heap_Allocator*)root_mem;

    allocator->chunks = NULL;
    allocator->total_bytes_allocated = 0;

    for (size_t i = 0; i < TOTAL_BINS; i++) {
        allocator->bins[i] = NULL;
    }
}

void* heap_alloc(size_t size) {
    if (global_heap_alloc == NULL) {
        heap_init();
    }

    if (size > HEAP_ALLOCATION_SIZE_LIMIT) return NULL;

    Heap_Free_Block **bins = global_heap_alloc->bins;
    u64 binmap = global_heap_alloc->bin_bitmap;
    size_t request_size = align_size((size + sizeof(Heap_Block_Header)), DEFAULT_ALIGNMENT);
    if (request_size < MIN_HEAP_BLOCK_SIZE) request_size = MIN_HEAP_BLOCK_SIZE;

    int ideal_bin = get_bin_index(request_size);
    int target_bin = ideal_bin;
    Heap_Free_Block *victim = NULL;

    while (target_bin < TOTAL_BINS) {
        target_bin = find_next_populated_bin(target_bin);

        if (target_bin == -1) {
            break;
        }

        victim = bins[target_bin];

        if (target_bin >= SMALL_BIN_COUNT &&  target_bin == ideal_bin) {
            while (victim != NULL && (GET_SIZE(victim->header) < request_size)) {
                victim = victim->next;
            }

            if (victim != NULL) break;
            target_bin++;
            continue;
        }
        break;
    }

    if (victim == NULL) {
        // pedir mais memória
        return NULL;
    }

    remove_block_from_bin(target_bin, victim);

    size_t victim_size = GET_SIZE(victim->header);
    size_t remainder_size = victim_size - request_size;

    // Split do bloco de memória ([Requisição do User] -- [Resto])
    if (remainder_size >= MIN_HEAP_BLOCK_SIZE) {
        size_t flags = GET_FLAGS(victim->header);
        victim->header.size = request_size | flags; // Atualiza o tamanho da vítima (split do bloco)

        Heap_Free_Block *remainder = (Heap_Free_Block*)((char*)victim + request_size);
        remainder->header.size = remainder_size;
        SET_PREV_INUSE(remainder->header);
        insert_footer(remainder);
        insert_block_into_bin(remainder);
    } else {
        request_size = victim_size;

        Heap_Free_Block *next_adjacent = get_next_adjacent_block(victim);
        SET_PREV_INUSE(next_adjacent->header);
    }

    SET_ALLOCATED(victim->header);

    return (void*)((char*)victim + sizeof(Heap_Block_Header));
}

void heap_grow() {
    Heap_Chunk *new_chunk = (Heap_Chunk*)backend_alloc(HEAP_CHUNK_SIZE, OWNER_HEAP);

    if (new_chunk == NULL) {
        fprintf(stderr, "Error: Could not allocate new chunk");
        return;
    }

    new_chunk->capacity = HEAP_CHUNK_SIZE;
    void *data_start = (char*)new_chunk + sizeof(Heap_Chunk);

    insert_chunk(new_chunk);

    // Transformar espaço vazio de chunk em bloci livre de memória
    Heap_Free_Block *new_block = (Heap_Free_Block*)data_start;
    new_block->header.prev_size = 0;
    new_block->header.size = new_chunk->capacity - sizeof(Heap_Chunk);
    // SET_FLAGS(new_block->header, (PREV_INUSE));

    global_heap_alloc->total_bytes_allocated += HEAP_CHUNK_SIZE;
}







/* 
==============================
    FUNÇÕES AUXILIARES
==============================
*/

void insert_footer(Heap_Free_Block *block) {
    size_t real_size = GET_SIZE(block->header);
    
    // Subtração de bytes feita no char* ANTES do cast para size_t*
    size_t *footer = (size_t*)((char*)block + real_size - sizeof(size_t));
    
    *footer = real_size; // Guarda o tamanho real (limpo de flags)
}

Heap_Free_Block* get_bin_at(int index) {
    if (index < 0 || index >= TOTAL_BINS) return NULL;
    return global_heap_alloc->bins[index];
}

static inline Heap_Free_Block* get_next_adjacent_block(Heap_Free_Block *block) {
    return (Heap_Free_Block*)((char*)block + GET_SIZE(block->header));
}

static void remove_block_from_bin(int bin_index, Heap_Free_Block *block) {
    Heap_Free_Block **bins = global_heap_alloc->bins;
    u64 binmap = global_heap_alloc->bin_bitmap;
    if (block->prev) block->prev->next = block->next;
    else bins[bin_index] = block->next;

    if (block->next) block->next->prev = block->prev;

    if (bins[bin_index] == NULL) CLEAR_BIN(binmap, bin_index);
}

static void insert_block_into_bin(Heap_Free_Block *block) {
    Heap_Free_Block **bins = global_heap_alloc->bins;
    u64 binmap = global_heap_alloc->bin_bitmap;
    size_t size = GET_SIZE(block->header);
    int bin_index = get_bin_index(size); // Sua função matemática

    block->next = bins[bin_index];
    block->prev = NULL;

    if (bins[bin_index]) {
        bins[bin_index]->prev = block;
    }
    
    bins[bin_index] = block;
    SET_BIN(binmap, bin_index);
}

int get_bin_index(size_t size) {
    if (size <= MAX_SMALL_BIN_SIZE) {
        return (size / SMALL_BIN_STEP) - 2;
    }

    int index = SMALL_BIN_COUNT + fast_log2(size) - 9;

    if (index >= TOTAL_BINS) return TOTAL_BINS - 1;

    return index;
}


int find_next_populated_bin(int ideal_index) {
    u64 binmap_search = global_heap_alloc->bin_bitmap;

    int i = ideal_index;
    for (; i < TOTAL_BINS; i++) if (BIN_AT(binmap_search, i)) return i;
    return -1;
}

void insert_chunk(Heap_Chunk *new_chunk) {
    Heap_Chunk *chunk = global_heap_alloc->chunks;
    if (chunk == NULL) {
        new_chunk->prev = NULL;
        new_chunk->next = NULL;
        chunk = new_chunk;
        return;
    } else {
        new_chunk->next = chunk;
        new_chunk->prev = NULL;
        chunk->prev = new_chunk;
        chunk = new_chunk;
    }
}


int main() {
    heap_init();

    int *arr = heap_alloc((10 * sizeof(int)));

    arr[3] = 16;

    printf("arr[3]: %d", arr[3]);
}

/*
SMALL BINS

Bin 1: 32
Bin 2: 48
Bin 3: 64
Bin 4: 80
Bin 5: 96
Bin 6: 112
Bin 7: 128
Bin 8: 144
Bin 9: 160
Bin 10: 176
Bin 11: 192
Bin 12: 208
Bin 13: 224
Bin 14: 240
Bin 15: 256
Bin 16: 272
Bin 17: 288
Bin 18: 304
Bin 19: 320
Bin 20: 336
Bin 21: 352
Bin 22: 368
Bin 23: 384
Bin 24: 400
Bin 25: 416
Bin 26: 432
Bin 27: 448
Bin 28: 464
Bin 29: 480
Bin 30: 496
Bin 31: 512
----------------------
LARGE BINS

Bin 32: 1024
Bin 33: 2048 
Bin 34: 4096
Bin 35: 8192
Bin 36: 16384
Bin 37: 32768
Bin 38: 65536
Bin 39: 131072
Bin 40: 262144
*/