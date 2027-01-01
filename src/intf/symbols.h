#pragma once

#include <stdint.h>
#include "multiboot.h"

// Function names, from the symbol table GRUB loads along with the kernel.
void symbols_init(const struct multiboot_info *info);

// Returns NULL if the address isn't inside a kernel function
const char *symbols_find(uint64_t address, uint64_t *offset);
