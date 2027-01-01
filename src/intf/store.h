#pragma once

#include <stdbool.h>
#include <stdint.h>

// Keeps the file system on the hard disk.

enum store_state {
    STORE_NO_DISK,
    STORE_NOT_OURS, // a disk with something else on it, which we never touch
    STORE_READY,    // empty, or loaded
    STORE_DAMAGED,  // ours, but the saved files don't check out
};

void store_init(void);           // loads what was saved, if anything
bool store_sync(void);           // saves everything
bool store_format(bool force);   // takes over the disk, erasing what's on it
enum store_state store_state(void);
uint64_t store_capacity(void);   // bytes
