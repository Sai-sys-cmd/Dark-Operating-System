#include "memory.h"
#include "panic.h"
#include "task.h"

// A list of blocks, where blocks that touch in memory are also neighbours in the
// list. Allocating takes the first free block that is big enough and splits off
// the rest. Freeing merges with free neighbours.

#define ALIGNMENT 16
#define GROW_PAGES 64
#define MAGIC_USED 0xDA4CA110
#define MAGIC_FREE 0xDA4CF4EE

struct block {
    size_t size; // not counting this header
    struct block *previous;
    struct block *next;
    uint32_t magic;
    int owner;
} __attribute__((aligned(ALIGNMENT)));

static struct block *heap_first = NULL;
static struct block *heap_last = NULL;
static size_t used = 0;

static bool touches_next(struct block *block) {
    return block->next && (char*) (block + 1) + block->size == (char*) block->next;
}

static void merge_with_next(struct block *block) {
    struct block *next = block->next;

    block->size += sizeof(struct block) + next->size;
    block->next = next->next;
    if (block->next) {
        block->next->previous = block;
    } else {
        heap_last = block;
    }
    next->magic = 0;
}

static struct block *grow(size_t size) {
    size_t pages = (size + sizeof(struct block) + PAGE_SIZE - 1) / PAGE_SIZE;
    if (pages < GROW_PAGES) {
        pages = GROW_PAGES;
    }

    struct block *block = pages_alloc(pages);
    if (!block) {
        return NULL;
    }

    *block = (struct block) {
        .size = pages * PAGE_SIZE - sizeof(struct block),
        .previous = heap_last,
        .magic = MAGIC_FREE,
    };
    if (heap_last) {
        heap_last->next = block;
    } else {
        heap_first = block;
    }
    heap_last = block;
    return block;
}

void *kmalloc(size_t size) {
    if (size > pages_total() * PAGE_SIZE) {
        return NULL;
    }
    size = (size + ALIGNMENT - 1) & ~(size_t) (ALIGNMENT - 1);

    preempt_disable();
    struct block *block = heap_first;
    while (block && (block->magic != MAGIC_FREE || block->size < size)) {
        block = block->next;
    }
    if (!block) {
        block = grow(size);
    }
    if (!block) {
        preempt_enable();
        return NULL;
    }

    if (block->size >= size + sizeof(struct block) + ALIGNMENT) {
        struct block *rest = (struct block*) ((char*) (block + 1) + size);

        *rest = (struct block) {
            .size = block->size - size - sizeof(struct block),
            .previous = block,
            .next = block->next,
            .magic = MAGIC_FREE,
        };
        if (rest->next) {
            rest->next->previous = rest;
        } else {
            heap_last = rest;
        }
        block->next = rest;
        block->size = size;
    }

    block->magic = MAGIC_USED;
    block->owner = task_current()->id;
    used += block->size;
    preempt_enable();
    return block + 1;
}

static struct block *block_of(void *pointer) {
    struct block *block = (struct block*) pointer - 1;

    if (block->magic != MAGIC_USED) {
        panic("kfree: not an allocated block (freed twice, or overwritten?)");
    }
    return block;
}

void kfree(void *pointer) {
    if (!pointer) {
        return;
    }

    preempt_disable();
    struct block *block = block_of(pointer);
    block->magic = MAGIC_FREE;
    used -= block->size;

    if (touches_next(block) && block->next->magic == MAGIC_FREE) {
        merge_with_next(block);
    }
    if (block->previous && touches_next(block->previous) && block->previous->magic == MAGIC_FREE) {
        merge_with_next(block->previous);
    }
    preempt_enable();
}

void heap_set_owner(void *pointer, int task_id) {
    if (pointer) {
        block_of(pointer)->owner = task_id;
    }
}

void heap_free_owned_by(int task_id) {
    preempt_disable();
    struct block *block = heap_first;

    while (block) {
        if (block->magic == MAGIC_USED && block->owner == task_id) {
            kfree(block + 1);
            block = heap_first; // merging may have changed the list around us
        } else {
            block = block->next;
        }
    }
    preempt_enable();
}

size_t heap_used(void) {
    return used;
}

bool heap_check(void) {
    bool healthy = true;
    size_t total = 0;

    preempt_disable();
    for (struct block *block = heap_first; block && healthy; block = block->next) {
        healthy = (block->magic == MAGIC_USED || block->magic == MAGIC_FREE)
            && (block->next ? block->next->previous == block : block == heap_last);
        total += block->magic == MAGIC_USED ? block->size : 0;
    }
    preempt_enable();

    return healthy && total == used;
}
