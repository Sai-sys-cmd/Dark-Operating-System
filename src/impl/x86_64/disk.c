#include "disk.h"
#include "port.h"
#include "timer.h"

#define ATA_DATA 0x1F0
#define ATA_SECTOR_COUNT 0x1F2
#define ATA_LBA_LOW 0x1F3
#define ATA_LBA_MID 0x1F4
#define ATA_LBA_HIGH 0x1F5
#define ATA_DRIVE 0x1F6
#define ATA_STATUS 0x1F7
#define ATA_COMMAND 0x1F7
#define ATA_CONTROL 0x3F6

#define STATUS_ERROR 0x01
#define STATUS_DATA 0x08
#define STATUS_FAULT 0x20
#define STATUS_BUSY 0x80

#define COMMAND_READ 0x20
#define COMMAND_WRITE 0x30
#define COMMAND_FLUSH 0xE7
#define COMMAND_IDENTIFY 0xEC

#define TIMEOUT (5 * TIMER_HZ)

static uint32_t sectors = 0;

// Wait for the disk to finish, and to want data if `for_data` is set
static bool disk_wait(bool for_data) {
    uint64_t start = timer_ticks();

    for (int i = 0; i < 4; i++) {
        inb(ATA_CONTROL); // the status takes 400ns to become valid
    }

    while (timer_ticks() - start < TIMEOUT) {
        uint8_t status = inb(ATA_STATUS);

        if (status & STATUS_BUSY) {
            continue;
        }
        if (status & (STATUS_ERROR | STATUS_FAULT)) {
            return false;
        }
        if (!for_data || (status & STATUS_DATA)) {
            return true;
        }
    }

    return false;
}

static void disk_command(uint32_t sector, uint8_t command) {
    outb(ATA_DRIVE, 0xE0 | (sector >> 24 & 0x0F));
    outb(ATA_SECTOR_COUNT, 1);
    outb(ATA_LBA_LOW, sector);
    outb(ATA_LBA_MID, sector >> 8);
    outb(ATA_LBA_HIGH, sector >> 16);
    outb(ATA_COMMAND, command);
}

void disk_init(void) {
    uint16_t info[256];

    outb(ATA_CONTROL, 0x02); // we poll, so no interrupts
    outb(ATA_DRIVE, 0xA0);
    outb(ATA_SECTOR_COUNT, 0);
    outb(ATA_LBA_LOW, 0);
    outb(ATA_LBA_MID, 0);
    outb(ATA_LBA_HIGH, 0);
    outb(ATA_COMMAND, COMMAND_IDENTIFY);

    uint8_t status = inb(ATA_STATUS);
    if (status == 0 || status == 0xFF || !disk_wait(true)) {
        return; // nothing there, or a CD drive, which rejects this command
    }

    for (int i = 0; i < 256; i++) {
        info[i] = inw(ATA_DATA);
    }

    sectors = info[60] | (uint32_t) info[61] << 16;
}

uint32_t disk_sectors(void) {
    return sectors;
}

bool disk_read(uint32_t sector, void *data, size_t count) {
    uint16_t *words = data;

    for (size_t i = 0; i < count; i++) {
        if (sector + i >= sectors) {
            return false;
        }

        disk_command(sector + i, COMMAND_READ);
        if (!disk_wait(true)) {
            return false;
        }

        for (int j = 0; j < SECTOR_SIZE / 2; j++) {
            *words++ = inw(ATA_DATA);
        }
    }

    return true;
}

bool disk_write(uint32_t sector, const void *data, size_t count) {
    const uint16_t *words = data;

    for (size_t i = 0; i < count; i++) {
        if (sector + i >= sectors) {
            return false;
        }

        disk_command(sector + i, COMMAND_WRITE);
        if (!disk_wait(true)) {
            return false;
        }

        for (int j = 0; j < SECTOR_SIZE / 2; j++) {
            outw(ATA_DATA, *words++);
        }
        if (!disk_wait(false)) {
            return false;
        }
    }

    return true;
}

bool disk_flush(void) {
    outb(ATA_COMMAND, COMMAND_FLUSH);
    return disk_wait(false);
}
