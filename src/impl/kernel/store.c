#include "store.h"
#include "buffer.h"
#include "disk.h"
#include "fs.h"
#include "memory.h"
#include "string.h"
#include "task.h"

// Sector 0 is a header. The rest of the disk is split into two slots. Saving
// writes the slot that isn't in use and only then points the header at it, so
// losing power half way through leaves the previous save intact.

#define SIGNATURE "DARKFS01"
#define SIGNATURE_LENGTH 8

struct header {
    char signature[SIGNATURE_LENGTH];
    uint32_t slot;
    uint32_t length; // bytes saved, 0 if nothing was yet
    uint32_t checksum;
    uint8_t unused[SECTOR_SIZE - SIGNATURE_LENGTH - 12];
};

_Static_assert(sizeof(struct header) == SECTOR_SIZE, "the header has to fill a sector");

static enum store_state state = STORE_NO_DISK;
static struct header header;

static uint32_t slot_sectors(void) {
    return (disk_sectors() - 1) / 2;
}

static uint32_t slot_start(uint32_t slot) {
    return 1 + slot * slot_sectors();
}

static uint32_t sectors_for(size_t length) {
    return (length + SECTOR_SIZE - 1) / SECTOR_SIZE;
}

static uint32_t checksum(const char *data, size_t length) {
    uint32_t hash = 2166136261; // FNV-1a
    for (size_t i = 0; i < length; i++) {
        hash = (hash ^ (uint8_t) data[i]) * 16777619;
    }
    return hash;
}

static bool load(void) {
    uint32_t sectors = sectors_for(header.length);

    if (header.slot > 1 || sectors > slot_sectors()) {
        return false;
    }

    char *data = kmalloc((size_t) sectors * SECTOR_SIZE);
    bool success = data
        && disk_read(slot_start(header.slot), data, sectors)
        && checksum(data, header.length) == header.checksum
        && fs_import(data, header.length);
    kfree(data);
    return success;
}

void store_init(void) {
    if (disk_sectors() < 3 || !disk_read(0, &header, 1)) {
        return;
    }

    if (memcmp(header.signature, SIGNATURE, SIGNATURE_LENGTH) != 0) {
        state = STORE_NOT_OURS;
    } else if (header.length > 0 && !load()) {
        state = STORE_DAMAGED;
    } else {
        state = STORE_READY;
    }
}

bool store_sync(void) {
    if (state != STORE_READY && state != STORE_DAMAGED) {
        return false;
    }

    static const char zeros[SECTOR_SIZE];
    struct buffer data = { 0 };
    bool success = false;

    preempt_disable();
    fs_export(&data);
    size_t length = data.length;
    buffer_append(&data, zeros, SECTOR_SIZE - length % SECTOR_SIZE); // fill the last sector

    if (!data.failed && sectors_for(length) <= slot_sectors()) {
        struct header updated = header;
        updated.slot = header.length > 0 && header.slot == 0 ? 1 : 0;
        updated.length = length;
        updated.checksum = checksum(data.data, length);

        // The order matters: the files have to be on the disk first
        success = disk_write(slot_start(updated.slot), data.data, sectors_for(length))
            && disk_flush()
            && disk_write(0, &updated, 1)
            && disk_flush();

        if (success) {
            header = updated;
            state = STORE_READY;
        }
    }

    buffer_free(&data);
    preempt_enable();
    return success;
}

bool store_format(bool force) {
    if (state == STORE_NO_DISK || (state == STORE_NOT_OURS && !force)) {
        return false;
    }

    preempt_disable();
    header = (struct header) { 0 };
    memcpy(header.signature, SIGNATURE, SIGNATURE_LENGTH);
    bool success = disk_write(0, &header, 1) && disk_flush();
    if (success) {
        state = STORE_READY;
    }
    preempt_enable();
    return success;
}

enum store_state store_state(void) {
    return state;
}

uint64_t store_capacity(void) {
    return disk_sectors() < 3 ? 0 : (uint64_t) slot_sectors() * SECTOR_SIZE;
}
