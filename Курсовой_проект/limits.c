#define _GNU_SOURCE
#include "allocator.h"
#include <stdio.h>
#include <sys/mman.h>
#define POOL (64u << 20)
int main(void) {
    void *mem = mmap(NULL, POOL, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    Allocator *f = fl_create(mem, POOL);
    size_t lo = 0, hi = POOL;
    while (lo < hi) { size_t m = (lo + hi + 1) / 2; void *p = fl_alloc(f, m);
        if (p) { fl_free(f, p); lo = m; } else hi = m - 1; }
    printf("first-fit: max single block = %zu B (%.4f MiB)\n", lo, lo / 1048576.0);
    Allocator *b = bd_create(mem, POOL);
    lo = 0; hi = POOL;
    while (lo < hi) { size_t m = (lo + hi + 1) / 2; void *p = bd_alloc(b, m);
        if (p) { bd_free(b, p); lo = m; } else hi = m - 1; }
    printf("buddy:     max single block = %zu B (%.4f MiB)\n", lo, lo / 1048576.0);
    return 0;
}