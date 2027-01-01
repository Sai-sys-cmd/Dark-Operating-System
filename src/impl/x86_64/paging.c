#include "memory.h"
#include "string.h"
#include "task.h"

#define ENTRY_PRESENT (1ull << 0)
#define ENTRY_WRITABLE (1ull << 1)
#define ENTRY_USER (1ull << 2)
#define ENTRY_HUGE (1ull << 7)
#define ENTRY_NO_EXECUTE (1ull << 63)
#define ENTRY_ADDRESS 0x000FFFFFFFFFF000

#define MSR_EFER 0xC0000080
#define EFER_NO_EXECUTE (1 << 11)
#define CR0_WRITE_PROTECT (1 << 16)
#define CR0_NO_FLOATING_POINT (1 << 2)

static uint64_t kernel_space;
static uint64_t no_execute = 0; // ENTRY_NO_EXECUTE if the CPU supports it

static uint64_t *table_at(uint64_t entry) {
    return (uint64_t*) (entry & ENTRY_ADDRESS);
}

static uint64_t current_space(void) {
    uint64_t space;
    asm volatile ("mov %%cr3, %0" : "=r"(space));
    return space;
}

static void load_space(uint64_t space) {
    asm volatile ("mov %0, %%cr3" : : "r"(space) : "memory");
}

void paging_init(void) {
    uint32_t a = 0x80000001, b, c, d;
    uint64_t cr0;

    kernel_space = current_space();

    // Without the first, the kernel could write to read-only pages by mistake.
    // The second stops programs that use floating point registers, because
    // switching tasks doesn't save those.
    asm volatile ("mov %%cr0, %0" : "=r"(cr0));
    asm volatile ("mov %0, %%cr0" : : "r"(cr0 | CR0_WRITE_PROTECT | CR0_NO_FLOATING_POINT));

    asm volatile ("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    if (d & (1 << 20)) {
        asm volatile ("rdmsr" : "=a"(a), "=d"(d) : "c"(MSR_EFER));
        asm volatile ("wrmsr" : : "a"(a | EFER_NO_EXECUTE), "d"(d), "c"(MSR_EFER));
        no_execute = ENTRY_NO_EXECUTE;
    }
}

bool paging_set_guard(void *page, bool guarded) {
    uint64_t address = (uint64_t) page;

    preempt_disable();
    uint64_t *l3 = table_at(table_at(kernel_space)[address >> 39 & 511]);
    uint64_t *l2 = table_at(l3[address >> 30 & 511]);
    uint64_t *entry = &l2[address >> 21 & 511];

    if (*entry & ENTRY_HUGE) {
        // Split this 2 MiB page into 512 normal ones that map the same memory
        uint64_t *l1 = pages_alloc(1);
        if (!l1) {
            preempt_enable();
            return false;
        }

        uint64_t base = *entry & ~ENTRY_HUGE;
        for (uint64_t i = 0; i < 512; i++) {
            l1[i] = base + i * PAGE_SIZE;
        }
        *entry = (uint64_t) l1 | ENTRY_PRESENT | ENTRY_WRITABLE;
    }

    uint64_t *page_entry = &table_at(*entry)[address >> 12 & 511];
    if (guarded) {
        *page_entry &= ~ENTRY_PRESENT;
    } else {
        *page_entry |= ENTRY_PRESENT;
    }

    load_space(current_space()); // drop cached mappings
    preempt_enable();
    return true;
}

uint64_t paging_create(void) {
    uint64_t *l4 = pages_alloc(1);

    if (l4) {
        // All address spaces share the kernel's tables. Those entries don't
        // have ENTRY_USER, so the CPU won't let programs use them.
        memset(l4, 0, PAGE_SIZE);
        l4[0] = table_at(kernel_space)[0];
    }
    return (uint64_t) l4;
}

bool paging_map(uint64_t space, uint64_t address, void *page, bool writable, bool executable) {
    uint64_t *table = table_at(space);

    for (int shift = 39; shift > 12; shift -= 9) {
        uint64_t *entry = &table[address >> shift & 511];

        if (!(*entry & ENTRY_PRESENT)) {
            void *next = pages_alloc(1);
            if (!next) {
                return false;
            }
            memset(next, 0, PAGE_SIZE);
            *entry = (uint64_t) next | ENTRY_PRESENT | ENTRY_WRITABLE | ENTRY_USER;
        }
        table = table_at(*entry);
    }

    uint64_t *entry = &table[address >> 12 & 511];
    if (*entry & ENTRY_PRESENT) {
        return false;
    }
    *entry = (uint64_t) page | ENTRY_PRESENT | ENTRY_USER
        | (writable ? ENTRY_WRITABLE : 0) | (executable ? 0 : no_execute);
    return true;
}

static void free_tables(uint64_t *table, int level) {
    for (int i = 0; i < 512; i++) {
        if (table[i] & ENTRY_USER) { // leaves the kernel's tables alone
            if (level > 1) {
                free_tables(table_at(table[i]), level - 1);
            } else {
                pages_free(table_at(table[i]), 1);
            }
        }
    }
    pages_free(table, 1);
}

void paging_destroy(uint64_t space) {
    free_tables(table_at(space), 4);
}

void paging_switch(uint64_t space) {
    if (!space) {
        space = kernel_space;
    }
    if (space != current_space()) {
        load_space(space);
    }
}

bool paging_check(uint64_t address, size_t length, bool write) {
    if (address < USER_START || address >= USER_END || length > USER_END - address) {
        return false;
    }

    uint64_t needed = ENTRY_PRESENT | ENTRY_USER | (write ? ENTRY_WRITABLE : 0);
    for (uint64_t page = address / PAGE_SIZE; page * PAGE_SIZE < address + length; page++) {
        uint64_t *table = table_at(current_space());

        for (int shift = 27; shift >= 0; shift -= 9) {
            uint64_t entry = table[page >> shift & 511];
            if ((entry & needed) != needed) {
                return false;
            }
            table = table_at(entry);
        }
    }
    return true;
}
