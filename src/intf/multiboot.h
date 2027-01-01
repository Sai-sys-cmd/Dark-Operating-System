#pragma once

#include <stdint.h>

// What GRUB tells the kernel: a list of tags, each aligned to 8 bytes.

enum {
    MULTIBOOT_TAG_END = 0,
    MULTIBOOT_TAG_MODULE = 3,
    MULTIBOOT_TAG_MEMORY_MAP = 6,
    MULTIBOOT_TAG_ELF_SECTIONS = 9,
};

struct multiboot_info {
    uint32_t size;
    uint32_t reserved;
};

struct multiboot_tag {
    uint32_t type;
    uint32_t size;
};

// A file GRUB loaded along with the kernel
struct multiboot_module {
    struct multiboot_tag tag;
    uint32_t start;
    uint32_t end;
    char name[];
};

struct multiboot_memory_map {
    struct multiboot_tag tag;
    uint32_t entry_size;
    uint32_t entry_version;
    struct {
        uint64_t base;
        uint64_t length;
        uint32_t type; // 1 means free to use
        uint32_t reserved;
    } entries[];
};

struct elf_section {
    uint32_t name;
    uint32_t type;
    uint64_t flags;
    uint64_t address;
    uint64_t offset;
    uint64_t size;
    uint32_t link;
    uint32_t info;
    uint64_t alignment;
    uint64_t entry_size;
} __attribute__((packed));

struct multiboot_elf_sections {
    struct multiboot_tag tag;
    uint32_t count;
    uint32_t entry_size;
    uint32_t names_index;
    struct elf_section sections[];
} __attribute__((packed));

// Returns the first tag of that type after `previous`, or NULL. Pass NULL as
// `previous` to start at the beginning.
const void *multiboot_next(const struct multiboot_info *info, uint32_t type, const void *previous);

static inline const void *multiboot_find(const struct multiboot_info *info, uint32_t type) {
    return multiboot_next(info, type, 0);
}
