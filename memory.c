#include "memory.h"
#include "kprintf.h"
#include "string.h"
#include "interrupts.h"
#include "process.h"

extern char __kernel_end[];          /* defined in link.ld */

#define HDR ((uint32_t)sizeof(block_t))

static block_t* heap_head;
static uint32_t heap_start, heap_end;
static uint32_t n_allocs, n_frees, n_failed;

static uint32_t align_up(uint32_t v, uint32_t a) {
    return (v + a - 1) & ~(a - 1);
}

static void* payload(block_t* b) {
    return (void*)(b + 1);
}

/* ---------- initialisation ---------- */

void mem_init(void) {
    heap_start = align_up((uint32_t)__kernel_end, 4096);
    heap_end   = heap_start + HEAP_SIZE;

    /* the whole heap starts as one big free block */
    heap_head        = (block_t*)heap_start;
    heap_head->magic = BLOCK_MAGIC;
    heap_head->size  = HEAP_SIZE - HDR;
    heap_head->owner = NO_OWNER;
    heap_head->free  = 1;
    heap_head->prev  = NULL;
    heap_head->next  = NULL;

    n_allocs = n_frees = n_failed = 0;
}

uint32_t mem_heap_start(void) { return heap_start; }
uint32_t mem_heap_end(void)   { return heap_end; }

/* ---------- internal helpers ---------- */

/* Split b so that it holds exactly `size` bytes, if the leftover is big
 * enough to be a useful block on its own. */
static void split_block(block_t* b, uint32_t size) {
    block_t* rest;

    if (b->size < size + HDR + MIN_PAYLOAD) {
        return;                                   /* not worth splitting */
    }
    rest        = (block_t*)((uint8_t*)payload(b) + size);
    rest->magic = BLOCK_MAGIC;
    rest->size  = b->size - size - HDR;
    rest->owner = NO_OWNER;
    rest->free  = 1;
    rest->prev  = b;
    rest->next  = b->next;
    if (b->next) {
        b->next->prev = rest;
    }
    b->next = rest;
    b->size = size;
}

/* Merge b with its successor (both must be free). */
static void merge_with_next(block_t* b) {
    block_t* n = b->next;
    b->size += HDR + n->size;
    b->next  = n->next;
    if (n->next) {
        n->next->prev = b;
    }
    n->magic = 0;                                 /* header is gone */
}

/* Mark b free and coalesce with neighbours. Returns the resulting block
 * (which may be b->prev if we merged backwards). */
static block_t* release_block(block_t* b) {
    b->free  = 1;
    b->owner = NO_OWNER;
    n_frees++;

    if (b->next && b->next->free) {
        merge_with_next(b);
    }
    if (b->prev && b->prev->free) {
        b = b->prev;
        merge_with_next(b);
    }
    return b;
}

/* Validate a user pointer and return its header, or NULL. */
static block_t* header_of(void* ptr) {
    block_t* b = (block_t*)ptr - 1;
    if ((uint32_t)b < heap_start || (uint32_t)ptr >= heap_end) {
        return NULL;
    }
    if (((uint32_t)ptr & (MEM_ALIGN - 1)) != 0 || b->magic != BLOCK_MAGIC) {
        return NULL;
    }
    return b;
}

/* ---------- allocation ---------- */

void* kmalloc_for(size_t size, int owner) {
    block_t *b, *best = NULL;
    intmask m;

    if (size == 0 || size > HEAP_SIZE) {
        n_failed++;
        return NULL;
    }
    size = align_up(size, MEM_ALIGN);
    if (size < MIN_PAYLOAD) {
        size = MIN_PAYLOAD;
    }

    m = disable();

    /* best fit: smallest free block that is large enough */
    for (b = heap_head; b; b = b->next) {
        if (b->free && b->size >= size) {
            if (best == NULL || b->size < best->size) {
                best = b;
                if (b->size == size) {
                    break;                        /* exact fit, stop */
                }
            }
        }
    }

    if (best == NULL) {
        n_failed++;
        restore(m);
        return NULL;                              /* out of memory */
    }

    split_block(best, size);
    best->free  = 0;
    best->owner = owner;
    n_allocs++;

    restore(m);
    return payload(best);
}

void* kmalloc(size_t size) {
    return kmalloc_for(size, getpid());
}

void* kcalloc(size_t count, size_t size) {
    void* p;
    if (count != 0 && size > HEAP_SIZE / count) {
        return NULL;                              /* overflow */
    }
    p = kmalloc(count * size);
    if (p) {
        memset(p, 0, count * size);
    }
    return p;
}

/* ---------- deallocation ---------- */

int kfree(void* ptr) {
    block_t* b;
    intmask m;

    if (ptr == NULL) {
        return 0;                                 /* like free(NULL) */
    }

    m = disable();
    b = header_of(ptr);
    if (b == NULL) {
        restore(m);
        kprintf("[heap] kfree: invalid pointer %p\n", ptr);
        return -1;
    }
    if (b->free) {
        restore(m);
        kprintf("[heap] kfree: double free of %p\n", ptr);
        return -1;
    }
    release_block(b);
    restore(m);
    return 0;
}

/* Called by the process manager when a process terminates. */
uint32_t mem_free_owner(int pid) {
    block_t* b;
    uint32_t count = 0;
    intmask  m = disable();

    b = heap_head;
    while (b) {
        if (!b->free && b->owner == pid) {
            b = release_block(b);                 /* may merge backwards */
            count++;
        }
        b = b->next;
    }
    restore(m);
    return count;
}

uint32_t mem_owned_bytes(int pid) {
    block_t* b;
    uint32_t bytes = 0;
    intmask  m = disable();
    for (b = heap_head; b; b = b->next) {
        if (!b->free && b->owner == pid) {
            bytes += b->size;
        }
    }
    restore(m);
    return bytes;
}

/* ---------- statistics ---------- */

void mem_get_stats(mem_stats_t* s) {
    block_t* b;
    intmask  m = disable();

    memset(s, 0, sizeof(*s));
    s->heap_start  = heap_start;
    s->heap_end    = heap_end;
    s->total_bytes = HEAP_SIZE;

    for (b = heap_head; b; b = b->next) {
        s->blocks++;
        if (b->free) {
            s->free_blocks++;
            s->free_bytes += b->size;
            if (b->size > s->largest_free) {
                s->largest_free = b->size;
            }
        } else {
            s->used_bytes += b->size;
        }
    }
    s->allocs = n_allocs;
    s->frees  = n_frees;
    s->failed = n_failed;
    if (s->free_bytes) {
        /* heap is 2 MB, so largest_free * 100 fits in 32 bits */
        s->fragmentation_pct = 100 - (s->largest_free * 100) / s->free_bytes;
    }
    restore(m);
}

void mem_dump(int max_lines) {
    mem_stats_t s;
    block_t* b;
    int line = 0;

    mem_get_stats(&s);
    kprintf("Heap %p - %p (%u KB), policy: best-fit + split + coalesce\n",
            (void*)s.heap_start, (void*)s.heap_end, s.total_bytes / 1024);
    kprintf("  used %u B | free %u B | largest free %u B | frag %u%%\n",
            s.used_bytes, s.free_bytes, s.largest_free, s.fragmentation_pct);
    kprintf("  blocks %u (free %u) | allocs %u frees %u failed %u\n",
            s.blocks, s.free_blocks, s.allocs, s.frees, s.failed);

    for (b = heap_head; b && line < max_lines; b = b->next, line++) {
        if (b->free) {
            kprintf("  %p  %8u B  FREE\n", payload(b), b->size);
        } else {
            kprintf("  %p  %8u B  used by pid %d\n", payload(b), b->size, b->owner);
        }
    }
    if (b) {
        kprintf("  ... (%u more blocks)\n", s.blocks - (uint32_t)line);
    }
}

/* ---------- self test ---------- */

#define CHECK(cond, msg)                                         \
    do {                                                         \
        if (cond) { kprintf("  [PASS] %s\n", msg); }             \
        else      { kprintf("  [FAIL] %s\n", msg); fails++; }    \
    } while (0)

int mem_selftest(void) {
    int fails = 0;
    uint8_t *a, *b, *c, *d;
    uint32_t i;
    mem_stats_t before, after;
    intmask m = disable();            /* keep other processes out of the way */

    kprintf("Heap allocator self-test\n");
    mem_get_stats(&before);

    a = kmalloc(100);
    b = kmalloc(200);
    c = kmalloc(300);
    CHECK(a && b && c, "allocate 100, 200, 300 bytes");
    CHECK(((uint32_t)a % MEM_ALIGN) == 0 && ((uint32_t)b % MEM_ALIGN) == 0,
          "payloads are 8-byte aligned");

    memset(a, 0xAA, 100);
    memset(b, 0xBB, 200);
    memset(c, 0xCC, 300);
    for (i = 0; i < 100 && a[i] == 0xAA; i++) {}
    CHECK(i == 100 && b[0] == 0xBB && c[299] == 0xCC, "blocks do not overlap");

    CHECK(kfree(b) == 0, "free middle block");
    d = kmalloc(150);
    CHECK(d == b, "best fit reuses the freed 200 B hole for 150 B");

    CHECK(kfree(a) == 0 && kfree(c) == 0 && kfree(d) == 0, "free everything");
    kprintf("  (next line is an expected error)\n");
    CHECK(kfree(a) == -1, "double free is rejected");

    mem_get_stats(&after);
    CHECK(after.largest_free == before.largest_free &&
          after.free_blocks == before.free_blocks,
          "coalescing restored the original free space");

    a = kcalloc(16, 4);
    for (i = 0; a && i < 64 && a[i] == 0; i++) {}
    CHECK(a && i == 64, "kcalloc returns zeroed memory");
    kfree(a);

    CHECK(kmalloc(HEAP_SIZE) == NULL, "oversized request fails cleanly");

    a = kmalloc_for(64, 77);
    b = kmalloc_for(64, 77);
    CHECK(mem_free_owner(77) == 2, "mem_free_owner reclaims a pid's blocks");

    restore(m);
    return fails;
}
