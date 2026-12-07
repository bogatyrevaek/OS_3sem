#include "allocator.h"
#include <stdint.h>

#define ALIGN  16u
#define HDR    16u
#define MINBLK 32u
#define USED   ((size_t)1)

typedef struct Blk { size_t size, prev_size; struct Blk *next, *prev; } Blk;
struct Allocator { char *base, *end; Blk *head; };

static inline size_t bsz(const Blk *b) { return b->size & ~USED; }
static inline int is_free(const Blk *b) { return !(b->size & USED); }
static inline Blk *next_blk(Allocator *a, Blk *b) {
    char *p = (char *)b + bsz(b);
    return p < a->end ? (Blk *)p : NULL;
}
static inline void push(Allocator *a, Blk *b) {
    b->prev = NULL; b->next = a->head;
    if (a->head) a->head->prev = b;
    a->head = b;
}
static inline void unlink_blk(Allocator *a, Blk *b) {
    if (b->prev) b->prev->next = b->next; else a->head = b->next;
    if (b->next) b->next->prev = b->prev;
}

Allocator *fl_create(void *mem, size_t n) {
    uintptr_t p = ((uintptr_t)mem + ALIGN - 1) & ~(uintptr_t)(ALIGN - 1);
    size_t lost = p - (uintptr_t)mem;
    if (!mem || n < lost + 64 + MINBLK) return NULL;
    n -= lost;
    Allocator *a = (Allocator *)p;
    a->base = (char *)p + 32;
    size_t usable = (n - 32) & ~(size_t)(ALIGN - 1);
    a->end = a->base + usable;
    Blk *b = (Blk *)a->base;
    b->size = usable; b->prev_size = 0;
    a->head = NULL; push(a, b);
    return a;
}

void *fl_alloc(Allocator *a, size_t size) {
    if (size == 0) size = 1;
    if (size > ((size_t)1 << 62)) return NULL;
    size_t need = ((size + ALIGN - 1) & ~(size_t)(ALIGN - 1)) + HDR;
    if (need < MINBLK) need = MINBLK;
    for (Blk *b = a->head; b; b = b->next) {
        if (bsz(b) < need) continue;
        unlink_blk(a, b);
        size_t rest = bsz(b) - need;
        if (rest >= MINBLK) {
            Blk *r = (Blk *)((char *)b + need);
            r->size = rest; r->prev_size = need;
            Blk *n = next_blk(a, r);
            if (n) n->prev_size = rest;
            b->size = need | USED;
            push(a, r);
        } else b->size |= USED;
        return (char *)b + HDR;
    }
    return NULL;
}

void fl_free(Allocator *a, void *p) {
    if (!p) return;
    Blk *b = (Blk *)((char *)p - HDR);
    b->size &= ~USED;
    Blk *n = next_blk(a, b);
    if (n && is_free(n)) { unlink_blk(a, n); b->size += bsz(n); }
    if (b->prev_size) {
        Blk *pr = (Blk *)((char *)b - b->prev_size);
        if (is_free(pr)) { unlink_blk(a, pr); pr->size += bsz(b); b = pr; }
    }
    n = next_blk(a, b);
    if (n) n->prev_size = bsz(b);
    push(a, b);
}