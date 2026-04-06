#include <stdio.h>
#include "../include/backend_manager.h"
#include "../include/utilities.h"
#include <string.h>

/* ======================================================
    CONSTANTES E MACROS
======================================================
*/
#define MIN_HEAP_BLOCK_SIZE 32
#define HEAP_CHUNK_SIZE (size_t)Killobytes(256)
#define HEAP_ALLOCATION_SIZE_LIMIT (size_t)Killobytes(128)
#define TOTAL_BINS 49
#define MAX_SMALL_BIN_SIZE 512
#define SMALL_BIN_COUNT 31
#define SMALL_BIN_STEP 16

#define BINMAP_LSHIFT(binmap, n) ((binmap) >> (n))
#define BIN_AT(binmap, index) (((binmap) >> (index)) & 0x1) 
#define SET_BIN(binmap, index) ((binmap) |= (1ULL << (index)))
#define CLEAR_BIN(binmap, index) ((binmap) &= ~(1ULL << (index)))

#define SIZE_MASK (~0xFULL) // Zera os 5 últimos bits
#define GET_SIZE(header) (size_t)((header).size & SIZE_MASK)
#define GET_FLAGS(header) (size_t)((header).size & ~(SIZE_MASK))
#define SET_FLAGS(header, flags) ((header).size |= (flags))
#define CLEAR_FLAGS(header) ((header).size &= SIZE_MASK)

// FLAGS DE CONTROLE
#define FLAG_PREV_INUSE 0x01
#define FLAG_IS_MMAPED 0x02
#define FLAG_IS_ALLOCATED 0x04

#define SET_PREV_INUSE(header) ((header).size |= FLAG_PREV_INUSE)
#define CLEAR_PREV_INUSE(header) ((header).size &= ~(FLAG_PREV_INUSE))
#define HAS_PREV_INUSE(header) ((header).size & FLAG_PREV_INUSE)
#define IS_ALLOCATED(header) ((header).size & FLAG_IS_ALLOCATED)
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
static Heap_Allocator *g_allocator = NULL;


/* ======================================================
    DECLARAÇÕES
======================================================
*/
static int get_bin_index(size_t size);
static int find_next_populated_bin(int ideal_index);
static void remove_block_from_bin(int bin_index, Heap_Free_Block *block);
static void insert_block_into_bin(Heap_Free_Block *block);
static inline Heap_Free_Block* get_next_adjacent_block(Heap_Free_Block *block);
static void insert_chunk(Heap_Chunk *new_chunk);
void debug_dump_block(Heap_Free_Block *block, const char *label);
void heap_init();
int heap_grow();


/* ======================================================
    FUNÇÕES PRINCIPAIS (API)
======================================================
*/

void heap_init() {
    Heap_Chunk *first_chunk = (Heap_Chunk*)backend_alloc(HEAP_CHUNK_SIZE, OWNER_HEAP);
    // void *root_mem = backend_alloc(PAGE_SIZE, OWNER_HEAP);

    if (first_chunk == NULL) {
        fprintf(stderr, "Error: Could not initialize heap allocator");
        return;        
    }

    first_chunk->capacity = HEAP_CHUNK_SIZE;
    first_chunk->prev = NULL;
    first_chunk->next = NULL;

    void *data_start = (char*)first_chunk + sizeof(Heap_Chunk);

    g_allocator = (Heap_Allocator*)data_start;

    g_allocator->chunks = first_chunk;
    g_allocator->total_bytes_allocated = HEAP_CHUNK_SIZE;
    g_allocator->bin_bitmap = 0;
    for (int i = 0; i < TOTAL_BINS; i++) {
        g_allocator->bins[i] = NULL;
    }

    Heap_Free_Block *first_block = (Heap_Free_Block*)((char*)data_start + sizeof(Heap_Allocator));
    size_t free_size = first_chunk->capacity - sizeof(Heap_Chunk) - sizeof(Heap_Allocator) - sizeof(Heap_Block_Header);

    first_block->header.prev_size = 0;
    first_block->header.size = free_size;
    SET_PREV_INUSE(first_block->header);

    Heap_Block_Header *epilogue = (Heap_Block_Header*)((char*)first_block + free_size);
    epilogue->size = 0; // Tamanho 0 serve como barreira visual e técnica
    SET_ALLOCATED(*epilogue);

    insert_block_into_bin(first_block);
}

void* heap_alloc(size_t size) {
    if (g_allocator == NULL) {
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

        victim = g_allocator->bins[target_bin];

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
        
        Heap_Free_Block *next_adj = get_next_adjacent_block(remainder);
        next_adj->header.size = remainder_size;
        insert_block_into_bin(remainder);
    } else {
        request_size = victim_size;
        Heap_Free_Block *next_adjacent = get_next_adjacent_block(victim);
        SET_PREV_INUSE(next_adjacent->header);
    }

    SET_ALLOCATED(victim->header);
    debug_dump_block(victim, "block stats:");
    return (void*)((char*)victim + sizeof(Heap_Block_Header));
}

// TODO: heap_free()

void heap_free(void *ptr) {
    if (ptr == NULL) return;

    Heap_Free_Block *freed_block = (Heap_Free_Block*)((char*)ptr - sizeof(Heap_Block_Header));
    Heap_Free_Block *new_block = freed_block;

    size_t freed_size = GET_SIZE(freed_block->header);
    size_t final_size = freed_size;

    if (HAS_PREV_INUSE(freed_block->header) == 0) {
        size_t prev_size = freed_block->header.prev_size;
        Heap_Free_Block *prev_block = (Heap_Free_Block*)((char*)freed_block - prev_size);

        final_size += prev_size;
        new_block = prev_block;
    }

    Heap_Free_Block *next_block = get_next_adjacent_block(freed_block);

    if ((GET_FLAGS(next_block->header) & FLAG_IS_ALLOCATED) == 0) {
        size_t next_size = GET_SIZE(next_block->header);

        remove_block_from_bin(get_bin_index(next_size), next_block);

        final_size += next_size;
    }

    size_t old_flags = GET_FLAGS(new_block->header);
    new_block->header.size = final_size | (old_flags & ~(FLAG_IS_ALLOCATED));

    Heap_Free_Block *new_next_adjacent = get_next_adjacent_block(new_block);

    CLEAR_PREV_INUSE(new_next_adjacent->header);
    new_next_adjacent->header.prev_size = final_size;

    insert_block_into_bin(new_block);
}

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
    SET_PREV_INUSE(new_block->header);

    insert_block_into_bin(new_block);

    g_allocator->total_bytes_allocated += HEAP_CHUNK_SIZE;
    
    return 1; // Sucesso!
}


/* ======================================================
    FUNÇÕES AUXILIARES (Uso Interno)
======================================================
*/

static inline Heap_Free_Block *get_previous_adjacent_block(Heap_Free_Block *block) {

}

static inline Heap_Free_Block* get_next_adjacent_block(Heap_Free_Block *block) {
    return (Heap_Free_Block*)((char*)block + GET_SIZE(block->header));
}

static void remove_block_from_bin(int bin_index, Heap_Free_Block *block) {
    if (block->prev) block->prev->next = block->next;
    else g_allocator->bins[bin_index] = block->next;

    if (block->next) block->next->prev = block->prev;

    // Acessa o bitmap global diretamente
    if (g_allocator->bins[bin_index] == NULL) {
        CLEAR_BIN(g_allocator->bin_bitmap, bin_index);
    }
}

static void insert_block_into_bin(Heap_Free_Block *block) {
    size_t size = GET_SIZE(block->header);
    int bin_index = get_bin_index(size);

    block->next = g_allocator->bins[bin_index];
    block->prev = NULL;

    if (g_allocator->bins[bin_index]) {
        g_allocator->bins[bin_index]->prev = block;
    }
    
    g_allocator->bins[bin_index] = block;
    
    // Acessa o bitmap global diretamente
    SET_BIN(g_allocator->bin_bitmap, bin_index);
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
    u64 binmap_search = g_allocator->bin_bitmap;
    int i = ideal_index;
    for (; i < TOTAL_BINS; i++) {
        if (BIN_AT(binmap_search, i)) return i;
    }
    return -1;
}

static void insert_chunk(Heap_Chunk *new_chunk) {
    if (g_allocator->chunks == NULL) {
        new_chunk->prev = NULL;
        new_chunk->next = NULL;
        g_allocator->chunks = new_chunk;
    } else {
        new_chunk->next = g_allocator->chunks;
        new_chunk->prev = NULL;
        g_allocator->chunks->prev = new_chunk;
        g_allocator->chunks = new_chunk;
    }
}

void debug_dump_block(Heap_Free_Block *block, const char *label) {
    if (!block) return;

    size_t raw_size = block->header.size;
    size_t real_size = GET_SIZE(block->header);
    int is_alloc = (raw_size & FLAG_IS_ALLOCATED) != 0;
    int prev_inuse = (raw_size & FLAG_PREV_INUSE) != 0;

    printf("\n=== DUMP DO BLOCO: %s ===\n", label);
    printf("Endereco Base:   %p\n", (void*)block);
    printf("Tamanho Real:    %zu bytes\n", real_size);
    printf("Flags:           [ %s | %s ]\n", 
           is_alloc ? "ALLOCATED" : "FREE", 
           prev_inuse ? "PREV_INUSE" : "PREV_FREE");

    // Imprime o HEADER cru (Hexadecimal)
    printf("Header Memoria:  [prev_size: 0x%zx] [size: 0x%zx]\n", 
           block->header.prev_size, block->header.size);

    // Se estiver livre, o Footer DEVE existir e ser igual ao real_size
    if (!is_alloc) {
        size_t *footer = (size_t*)((char*)block + real_size - sizeof(size_t));
        printf("Footer Endereco: %p\n", (void*)footer);
        printf("Footer Valor:    %zu (0x%zx)\n", *footer, *footer);
        
        if (*footer != real_size) {
            printf("!!! ALERTA: CORRUPCAO DE FOOTER !!!\n");
        }
    }
    printf("==================================\n");
}



/* ======================================================
    MAIN (Testes)
======================================================
*/





struct Object_80 {
    char bytes[64];
};

struct Object_64 {
    char bytes[48];
};

struct Object_48 {
    char bytes[32];
};

struct Object_32 {
    char bytes[16];
};


int main() {
    backend_init(Megabytes(1));
    heap_init();

    struct Object_80 *obj_01 = heap_alloc(sizeof(struct Object_80));

    struct Object_64 *obj_02 = heap_alloc(sizeof(struct Object_64));

    heap_free(obj_01);

    struct Object_80 *obj_03 = heap_alloc(sizeof(struct Object_32));
    struct Object_80 *obj_04 = heap_alloc(sizeof(struct Object_32));

    // print_addr(obj_03, "obj_03 addr:");
}