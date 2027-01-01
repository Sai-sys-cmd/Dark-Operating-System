#include <stdbool.h>
#include <stddef.h>
#include "multiboot.h"

const void *multiboot_next(const struct multiboot_info *info, uint32_t type, const void *previous) {
    const char *next = (const char*) (info + 1);

    while (true) {
        const struct multiboot_tag *tag = (const struct multiboot_tag*) next;

        if (tag->type == type && next > (const char*) previous) {
            return tag;
        }
        if (tag->type == MULTIBOOT_TAG_END) {
            return NULL;
        }
        next += (tag->size + 7) & ~7;
    }
}
