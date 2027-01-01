#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SECTOR_SIZE 512

// The first hard disk (primary IDE master).

void disk_init(void);
uint32_t disk_sectors(void); // 0 if there is no disk
bool disk_read(uint32_t sector, void *data, size_t count);
bool disk_write(uint32_t sector, const void *data, size_t count);
bool disk_flush(void); // makes the disk write out its own cache
