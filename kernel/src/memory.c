#include <stdint.h>
#include <stddef.h>
#include "memory.h"
#include "kernel.h"

#include <stdint.h>
#include <stddef.h>
#include "../include/memory.h"
#include "memory.h"
#include "kernel.h"

#ifndef HEAP_DEFAULT
#define HEAP_DEFAULT 1024u
#endif

#ifndef HEAP_MIN
#define HEAP_MIN     256u
#endif

#ifndef HEAP_MAX
#define HEAP_MAX     (1024u * 1024u)
#endif

typedef struct block_meta {
    size_t size;        /* payload yang dialokasikan (sudah align-4) */
    struct block_meta *next;
    int    free;
    size_t requested;   /* byte yang benar-benar diminta kmalloc() */
} block_meta_t;

#define META_SIZE sizeof(block_meta_t)

static uint8_t heap_memory[HEAP_MAX] __attribute__((aligned(4)));
static block_meta_t *heap_start = NULL;
static size_t heap_capacity = HEAP_DEFAULT;

/* Pelacak byte payload yang diminta (1 char = 1 byte) */
static size_t tracked_payload_used = 0;

void memory_init(void) {
    heap_capacity = HEAP_DEFAULT;
    heap_start = (block_meta_t *)heap_memory;
    /* Ruang fisik memakai seluruh buffer heap_memory agar overhead metadata
       tidak mengurangi kuota payload logis (heap_capacity). */
    heap_start->size = HEAP_MAX - META_SIZE;
    heap_start->next = NULL;
    heap_start->free = 1;
    tracked_payload_used = 0;
    kprintf("[ OK ] Memory manager initialized (%u B default, maks %u B)\n",
            (unsigned)HEAP_DEFAULT, (unsigned)HEAP_MAX);
}

void *kmalloc(size_t size) {
    if (size == 0) return NULL;
    if (size > heap_capacity || tracked_payload_used > heap_capacity - size) {
        return NULL;
    }

    size_t alloc_size = (size + 3) & ~3;

    block_meta_t *current = heap_start;
    while (current) {
        if (current->free && current->size >= alloc_size) {
            if (current->size >= alloc_size + META_SIZE + 4) {
                block_meta_t *new_block = (block_meta_t *)((uint8_t *)current + META_SIZE + alloc_size);
                new_block->size = current->size - alloc_size - META_SIZE;
                new_block->free = 1;
                new_block->next = current->next;

                current->size = alloc_size;
                current->next = new_block;
            }
            current->free = 0;
            current->requested = size;   /* dicatat agar kfree mengurangi angka yang sama */
            tracked_payload_used += size;
            return (void *)((uint8_t *)current + META_SIZE);
        }
        current = current->next;
    }
    return NULL;
}

void kfree(void *ptr) {
    if (!ptr) return;

    block_meta_t *block = (block_meta_t *)((uint8_t *)ptr - META_SIZE);
    block->free = 1;

    if (tracked_payload_used >= block->requested) {
        tracked_payload_used -= block->requested;
    } else {
        tracked_payload_used = 0;
    }

    block_meta_t *current = heap_start;
    while (current && current->next) {
        if (current->free && current->next->free) {
            current->size += META_SIZE + current->next->size;
            current->next = current->next->next;
        } else {
            current = current->next;
        }
    }
}

size_t memory_get_free(void) {
    if (tracked_payload_used >= heap_capacity) return 0;
    return heap_capacity - tracked_payload_used;
}

size_t memory_get_used(void) {
    return tracked_payload_used;
}

size_t memory_get_capacity(void) {
    return heap_capacity;
}

int memory_set_capacity(size_t new_capacity) {
    if (new_capacity < HEAP_MIN || new_capacity > HEAP_MAX) return -1;
    new_capacity = (new_capacity + 3u) & ~(size_t)3u;
    if (new_capacity < tracked_payload_used) return -1;
    heap_capacity = new_capacity;
    return 0;
}