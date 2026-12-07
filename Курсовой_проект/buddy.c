#include "allocator.h"
#include <stdint.h>

#define HDR       16u
#define MIN_ORDER 5u
#define MAX_ORDER 64u

typedef struct Hdr { uint8_t order, free, top, pad[5]; uint64_t chunk_off; } Hdr;
typedef struct Node { Hdr h; struct Node *next, *prev; } Node;
struct Allocator { char *base; size_t size; Node *lists[MAX_ORDER]; };

static inline void push(Allocator *a, Node *n, unsigned k) {
    n->h.order = (uint8_t)k; n->h.free = 1;
    n->prev = NULL; n->next = a->lists[k];
    if (n->next) n->next->prev = n;
    a->lists[k] = n;
}
static inline void unlink_node(Allocator *a, Node *n) {
    if (n->prev) n->prev->next = n->next; else a->lists[n->h.order] = n->next;
    if (n->next) n->next->prev = n->prev;
}

Allocator *bd_create(void *mem, size_t n) {
    uintptr_t p = ((uintptr_t)mem + 31) & ~(uintptr_t)31;
    size_t lost = p - (uintptr_t)mem;
    size_t meta = (sizeof(Allocator) + 31) & ~(size_t)31;
    if (!mem || n < lost + meta + ((size_t)1 << MIN_ORDER)) return NULL;
    Allocator *a = (Allocator *)p;
    for (unsigned k = 0; k < MAX_ORDER; k++) a->lists[k] = NULL;
    a->base = (char *)p + meta;
    size_t rem = n - lost - meta, off = 0;
    a->size = rem;
    for (int k = MAX_ORDER - 1; k >= (int)MIN_ORDER; k--) {
        size_t sz = (size_t)1 << k;
        if (rem >= sz) {
            Node *b = (Node *)(a->base + off);
            b->h.top = (uint8_t)k; b->h.chunk_off = off;
            push(a, b, (unsigned)k);
            off += sz; rem -= sz;
        }
    }
    return a;
}

void *bd_alloc(Allocator *a, size_t size) {
    if (size > ((size_t)1 << 62)) return NULL;
    size_t need = size + HDR;
    unsigned k = MIN_ORDER;
    while (((size_t)1 << k) < need) k++;
    unsigned j = k;
    while (j < MAX_ORDER && !a->lists[j]) j++;
    if (j >= MAX_ORDER) return NULL;
    Node *n = a->lists[j];
    unlink_node(a, n);
    while (j > k) {
        j--;
        Node *bd = (Node *)((char *)n + ((size_t)1 << j));
        bd->h.top = n->h.top; bd->h.chunk_off = n->h.chunk_off;
        push(a, bd, j);
    }
    n->h.order = (uint8_t)k; n->h.free = 0;
    return (char *)n + HDR;
}

void bd_free(Allocator *a, void *p) {
    if (!p) return;
    Node *n = (Node *)((char *)p - HDR);
    unsigned k = n->h.order, top = n->h.top;
    uint64_t co = n->h.chunk_off;
    while (k < top) {
        uint64_t rel = (uint64_t)((char *)n - a->base) - co;
        Node *bd = (Node *)(a->base + co + (rel ^ ((uint64_t)1 << k)));
        if (!bd->h.free || bd->h.order != k) break;
        unlink_node(a, bd);
        if (bd < n) n = bd;
        k++;
    }
    push(a, n, k);
}