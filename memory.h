#ifndef MEMORY_H
#define MEMORY_H

#include "types.h"

#define HEAP_SIZE     (2 * 1024 * 1024)   /* 2 MB heap                   */
#define MEM_ALIGN     8                   /* payload alignment           */
#define MIN_PAYLOAD   16                  /* smallest block worth keeping*/
#define BLOCK_MAGIC   0xC0FFEE42u
#define NO_OWNER      (-1)

typedef struct block_header {
    uint32_t magic;                 /* BLOCK_MAGIC while valid            */
    uint32_t size;                  /* payload size in bytes              */
    int32_t  owner;                 /* pid that owns it, NO_OWNER if free */
    uint32_t free;                  /* 1 = free, 0 = allocated            */
    struct block_header* prev;      /* previous block in memory           */
    struct block_header* next;      /* next block in memory               */
} block_t;                          /* 24 bytes -> keeps 8-byte alignment */

typedef struct {
    uint32_t heap_start;
    uint32_t heap_end;
    uint32_t total_bytes;           /* HEAP_SIZE                          */
    uint32_t used_bytes;            /* payload bytes in use               */
    uint32_t free_bytes;            /* payload bytes free                 */
    uint32_t largest_free;          /* biggest single free payload        */
    uint32_t blocks;                /* total blocks                       */
    uint32_t free_blocks;
    uint32_t allocs, frees, failed; /* counters                           */
    uint32_t fragmentation_pct;     /* 100 * (1 - largest_free/free)      */
} mem_stats_t;

void     mem_init(void);
void*    kmalloc(size_t size);                    /* owner = current pid */
void*    kmalloc_for(size_t size, int owner);     /* explicit owner      */
void*    kcalloc(size_t count, size_t size);      /* zeroed              */
int      kfree(void* ptr);                        /* 0 ok, -1 error      */
uint32_t mem_free_owner(int pid);                 /* returns blocks freed*/
uint32_t mem_owned_bytes(int pid);

uint32_t mem_heap_start(void);
uint32_t mem_heap_end(void);
void     mem_get_stats(mem_stats_t* s);
void     mem_dump(int max_lines);
int      mem_selftest(void);                      /* returns failures    */

#endif
