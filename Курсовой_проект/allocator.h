#ifndef ALLOCATOR_H
#define ALLOCATOR_H
#include <stddef.h>

typedef struct Allocator Allocator;

Allocator *fl_create(void *realMemory, size_t memory_size);
void      *fl_alloc(Allocator *a, size_t block_size);
void       fl_free (Allocator *a, void *block);

Allocator *bd_create(void *realMemory, size_t memory_size);
void      *bd_alloc(Allocator *a, size_t block_size);
void       bd_free (Allocator *a, void *block);
#endif
