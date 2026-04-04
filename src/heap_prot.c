#include <stdio.h>
#include "../include/backend_manager.h"
#include "../include/utilities.h"

/* ======================================================
    CONSTANTES E MACROS
======================================================
*/
#define MIN_HEAP_BLOCK_SIZE 32
#define HEAP_CHUNK_SIZE (size_t)Killobytes(256)
#define HEAP_ALLOCATION_SIZE_LIMIT (size_t)Killobytes(128)
#define TOTAL_BINS 40
#define MAX_SMALL_BIN_SIZE 512
#define SMALL_BIN_COUNT 31
#define SMALL_BIN_STEP 16

#define BINMAP_LSHIFT(binmap, n) ((binmap) >> (n))
#define BIN_AT(binmap, index) (((binmap) >> (index)) & 0x1) 
#define SET_BIN(binmap, index) ((binmap) |= (1ULL << (index)))
#define CLEAR_BIN(binmap, index) ((binmap) &= ~(1ULL << (index)))

#define SIZE_MASK (~0x1FULL) // Zera os 5 últimos bits
#define GET_SIZE(header) (size_t)((header).size & SIZE_MASK)
#define GET_FLAGS(header) (size_t)((header).size & ~(SIZE_MASK))
#define SET_FLAGS(header, flags) ((header).size |= (flags))
#define CLEAR_FLAGS(header, flags) ((header).size &= ~(flags))

// FLAGS DE CONTROLE
#define FLAG_PREV_INUSE 0x01
#define FLAG_IS_MMAPED 0x02
#define FLAG_IS_ALLOCATED 0x04

#define SET_PREV_INUSE(header) ((header).size |= FLAG_PREV_INUSE)
#define CLEAR_PREV_INUSE(header) ((header).size &= ~(FLAG_PREV_INUSE))
#define HAS_PREV_INUSE(header) ((header).size & FLAG_PREV_INUSE)
#define SET_ALLOCATED(header)  ((header).size |= FLAG_IS_ALLOCATED)
#define CLEAR_ALLOCATED(header)((header).size &= ~(FLAG_IS_ALLOCATED))

/* ======================================================
    ESTRUTURAS PRINCIPAIS
======================================================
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

// ESTADO GLOBAL
static Heap_Allocator *global_heap_alloc = NULL;


/* ======================================================
    PROTÓTIPOS (Declarações antecipadas p/ o Compilador)
======================================================
*/
static int get_bin_index(size_t size);
static int find_next_populated_bin(int ideal_index);
static void insert_footer(Heap_Free_Block *block);
static void remove_block_from_bin(int bin_index, Heap_Free_Block *block);
static void insert_block_into_bin(Heap_Free_Block *block);
static inline Heap_Free_Block* get_next_adjacent_block(Heap_Free_Block *block);
static void insert_chunk(Heap_Chunk *new_chunk);
void heap_init();
int heap_grow();


/* ======================================================
    FUNÇÕES PRINCIPAIS (API)
======================================================
*/

void heap_init() {
    void *root_mem = backend_alloc(PAGE_SIZE, OWNER_HEAP);

    if (root_mem == NULL) {
        fprintf(stderr, "Error: Could not initialize heap allocator");
        return;
    }

    global_heap_alloc = (Heap_Allocator*)root_mem;
    global_heap_alloc->chunks = NULL;
    global_heap_alloc->total_bytes_allocated = 0;
    global_heap_alloc->bin_bitmap = 0;

    for (size_t i = 0; i < TOTAL_BINS; i++) {
        global_heap_alloc->bins[i] = NULL;
    }
}

void* heap_alloc(size_t size) {
    if (global_heap_alloc == NULL) {
        heap_init();
    }

    if (size == 0 || size > HEAP_ALLOCATION_SIZE_LIMIT) return NULL;

    size_t request_size = align_size((size + sizeof(Heap_Block_Header)), DEFAULT_ALIGNMENT);
    if (request_size < MIN_HEAP_BLOCK_SIZE) request_size = MIN_HEAP_BLOCK_SIZE;

    int ideal_bin = get_bin_index(request_size);
    int target_bin = ideal_bin;
    Heap_Free_Block *victim = NULL;

    while (target_bin < TOTAL_BINS) {
        target_bin = find_next_populated_bin(target_bin);

        if (target_bin == -1) break;

        victim = global_heap_alloc->bins[target_bin];

        if (target_bin >= SMALL_BIN_COUNT && target_bin == ideal_bin) {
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
        // Tenta crescer o heap. Se falhar (Sistema Operacional sem memória), desiste.
        if (heap_grow() == 0) {
            return NULL; 
        }
        
        // Se cresceu com sucesso, chama a si mesma de novo!
        // Agora as Bins estão cheias e o loop while lá em cima vai achar o bloco.
        return heap_alloc(size); 
    }

    remove_block_from_bin(target_bin, victim);

    size_t victim_size = GET_SIZE(victim->header);
    size_t remainder_size = victim_size - request_size;

    // Split do bloco de memória
    if (remainder_size >= MIN_HEAP_BLOCK_SIZE) {
        size_t flags = GET_FLAGS(victim->header);
        victim->header.size = request_size | flags;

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

// Lembre-se de atualizar o protótipo lá em cima também: int heap_grow();

int heap_grow() {
    Heap_Chunk *new_chunk = (Heap_Chunk*)backend_alloc(HEAP_CHUNK_SIZE, OWNER_HEAP);

    if (new_chunk == NULL) {
        fprintf(stderr, "Error: Could not allocate new chunk\n");
        return 0; // Falhou
    }

    new_chunk->capacity = HEAP_CHUNK_SIZE;
    void *data_start = (char*)new_chunk + sizeof(Heap_Chunk);

    insert_chunk(new_chunk);

    Heap_Free_Block *new_block = (Heap_Free_Block*)data_start;
    new_block->header.prev_size = 0;
    new_block->header.size = new_chunk->capacity - sizeof(Heap_Chunk);
    
    // A flag PREV_INUSE deve ser ligada, pois não há memória "antes" do chunk
    SET_FLAGS(new_block->header, FLAG_PREV_INUSE);

    insert_footer(new_block);
    insert_block_into_bin(new_block);

    global_heap_alloc->total_bytes_allocated += HEAP_CHUNK_SIZE;
    
    return 1; // Sucesso!
}


/* ======================================================
    FUNÇÕES AUXILIARES (Uso Interno)
======================================================
*/

static void insert_footer(Heap_Free_Block *block) {
    size_t real_size = GET_SIZE(block->header);
    size_t *footer = (size_t*)((char*)block + real_size - sizeof(size_t));
    *footer = real_size; 
}

static inline Heap_Free_Block* get_next_adjacent_block(Heap_Free_Block *block) {
    return (Heap_Free_Block*)((char*)block + GET_SIZE(block->header));
}

static void remove_block_from_bin(int bin_index, Heap_Free_Block *block) {
    if (block->prev) block->prev->next = block->next;
    else global_heap_alloc->bins[bin_index] = block->next;

    if (block->next) block->next->prev = block->prev;

    // Acessa o bitmap global diretamente
    if (global_heap_alloc->bins[bin_index] == NULL) {
        CLEAR_BIN(global_heap_alloc->bin_bitmap, bin_index);
    }
}

static void insert_block_into_bin(Heap_Free_Block *block) {
    size_t size = GET_SIZE(block->header);
    int bin_index = get_bin_index(size);

    block->next = global_heap_alloc->bins[bin_index];
    block->prev = NULL;

    if (global_heap_alloc->bins[bin_index]) {
        global_heap_alloc->bins[bin_index]->prev = block;
    }
    
    global_heap_alloc->bins[bin_index] = block;
    
    // Acessa o bitmap global diretamente
    SET_BIN(global_heap_alloc->bin_bitmap, bin_index);
}

static int get_bin_index(size_t size) {
    if (size <= MAX_SMALL_BIN_SIZE) {
        return (size / SMALL_BIN_STEP) - 2;
    }
    int index = SMALL_BIN_COUNT + fast_log2(size) - 9;
    if (index >= TOTAL_BINS) return TOTAL_BINS - 1;
    return index;
}

static int find_next_populated_bin(int ideal_index) {
    u64 binmap_search = global_heap_alloc->bin_bitmap;
    int i = ideal_index;
    for (; i < TOTAL_BINS; i++) {
        if (BIN_AT(binmap_search, i)) return i;
    }
    return -1;
}

static void insert_chunk(Heap_Chunk *new_chunk) {
    if (global_heap_alloc->chunks == NULL) {
        new_chunk->prev = NULL;
        new_chunk->next = NULL;
        global_heap_alloc->chunks = new_chunk;
    } else {
        new_chunk->next = global_heap_alloc->chunks;
        new_chunk->prev = NULL;
        global_heap_alloc->chunks->prev = new_chunk;
        global_heap_alloc->chunks = new_chunk;
    }
}

/* ======================================================
    MAIN (Testes)
======================================================
*/
int main() {
    backend_init(Megabytes(1));
    heap_init();

    int *arr = heap_alloc((10 * sizeof(int)));

    if (arr != NULL) {
        arr[3] = 16;
        printf("arr[3]: %d\n", arr[3]);
    } else {
        printf("Alocação falhou!\n");
    }

    return 0;
}