# Architecture Context

Este documento registra o contexto arquitetural atual do projeto. O objetivo aqui
nao e prescrever uma implementacao final detalhada, mas organizar o estado mental
da codebase para discussoes futuras de arquitetura.

## 1. Objetivo do Projeto

O projeto e uma tentativa de construir um gerenciador de memoria dinamico para a
runtime C, funcionando como um substituto experimental para `malloc`/`free` da
glibc.

O alocador tenta combinar mecanismos especializados para diferentes perfis de
uso:

- **Pool allocator** para alocacoes pequenas e de tamanho fixo.
- **Arena allocator** para alocacoes sequenciais, temporarias ou com lifetime
  agrupado.
- **Heap allocator** baseado em segregated free-list para alocacoes genericas de
  tamanho variavel.

Os principais problemas que o projeto tenta resolver sao:

- reduzir overhead por alocacao pequena;
- melhorar localidade de memoria;
- reduzir fragmentacao externa;
- controlar melhor lifetimes de memoria;
- experimentar uma arquitetura modular de alocador;
- criar base para suporte eficiente a multi-threading.

Premissas tecnicas atuais:

- ambiente alvo principal parece ser Linux;
- uso de `mmap`, `mprotect` e `munmap`;
- pagina de memoria assumida como unidade importante, historicamente `4096`
  bytes;
- alinhamento default historico de `2 * sizeof(void*)`;
- preferencia por reserva virtual grande com commit incremental;
- alocacoes pequenas ate cerca de `512` bytes tendem a ir para Pools;
- alocacoes medias/grandes tendem a ir para Heap;
- Arenas nao suportam `free` individual, apenas reset/clear/release.

## 2. Estado Atual da Codebase

Arquivos e modulos principais hoje:

- `include/memory.h`: fachada publica agregando inicializacao, `sys_alloc`,
  `sys_free`, Arena, Pool e Heap.
- `src/memory.c`: roteador de alocacoes por tamanho e por ownership.
- `include/arena.h` e `src/arena.c`: Arena com reserva virtual e commit
  incremental.
- `include/pool.h` e `src/pool.c`: Pool allocator ainda baseado em chunks e
  descritores de pagina do backend antigo.
- `include/heap.h` e `src/heap.c`: Heap em transicao; mistura estruturas novas
  com referencias antigas.
- `include/backend.h` e `src/backend.c`: existem, mas estao vazios.
- `include/utilities.h`: tipos, alinhamento, macros de tamanho e helpers.
- `include/benchmark.h`: macros simples de benchmark.
- `docs/notes.md`: historico de ideias, design notes e racional da arquitetura
  antiga.
- `test/*`: testes e benchmarks, muitos ainda apontando para APIs antigas.

Arquivos em transicao/refatoracao:

- `src/memory.c` ainda inclui `backend_manager.h`, que foi removido da arvore de
  trabalho.
- `src/arena.c` ainda inclui `backend_manager.h`, mas a direcao arquitetural
  parece ser mover essa dependencia para uma camada menor de memoria virtual.
- `src/pool.c` ainda depende de `Page_Descriptor`, `OWNER_POOL`,
  `backend_alloc`, `backend_free`, `get_descriptor`, `get_order` e
  `REQUEST_SIZE_FROM_ORDER`, todos do backend antigo.
- `src/heap.c` referencia `Heap_Allocator`, `Heap_Chunk`, `g_heap_allocator`,
  `heap_allocator_create`, `backend_alloc` e `OWNER_HEAP`, mas o header atual
  nao declara essas estruturas. O arquivo esta parcialmente quebrado.
- `include/backend.h` e `src/backend.c` indicam uma tentativa de substituir
  `backend_manager`, mas ainda nao possuem conteudo.

Inconsistencias principais:

- headers removidos pelo Git ainda sao incluidos por fontes e testes;
- `backend_manager.h/.c` foram deletados na working tree, mas a maioria dos
  modulos ainda depende deles;
- `memory.h` expande APIs de varios modulos, mas alguns headers individuais
  tambem incluem `memory.h`, criando risco de acoplamento circular;
- a arquitetura nova de Arena convive com o modelo antigo de chunks/page
  descriptors;
- testes documentam expectativas antigas e nao representam mais uma fonte
  confiavel do design final.

Legado aparente:

- `backend_manager` com buddy-system, bins de paginas, `Page_Descriptor`,
  `Page_Owner` e `zone_header`;
- `Pool_Chunk` como unidade central de crescimento da Pool;
- `Heap_Chunk` como unidade central de crescimento do Heap;
- roteamento de `free` baseado em descritor de pagina.

Arquitetura nova aparente:

- Arena como unidade de reserva virtual continua;
- commit incremental sob demanda;
- scratch arena por thread via `__thread Arena *tl_arena`;
- tentativa de simplificar o backend para uma camada menor (`backend.h/.c`);
- intencao de remover chunks e deixar Pool/Heap suportados por Arenas.

## 3. Historico Relevante pelo Git

Commits relevantes observados:

- `5ff0171 Initial Commit`: inicio do projeto.
- `35adc37 Pool Allocator refactor`: refatoracao inicial do Pool allocator.
- `e5e8971 Pool allocator funcionando`: Pool com backend de paginas, chunks
  livres e requisicao de memoria refinada.
- `a921615 Função 'pool_free(void *ptr)' implementada`: introduz ou consolida
  liberacao de blocos de Pool.
- `3c1737f palloc() implementado`: alocacao automatica em pools genericas.
- `c1d35d0 Início da implementação do Gerenciador de Páginas`: comeca o
  backend manager.
- `8252605 Backend finalizado`: backend manager com API de paginas.
- `5031328 Pool Allocator refatorado e finalizado`: integracao Pool + Backend e
  sistema de chunks refatorado.
- `8dcbb71 Correção de bugs em Pool Allocator + Backend`: estabilizacao do
  modelo antigo.
- `c348e50 Melhora significativa na performance do Pool Allocator`: foco em
  performance de grandes volumes de alocacoes.
- `d5c7f6e Protótipo do heap allocator`: introducao do Heap e reorganizacao de
  diretorios.
- `bf26237 heap_alloc() funcional`: Heap allocation passa a funcionar melhor.
- `782ce17 função heap_free()`: implementacao de liberacao/coalescing no Heap.
- `14148da Implementação da Arena`: adiciona Arena, remove prototipos e altera
  backend/heap/pool. Este commit parece ser o ponto de virada para a arquitetura
  nova.

Como a arquitetura era antes da refatoracao:

```text
backend_manager
  reserva uma regiao global
  mantem page descriptors
  usa bins/buddy-system para grupos de paginas
  identifica owner de cada pagina

pool
  pede chunks ao backend
  divide chunks em blocos fixos
  usa descritor de pagina para encontrar o chunk dono no free

heap
  pede chunks ao backend
  divide chunks em blocos variaveis
  usa bins/free-list e coalescing

arena
  existia como prototipo ou modulo menos central
```

O que mudou na direcao atual:

- Arena ganhou papel mais fundamental.
- A ideia de reservar uma grande regiao virtual e commitar sob demanda passou a
  substituir parte da responsabilidade do backend manager.
- `backend_manager` foi removido da working tree, mas ainda nao foi substituido
  completamente.
- `backend.h/.c` vazios sugerem que o backend sera refeito como camada menor.
- O usuario decidiu abandonar chunks para Pool e Heap, usando Arenas dedicadas.

Decisoes que parecem motivar a migracao:

- buddy-system/page manager e mais complexo do que o necessario;
- Arena consegue reservar continuidade virtual com menos metadados;
- `mmap(PROT_NONE)` + commit incremental via `mprotect` reduz a necessidade de
  administrar paginas manualmente;
- Pool e Heap podem ser mecanismos sobre regioes continuas, nao clientes de um
  backend de paginas sofisticado;
- performance do fast path deve ser priorizada sobre flexibilidade excessiva do
  backend.

## 4. Arquitetura Antiga

Relacao entre blocos principais:

```text
allocator/memory
  -> backend_manager
      -> page descriptors
      -> page bins / buddy-system
      -> mmap/mprotect
  -> pool
      -> Pool_Chunk
      -> Pool_Block free-list
  -> heap
      -> Heap_Chunk
      -> Heap_Free_Block bins
  -> arena
      -> mmap reservation
```

Pontos fortes:

- ownership por pagina permitia rotear `free(ptr)` para Pool, Heap ou Arena;
- chunks podiam ser devolvidos ao backend quando vazios;
- page descriptors evitavam headers dentro da pagina de usuario;
- buddy-system dava uma politica organizada para grupos contiguos de paginas;
- Pool allocator tinha fast path simples dentro de cada chunk.

Problemas:

- complexidade alta para um projeto cujo mecanismo principal pode ser Arena;
- muitos modulos dependiam de detalhes internos do backend;
- `pool_free` dependia de `Page_Descriptor` e `zone_header`;
- chunks viraram uma abstracao central, mesmo quando a regiao virtual continua
  resolveria o problema;
- buddy-system pode introduzir fragmentacao interna em potencias de dois;
- multi-threading ficaria dificil sem locks globais ou duplicacao de backend;
- a API publica e os headers ficaram acoplados ao modelo interno.

## 5. Arquitetura Nova Pretendida

A direcao mais coerente da migracao e:

```text
vm/os memory
  camada fina sobre mmap/mprotect/munmap

arena
  reserva virtual continua
  commit incremental
  bump allocation
  clear/reset/destroy

pool
  classe de tamanho fixo
  arena dedicada
  free-list de blocos livres

heap
  segregated free-list
  arena dedicada
  split/coalesce/top block

thread_context
  pools por thread
  heap por thread ou sub-heap por thread
  scratch arenas
  remote free queue

allocator/memory
  API publica
  roteamento de alloc/free
  inicializacao global
  registry de ownership/ranges
```

Abstracoes novas surgindo:

- `Arena` como base para crescimento de memoria;
- `Arena_Temp` como marcador de escopo temporario;
- thread-local scratch arena via `__thread`;
- `backend.h/.c` novo, provavelmente substituindo `backend_manager` por uma
  camada menor;
- `memory.h` como fachada publica unica.

Modulos recomendados e responsabilidades:

- `vm.h/.c`: pagina do SO, reserva virtual, commit, decommit, release.
- `arena.h/.c`: alocacao linear sobre uma regiao virtual.
- `pool.h/.c`: blocos fixos, free-list, size classes.
- `heap.h/.c`: blocos variaveis, bins, split, coalesce, top block.
- `thread_context.h/.c`: estado por thread, inicializacao lazy, scratch arenas,
  remote frees.
- `registry.h/.c`: mapeamento de ranges para owner, usado por `sys_free`.
- `memory.h/.c`: API publica e roteamento.
- `benchmark.h` ou `benchmark.c`: medicao fora do core allocator.

## 6. Pontos de Design Ainda em Aberto

Perguntas arquiteturais:

- `sys_free(ptr)` deve descobrir ownership por header, por page table, ou por
  registry de ranges?
- Pools genericas devem ser globais, por thread, ou hibridas?
- Heap deve ser unico global, por thread, ou N arenas/sub-heaps?
- Alocacoes acima de qual tamanho devem ir direto para `mmap`?
- Pool deve usar classes somente em potencias de 2 ou classes mais densas?
- Arena de Pool deve poder decommitar memoria quando a Pool ficar vazia?
- Scratch arenas devem ser uma por thread ou um pequeno array por thread?
- Como lidar com `free` chamado em thread diferente da que alocou?
- A API publica deve expor `Pool *` e `Arena *` ou privilegiar `sys_alloc`?

Trade-offs:

- Arena dedicada por Pool simplifica fast path, mas pode reter memoria em Pools
  pouco usadas.
- Heap unico reduz memoria reservada, mas cria lock contention.
- Heap por thread melhora performance, mas complica remote free e balanceamento.
- Header por bloco facilita `free`, mas aumenta overhead em alocacoes pequenas.
- Registry por range reduz overhead por bloco, mas adiciona custo de lookup e
  uma estrutura global sensivel a concorrencia.
- Page table de ownership e rapida, mas pode recriar a complexidade do backend
  antigo.

Riscos de overengineering:

- recriar o buddy-system sob outro nome;
- criar um registry global complexo antes de estabilizar Pool/Heap/Arena;
- suportar muitas politicas de crescimento cedo demais;
- expor APIs demais antes de fechar invariantes internas;
- adicionar multi-threading completo antes de ter o single-thread correto.

Riscos de acoplamento:

- `pool.c` conhecer detalhes de `vm` ou de page descriptors;
- `heap.c` depender de internals de `arena.c`;
- `memory.h` virar um header monolitico que todos incluem;
- testes dependerem de estruturas internas;
- debug/benchmark contaminarem o core allocator.

## 7. Glossario do Projeto

- **Allocator**: camada que oferece `sys_alloc`/`sys_free` e decide qual
  mecanismo atende a requisicao.
- **Arena**: regiao continua reservada virtualmente, com alocacao sequencial por
  bump pointer. Libera tudo de uma vez via clear/reset/destroy.
- **Scratch arena**: Arena temporaria por thread, usada para memoria de curta
  duracao com marcador `Arena_Temp`.
- **Arena_Temp**: snapshot de uma Arena, normalmente contendo ponteiro da Arena
  e posicao anterior para rollback.
- **Pool**: alocador de blocos de tamanho fixo. Bom para objetos pequenos e
  repetidos.
- **Block**: unidade entregue ao usuario ou unidade interna do Heap/Pool.
- **Pool_Block**: bloco livre dentro de uma Pool, reutilizado para armazenar
  ponteiro `next`.
- **Chunk**: na arquitetura antiga, regiao obtida do backend e subdividida por
  Pool ou Heap. Na arquitetura pretendida, o conceito deve desaparecer ou deixar
  de ser central.
- **Heap**: alocador generico de tamanho variavel, baseado em blocos com header,
  bins e free-list.
- **Free list**: lista encadeada de blocos livres.
- **Segregated free-list**: varias free-lists separadas por classe de tamanho.
- **Bin**: uma classe/lista de blocos livres.
- **Region**: intervalo continuo de memoria reservado para uma Arena, Pool, Heap
  ou large allocation.
- **Page**: unidade do sistema operacional, historicamente assumida como 4 KiB.
- **Commit**: tornar paginas reservadas acessiveis, via `mprotect` no modelo
  atual.
- **Reserve**: reservar espaco virtual com `mmap(PROT_NONE)`.
- **Decommit**: remover acesso/uso fisico de paginas, conceitualmente via
  `mprotect(PROT_NONE)` ou mecanismo equivalente.
- **Backend manager**: modulo antigo que administrava paginas, buddy-system e
  descritores.
- **Page_Descriptor**: metadado antigo por pagina, usado para saber owner,
  ordem, flags e `zone_header`.
- **Owner**: subsistema dono de uma regiao ou pagina: Pool, Heap, Arena, Debug,
  None.
- **Remote free**: liberacao feita por thread diferente da thread dona da
  alocacao.

## 8. Mapa dos Arquivos

- `include/memory.h`: fachada publica. Transicional, mas aponta para a
  arquitetura nova.
- `src/memory.c`: roteador `sys_alloc`/`sys_free`. Transicional; ainda depende
  de `backend_manager` e `Page_Descriptor`.
- `include/arena.h`: declaracao de Arena. Nova/transicional; ainda inclui
  `memory.h`, o que pode gerar acoplamento.
- `src/arena.c`: implementacao de Arena com reserva/commit. Parte mais proxima
  da arquitetura nova, mas ainda chama funcoes do backend antigo.
- `include/pool.h`: estrutura de Pool com `Pool_Chunk`. Legado/transicional.
- `src/pool.c`: Pool baseada em chunks e descritores de pagina. Predominante
  legado.
- `include/heap.h`: header simplificado demais para o estado real de
  `heap.c`. Transicional.
- `src/heap.c`: Heap em free-list segregada, mas quebrado por mistura de modelo
  novo e antigo. Transicional.
- `include/backend.h`: placeholder vazio para o backend novo. Nova intencao,
  ainda sem implementacao.
- `src/backend.c`: placeholder vazio para o backend novo. Nova intencao, ainda
  sem implementacao.
- `include/utilities.h`: tipos e helpers basicos. Compartilhado.
- `include/benchmark.h`: benchmark header-only. Suporte, nao core.
- `docs/notes.md`: registro historico e conceitual. Documentacao de legado e
  raciocinio arquitetural.
- `README.md`: praticamente vazio, sem peso arquitetural.
- `Makefile`: build automatico de `src/*.c` e `test/*.c`. Transicional; ainda
  comenta nomes antigos.
- `test/test_arena.c`: testa a Arena e scratch nesting, mas inclui backend
  antigo. Transicional.
- `test/test_suite_pool.c`: suite forte de Pool baseada no modelo de chunks.
  Legado util para comportamento, nao para arquitetura final.
- `test/heap_test.c`: teste simples do Heap antigo/transicional.
- `test/bench.c`, `test/test_benchmark.c`, `test/test_01.c`,
  `test/test_02.c`: benchmarks e testes historicos. Muitos ainda dependem de
  APIs antigas.

## 9. Diagrama Textual

Arquitetura recomendada:

```text
public API
  memory.h / memory.c
    allocator_init()
    sys_alloc(size)
    sys_free(ptr)
    |
    +-- thread_context
    |     per-thread pools
    |     per-thread heap
    |     scratch arenas
    |     remote free queue
    |
    +-- registry
    |     ptr/range -> owner
    |     owner -> pool/heap/arena/large allocation
    |
    +-- pool
    |     fixed-size blocks
    |     free-list
    |     arena-backed growth
    |
    +-- heap
    |     variable-size blocks
    |     segregated free-list
    |     split/coalesce
    |     arena-backed growth
    |
    +-- arena
          reserve/commit region
          bump pointer
          clear/temp/destroy
          |
          +-- vm/os memory
                mmap reserve
                mprotect commit/decommit
                munmap release
```

Fast path desejado:

```text
small sys_alloc
  -> current thread context
  -> size class pool
  -> pop free-list
  -> return block

medium sys_alloc
  -> current thread heap
  -> bin lookup
  -> split if needed
  -> return block

scratch allocation
  -> thread scratch arena
  -> bump pointer
  -> return memory

sys_free
  -> registry/header lookup owner
  -> same-thread free directly
  -> cross-thread enqueue remote free
```

## 10. Perguntas para Discussao Arquitetural Profunda

Perguntas para levar a uma discussao externa:

- Qual e o melhor mecanismo de ownership para um allocator C customizado:
  header por bloco, page table, radix tree por range, ou registry ordenado?
- Para alocacoes pequenas, vale mais a pena Pools globais por size class ou
  Pools por thread?
- Como implementar remote free com baixo overhead e sem comprometer cache
  locality?
- Qual conjunto de size classes minimiza fragmentacao interna sem aumentar
  demais a quantidade de Pools?
- O Heap deve ser um unico heap global, heap por thread, ou modelo hibrido com
  arenas/sub-heaps?
- Como desenhar um top block eficiente sobre uma Arena com commit incremental?
- Quando o alocador deve decommitar memoria de volta ao SO?
- Como balancear reserva virtual grande com limites reais de address space em
  sistemas diferentes?
- O projeto deve mirar compatibilidade com `malloc/free/realloc/calloc` ou uma
  API propria primeiro?
- Como implementar `realloc` sobre Pool, Heap e large allocations?
- O que deve acontecer se `free` receber ponteiro invalido, double free ou
  ponteiro de Arena?
- Quais invariantes devem ser verificadas em debug e removidas em release?
- Como medir fragmentacao interna e externa neste projeto?
- Quais benchmarks sao representativos: ping-pong, random churn, producer
  consumer multi-thread, lifetime grouped allocations?
- Como evitar que a camada `vm` cresca e vire outro backend manager complexo?
- Quais partes precisam ser lock-free e quais podem usar mutex sem prejudicar o
  fast path?
- Como organizar headers para evitar dependencia circular entre `memory`,
  `arena`, `pool` e `heap`?
- O allocator deve ter configuracao global ou parametros por thread/contexto?
- Qual e a estrategia para objetos muito grandes: sempre `mmap` direto ou Heap
  com threshold alto?
- Como testar multi-threading sem tornar os testes flakey?
