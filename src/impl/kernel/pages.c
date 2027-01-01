#include "memory.h"
#include "string.h"
#include "task.h"

// The boot code maps the first 4 GiB. RAM above that is left unused.
#define MAX_PAGES (4ull * 1024 * 1024 * 1024 / PAGE_SIZE)
#define LOW_MEMORY 0x100000

extern char kernel_end[];

static uint64_t bitmap[MAX_PAGES / 64]; // a 1 means in use
static size_t total = 0;
static size_t used = 0;
static size_t search_from = 0; // everything below this is in use

static bool is_used(size_t page) {
    return bitmap[page / 64] >> (page % 64) & 1;
}

static void set_used(size_t page, bool value) {
    if (is_used(page) == value) {
        return;
    }

    bitmap[page / 64] ^= 1ull << (page % 64);
    if (value) {
        used++;
    } else {
        used--;
    }
}

static void reserve(uint64_t start, uint64_t size) {
    for (uint64_t page = start / PAGE_SIZE; page * PAGE_SIZE < start + size && page < MAX_PAGES; page++) {
        set_used(page, true);
    }
}

void pages_init(const struct multiboot_info *info) {
    const struct multiboot_memory_map *map = multiboot_find(info, MULTIBOOT_TAG_MEMORY_MAP);
    const struct multiboot_elf_sections *elf = multiboot_find(info, MULTIBOOT_TAG_ELF_SECTIONS);

    memset(bitmap, 0xFF, sizeof(bitmap));
    used = MAX_PAGES;

    // Free what the firmware says is RAM, rounded inwards to whole pages
    for (size_t i = 0; map && i < (map->tag.size - sizeof(*map)) / map->entry_size; i++) {
        if (map->entries[i].type != 1) {
            continue;
        }

        uint64_t start = (map->entries[i].base + PAGE_SIZE - 1) / PAGE_SIZE;
        uint64_t end = (map->entries[i].base + map->entries[i].length) / PAGE_SIZE;
        for (uint64_t page = start; page < end && page < MAX_PAGES; page++) {
            if (is_used(page)) {
                set_used(page, false);
                total++;
            }
        }
    }

    // Then take back the parts that already hold something
    reserve(0, LOW_MEMORY); // BIOS data and the screen
    reserve(LOW_MEMORY, (uint64_t) kernel_end - LOW_MEMORY);
    reserve((uint64_t) info, info->size);
    for (uint32_t i = 0; elf && i < elf->count; i++) {
        reserve(elf->sections[i].address, elf->sections[i].size);
    }

    const struct multiboot_module *module = NULL;
    while ((module = multiboot_next(info, MULTIBOOT_TAG_MODULE, module))) {
        reserve(module->start, module->end - module->start);
    }

    used -= MAX_PAGES - total; // don't count pages that were never RAM
}

void *pages_alloc(size_t count) {
    void *result = NULL;
    size_t run = 0;

    preempt_disable();
    while (search_from < MAX_PAGES && is_used(search_from)) {
        search_from++;
    }

    for (size_t page = search_from; page < MAX_PAGES && !result; page++) {
        run = is_used(page) ? 0 : run + 1;

        if (run == count) {
            size_t start = page + 1 - count;
            for (size_t i = start; i <= page; i++) {
                set_used(i, true);
            }
            result = (void*) (start * PAGE_SIZE);
        }
    }
    preempt_enable();

    return result;
}

void pages_free(void *address, size_t count) {
    size_t start = (size_t) address / PAGE_SIZE;

    preempt_disable();
    for (size_t i = start; i < start + count; i++) {
        set_used(i, false);
    }
    if (start < search_from) {
        search_from = start;
    }
    preempt_enable();
}

size_t pages_total(void) {
    return total;
}

size_t pages_used(void) {
    return used;
}
