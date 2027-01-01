#include <stdbool.h>
#include <stddef.h>
#include "symbols.h"

#define SECTION_SYMBOLS 2
#define SYMBOL_FUNCTION 2
#define SYMBOL_NO_TYPE 0 // what nasm gives its labels

struct elf_symbol {
    uint32_t name;
    uint8_t info;
    uint8_t other;
    uint16_t section;
    uint64_t value;
    uint64_t size;
};

extern char kernel_end[];

static const struct elf_symbol *symbols = NULL;
static size_t symbol_count = 0;
static const char *names = NULL;

void symbols_init(const struct multiboot_info *info) {
    const struct multiboot_elf_sections *elf = multiboot_find(info, MULTIBOOT_TAG_ELF_SECTIONS);

    for (uint32_t i = 0; elf && i < elf->count; i++) {
        const struct elf_section *section = &elf->sections[i];

        if (section->type == SECTION_SYMBOLS && section->link < elf->count) {
            symbols = (const struct elf_symbol*) section->address;
            symbol_count = section->size / sizeof(struct elf_symbol);
            names = (const char*) elf->sections[section->link].address;
        }
    }
}

const char *symbols_find(uint64_t address, uint64_t *offset) {
    const struct elf_symbol *best = NULL;

    if (address >= (uint64_t) kernel_end) {
        return NULL;
    }

    for (size_t i = 0; i < symbol_count; i++) {
        uint8_t type = symbols[i].info & 0x0F;
        bool usable = symbols[i].section != 0 && (type == SYMBOL_FUNCTION || type == SYMBOL_NO_TYPE);

        if (usable && symbols[i].value <= address && (!best || symbols[i].value >= best->value)) {
            best = &symbols[i];
        }
    }

    if (!best) {
        return NULL;
    }
    *offset = address - best->value;
    return names + best->name;
}
