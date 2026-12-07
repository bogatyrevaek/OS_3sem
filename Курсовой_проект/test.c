#define _GNU_SOURCE
#include "allocator.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>

typedef struct { const char *name; Allocator *(*create)(void*,size_t);
                 void *(*alloc)(Allocator*,size_t); void (*fr)(Allocator*,void*); } Impl;
static uint64_t s = 88172645463325252ull;
static uint64_t rnd(void){ s^=s<<13; s^=s>>7; s^=s<<17; return s; }

static int run(const Impl *I) {
    size_t pool = 4u << 20;
    void *mem = mmap(NULL, pool, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
    Allocator *a = I->create(mem, pool);
    enum { S = 2000 };
    static void *p[S]; static size_t sz[S]; static unsigned char pat[S];
    memset(p,0,sizeof p);
    long errs = 0, fails = 0;
    for (int it = 0; it < 400000; it++) {
        int i = rnd() % S;
        if (p[i]) {
            for (size_t j = 0; j < sz[i]; j++) if (((unsigned char*)p[i])[j] != pat[i]) { errs++; break; }
            I->fr(a, p[i]); p[i] = NULL;
        } else {
            sz[i] = 1 + rnd() % (rnd()%4==0 ? 8000 : 300);
            p[i] = I->alloc(a, sz[i]);
            if (!p[i]) { fails++; continue; }
            if ((uintptr_t)p[i] % 16) errs++;
            pat[i] = (unsigned char)(rnd()); memset(p[i], pat[i], sz[i]);
        }
    }
    for (int i = 0; i < S; i++) if (p[i]) {
        for (size_t j = 0; j < sz[i]; j++) if (((unsigned char*)p[i])[j] != pat[i]) { errs++; break; }
        I->fr(a, p[i]);
    }

    size_t big = pool / 2 - 64;
    void *q = I->alloc(a, big);
    if (!q) errs++; else { memset(q, 1, big); I->fr(a, q); }
    printf("%-10s errors=%ld  (alloc failures under load: %ld)  -> %s\n",
           I->name, errs, fails, errs ? "FAIL" : "OK");
    return errs != 0;
}
int main(void) {
    Impl L = {"first-fit", fl_create, fl_alloc, fl_free};
    Impl B = {"buddy", bd_create, bd_alloc, bd_free};
    return run(&L) | run(&B);
}
