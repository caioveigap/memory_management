# Basic Region Allocator

Este repositório implementa uma versão básica, single-thread e testável de um
alocador de memória customizado em C.

A versão atual abandona o backend antigo baseado em buddy-system, page
descriptors e chunks. O core agora é organizado ao redor de regiões virtuais,
Arenas, Pools, Heap e um registry simples por range.

## Arquitetura Implementada

```text
memory.c
  sys_alloc / sys_free
  size classes pequenas
  roteamento via registry

registry.c
  range -> owner
  busca linear simples

pool.c
  blocos fixos
  free-list intrusiva
  Arena interna

heap.c
  blocos variáveis
  header por bloco
  free-list única
  split e coalescing
  Arena interna

arena.c
  bump allocator
  commit incremental
  clear/reset/temp

vm.c
  mmap / mprotect / munmap
```

## Responsabilidades

- `vm.h` / `vm.c`: camada fina sobre o SO. Obtém page size, reserva memória
  virtual, commita, decommita de forma simples e libera regiões.
- `arena.h` / `arena.c`: alocador linear sobre uma região virtual. Não suporta
  `free` individual.
- `pool.h` / `pool.c`: alocador de blocos fixos sobre uma Arena interna. Blocos
  livres armazenam o ponteiro `next` dentro do próprio bloco.
- `heap.h` / `heap.c`: alocador genérico de tamanho variável. Usa header por
  bloco, split, coalescing e free-list única.
- `registry.h` / `registry.c`: registry simples por ranges. Permite que
  `sys_free(ptr)` descubra se o ponteiro pertence a Pool, Heap ou Arena.
- `memory.h` / `memory.c`: fachada pública. Inicializa o allocator, roteia
  alocações pequenas para Pools e alocações maiores para Heap.

## O Que Foi Removido

- `backend_manager`;
- buddy-system;
- page descriptors;
- page bins;
- `Pool_Chunk`;
- `Heap_Chunk`;
- roteamento por `Page_Owner`;
- dependências de `backend_alloc`, `backend_free`, `get_descriptor` e
  `get_order`.

## Invariantes Principais

- VM:
  - regiões reservadas são alinhadas a page size;
  - commit/decommit só atua dentro da região reservada;
  - `vm` não conhece Pool, Heap, Arena ou registry.

- Arena:
  - alocação é monotônica por bump pointer;
  - ponteiros retornados são alinhados;
  - crescimento acontece por commit incremental;
  - `arena_clear` reseta apenas `alloc_pos`;
  - não existe `free(ptr)` individual.

- Pool:
  - `block_size >= sizeof(void*)`;
  - `block_size` é alinhado a `DEFAULT_ALIGNMENT`;
  - free-list contém apenas blocos da própria Pool;
  - blocos alocados não têm header próprio.

- Heap:
  - cada bloco tem header com tamanho e tamanho anterior;
  - blocos livres usam a área de payload para links da free-list;
  - `heap_free` tenta coalescer com vizinhos livres;
  - crescimento usa a Arena interna.

- Registry:
  - ranges registrados não podem se sobrepor;
  - busca atual é linear;
  - usado por `sys_free` para escolher Pool, Heap ou Arena.

## Comportamento Público

- `sys_alloc(0)` retorna `NULL`.
- `sys_free(NULL)` é no-op.
- Alocações até `512` bytes usam size classes: `16`, `32`, `64`, `128`, `256`,
  `512`.
- Alocações maiores usam o Heap global.
- `sys_free` em ponteiro de Arena reporta erro em debug, pois Arena não suporta
  liberação individual.
- Ponteiros desconhecidos reportam erro em debug.

## Limitações Atuais

- single-thread;
- sem remote free;
- sem substituição de `malloc`, `free`, `calloc` ou `realloc` da libc;
- sem large allocations dedicadas via `mmap`;
- sem decommit agressivo;
- registry fixo e simples;
- Heap usa free-list única, não bins segregadas;
- performance ainda não foi otimizada.

## Build e Testes

```sh
make test
make sanitize
```

O alvo `sanitize` usa AddressSanitizer e UBSan. Leak detection é desabilitado no
alvo porque pode falhar em ambientes executados sob ptrace.

## Próximos Passos

- adicionar `calloc`/`realloc` próprios;
- criar large allocations dedicadas para tamanhos acima de um threshold;
- evoluir o Heap para segregated free-list;
- medir fragmentação interna por size class;
- adicionar decommit controlado para Heap e Pools vazias;
- desenhar suporte multi-thread com per-thread heaps/pools e remote free;
- melhorar o registry sem voltar a recriar o antigo page manager.
