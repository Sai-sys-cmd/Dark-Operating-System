#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "multiboot.h"

#define PAGE_SIZE 4096

// Pages (pages.c): hands out physical memory in 4 KiB pieces. All memory is
// identity mapped, so a physical address can be used as a pointer directly.
void pages_init(const struct multiboot_info *info);
void *pages_alloc(size_t count); // contiguous; NULL if there isn't room
void pages_free(void *address, size_t count);
size_t pages_total(void);
size_t pages_used(void);

// Paging (paging.c)
void paging_init(void);
bool paging_set_guard(void *page, bool guarded); // makes any access to it crash

// Each program has its own address space: the kernel, which it can't touch,
// plus its own pages between these two addresses.
#define USER_START 0x8000000000
#define USER_END (USER_START + 0x40000000)

uint64_t paging_create(void); // 0 if out of memory
bool paging_map(uint64_t space, uint64_t address, void *page, bool writable, bool executable);
void paging_destroy(uint64_t space); // frees all pages in it too
void paging_switch(uint64_t space);  // 0 is just the kernel

// Whether the running program may access all of this memory
bool paging_check(uint64_t address, size_t length, bool write);

// Heap (heap.c)
void *kmalloc(size_t size); // NULL if out of memory
void kfree(void *pointer);

// Blocks belong to the task that called kmalloc() and are freed when it ends,
// so killing a command never leaks memory. HEAP_KEEP makes a block permanent.
#define HEAP_KEEP -1
void heap_set_owner(void *pointer, int task_id);
void heap_free_owned_by(int task_id);
size_t heap_used(void);
bool heap_check(void); // walks the whole heap looking for damage
