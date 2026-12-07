#define _GNU_SOURCE
#include "allocator.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>

typedef struct { const char *name; Allocator *(*create)(void*,size_t);
                 void *(*alloc)(Allocator*,size_t); void (*fr)(Allocator*,void*); } Impl;
static const Impl IMPL[2] = {
    {"first-fit", fl_create, fl_alloc, fl_free},
    {"buddy",     bd_create, bd_alloc, bd_free} };

#define POOL (64u << 20)
#define REPS 5
static volatile uintptr_t sink;

static uint64_t rs = 0x9E3779B97F4A7C15ull;
static inline uint64_t rnd(void){ rs^=rs<<13; rs^=rs>>7; rs^=rs<<17; return rs; }
static inline uint64_t now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000000ull + t.tv_nsec; }

enum { W_FIXED, W_SMALL, W_MIXED, W_LOG, W_POW2, NW };
static const char *WN[NW] = {"fixed 64 B","uniform 16..256","uniform 16..4096",
                             "log-uniform 16..32K","powers of 2 (16..4096)"};
static size_t gen(int w) {
    switch (w) {
    case W_FIXED: return 64;
    case W_SMALL: return 16 + rnd() % 241;
    case W_MIXED: return 16 + rnd() % 4081;
    case W_LOG:   { unsigned e = 4 + rnd() % 12; return ((size_t)1 << e) + rnd() % ((size_t)1 << e); }
    default:      return (size_t)1 << (4 + rnd() % 9);
    }
}
static double mean_size(int w) { double s = 0; for (int i = 0; i < 200000; i++) s += gen(w); return s/200000; }

static void shuffle(uint32_t *a, size_t n) {
    for (size_t i = 0; i < n; i++) a[i] = (uint32_t)i;
    for (size_t i = n - 1; i > 0; i--) { size_t j = rnd() % (i+1); uint32_t t=a[i]; a[i]=a[j]; a[j]=t; }
}
static int cmpd(const void *a, const void *b){ double x=*(double*)a,y=*(double*)b; return (x>y)-(x<y); }
static double median(double *v, int n){ qsort(v,n,sizeof(double),cmpd); return v[n/2]; }

static void test_util(void *pool) {
    printf("\n[1] Фактор использования: sum(запрошено)/размер пула до первого отказа alloc (пул 64 МиБ)\n");
    printf("%-24s %12s %12s\n", "workload", "first-fit", "buddy");
    for (int w = 0; w < NW; w++) {
        double u[2];
        for (int k = 0; k < 2; k++) {
            rs = 12345 + w;
            Allocator *a = IMPL[k].create(pool, POOL);
            size_t sum = 0;
            for (;;) { size_t s = gen(w); if (!IMPL[k].alloc(a, s)) break; sum += s; }
            u[k] = 100.0 * sum / POOL;
        }
        printf("%-24s %11.1f%% %11.1f%%\n", WN[w], u[0], u[1]);
    }
}

static void test_speed(void *pool) {
    printf("\n[2,3] Скорость, нс/операцию (медиана из %d, за вычетом пустого цикла); загрузка пула ~50%%\n", REPS);
    printf("%-24s | %-9s %9s %9s %9s\n", "workload", "alloc", "alloc", "free", "free");
    printf("%-24s | %-9s %9s %9s %9s\n", "", "", "(fresh)", "(random)", "(LIFO/seq)");
    for (int w = 0; w < NW; w++) {
        size_t N = (size_t)(0.5 * POOL / mean_size(w));
        size_t *sz = malloc(N*sizeof *sz); void **ptr = malloc(N*sizeof *ptr);
        uint32_t *perm = malloc(N*sizeof *perm);
        rs = 777 + w; for (size_t i = 0; i < N; i++) sz[i] = gen(w);
        shuffle(perm, N);

        double bA[REPS], bF[REPS];
        for (int r = 0; r < REPS; r++) {
            uint64_t t0 = now(); for (size_t i = 0; i < N; i++) { ptr[i] = (void*)(sz[i]); sink = (uintptr_t)ptr[i]; }
            uint64_t t1 = now(); for (size_t i = 0; i < N; i++) { sink = (uintptr_t)ptr[perm[i]]; }
            uint64_t t2 = now(); bA[r] = (double)(t1-t0)/N; bF[r] = (double)(t2-t1)/N; }
        double baseA = median(bA, REPS), baseF = median(bF, REPS);
        double res[2][3];
        for (int k = 0; k < 2; k++) {
            double ta[REPS], tfr[REPS], tfs[REPS];
            for (int r = 0; r < REPS; r++) {
                Allocator *a = IMPL[k].create(pool, POOL);
                uint64_t t0 = now();
                for (size_t i = 0; i < N; i++) ptr[i] = IMPL[k].alloc(a, sz[i]);
                uint64_t t1 = now();
                for (size_t i = 0; i < N; i++) IMPL[k].fr(a, ptr[perm[i]]);
                uint64_t t2 = now();
                ta[r] = (double)(t1-t0)/N - baseA; tfr[r] = (double)(t2-t1)/N - baseF;
                a = IMPL[k].create(pool, POOL);
                for (size_t i = 0; i < N; i++) ptr[i] = IMPL[k].alloc(a, sz[i]);
                t0 = now();
                for (size_t i = N; i-- > 0;) IMPL[k].fr(a, ptr[i]);
                t1 = now();
                tfs[r] = (double)(t1-t0)/N - baseA;
            }
            res[k][0] = median(ta,REPS); res[k][1] = median(tfr,REPS); res[k][2] = median(tfs,REPS);
        }
        for (int k = 0; k < 2; k++)
            printf("%-24s | %-9s %9.1f %9.1f %9.1f\n", k ? "" : WN[w], IMPL[k].name, res[k][0], res[k][1], res[k][2]);
        free(sz); free(ptr); free(perm);
    }
}

static void test_churn(void *pool, double load, int timed) {
    if (timed) printf("\n[4] Churn (случайные alloc/free по слотам), живой объём ~%.0f%% пула: нс/операцию (alloc+free вперемешку)\n", load*100);
    else printf("\n[5] Фрагментация: churn при загрузке %.0f%% пула — доля отказов alloc и итоговая заполненность\n", load*100);
    printf("%-24s | %-9s %10s %12s %10s\n", "workload", "", timed ? "ns/op" : "fail %", "", timed ? "" : "live/pool");
    enum { WARM = 1, M = 3000000 };
    for (int w = 0; w < NW; w++) {
        size_t S = (size_t)(2.0 * load * POOL / mean_size(w));
        size_t T = timed ? (size_t)S * 4 + M : (size_t)S * 2 + 400000;
        uint32_t *slot = malloc(T*sizeof *slot); size_t *sz = malloc(T*sizeof *sz);
        rs = 4242 + w;
        for (size_t i = 0; i < T; i++) { slot[i] = rnd() % S; sz[i] = gen(w); }

        void **ptr = calloc(S, sizeof *ptr); size_t *cur = calloc(S, sizeof *cur);
        size_t warm = timed ? S * 4 : S * 2;
        double res[2], fail[2], live[2];
        for (int k = 0; k < 2; k++) {
            double tt[REPS]; int reps = timed ? REPS : 1;
            for (int r = 0; r < reps; r++) {
                Allocator *a = IMPL[k].create(pool, POOL);
                memset(ptr, 0, S*sizeof *ptr);
                size_t nf = 0, na = 0, lv = 0;
                for (size_t i = 0; i < warm; i++) { uint32_t s = slot[i];
                    if (ptr[s]) { IMPL[k].fr(a, ptr[s]); ptr[s] = NULL; lv -= cur[s]; }
                    else { ptr[s] = IMPL[k].alloc(a, sz[i]); cur[s] = sz[i]; if (ptr[s]) lv += sz[i]; } }
                uint64_t t0 = now();
                for (size_t i = warm; i < T; i++) { uint32_t s = slot[i];
                    if (ptr[s]) { IMPL[k].fr(a, ptr[s]); ptr[s] = NULL; lv -= cur[s]; }
                    else { ptr[s] = IMPL[k].alloc(a, sz[i]); cur[s] = sz[i]; na++; if (!ptr[s]) nf++; else lv += sz[i]; } }
                uint64_t t1 = now();
                tt[r] = (double)(t1 - t0);
                fail[k] = 100.0 * nf / (na ? na : 1); live[k] = 100.0 * lv / POOL;
            }

            uint64_t b0 = now();
            for (size_t i = warm; i < T; i++) { uint32_t s = slot[i];
                if (ptr[s]) { ptr[s] = NULL; } else { ptr[s] = (void*)sz[i]; } }
            uint64_t b1 = now();
            double base = (double)(b1-b0);
            res[k] = (median(tt, reps) - base) / (double)(T - warm);
        }
        for (int k = 0; k < 2; k++) {
            if (timed) printf("%-24s | %-9s %10.1f\n", k ? "" : WN[w], IMPL[k].name, res[k]);
            else printf("%-24s | %-9s %9.2f%% %12s %9.1f%%\n", k ? "" : WN[w], IMPL[k].name, fail[k], "", live[k]);
        }
        free(slot); free(sz); free(ptr); free(cur);
    }
}

int main(int argc, char **argv) {
    int part = argc > 1 ? atoi(argv[1]) : 0; setvbuf(stdout, NULL, _IONBF, 0);
    void *pool = mmap(NULL, POOL, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_POPULATE, -1, 0);
    if (pool == MAP_FAILED) { perror("mmap"); return 1; }
    memset(pool, 0, POOL);
    if (!part || part==1) test_util(pool);
    if (!part || part==2) test_speed(pool);
    if (!part || part==3) test_churn(pool, 0.50, 1);
    if (!part || part==4) test_churn(pool, 0.70, 0);
    return 0;
}
