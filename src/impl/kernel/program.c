#include "program.h"
#include "fs.h"
#include "memory.h"
#include "print.h"
#include "string.h"
#include "task.h"
#include "timer.h"

#define STACK_SIZE (16 * PAGE_SIZE)
#define STACK_START (USER_END - STACK_SIZE)

#define ELF_EXECUTABLE 2
#define ELF_X86_64 62
#define SEGMENT_LOAD 1
#define SEGMENT_EXECUTE 1
#define SEGMENT_WRITE 2

struct elf_header {
    uint8_t magic[4];
    uint8_t bits; // 2 means 64
    uint8_t byte_order;
    uint8_t unused[10];
    uint16_t type;
    uint16_t machine;
    uint32_t version;
    uint64_t entry;
    uint64_t segments_offset;
    uint64_t sections_offset;
    uint32_t flags;
    uint16_t header_size;
    uint16_t segment_size;
    uint16_t segment_count;
};

// Part of the file, and where it goes in memory
struct elf_segment {
    uint32_t type;
    uint32_t flags;
    uint64_t offset;
    uint64_t address;
    uint64_t physical_address;
    uint64_t file_size;
    uint64_t memory_size; // anything past file_size starts out as zeros
    uint64_t alignment;
};

int user_enter(uint64_t entry, uint64_t stack, int argc, uint64_t argv, uint64_t *kernel_stack);
void user_leave(uint64_t kernel_stack, int status) __attribute__((noreturn));

// ---- Loading ----------------------------------------------------------------

static bool add_page(uint64_t space, uint64_t address, bool writable, bool executable, char **page) {
    *page = pages_alloc(1);
    if (!*page) {
        return false;
    }

    memset(*page, 0, PAGE_SIZE);
    if (!paging_map(space, address, *page, writable, executable)) {
        pages_free(*page, 1);
        return false;
    }
    return true;
}

static const char *load_segment(uint64_t space, const struct elf_segment *segment, const char *data, size_t length) {
    if (segment->offset > length || segment->file_size > length - segment->offset
        || segment->file_size > segment->memory_size) {
        return "the file is damaged";
    }
    if (segment->address < USER_START || segment->address >= STACK_START
        || segment->memory_size > STACK_START - segment->address) {
        return "it wants to be loaded where programs can't go";
    }

    uint64_t end = segment->address + segment->memory_size;
    uint64_t file_end = segment->address + segment->file_size;
    const char *source = data + segment->offset;

    for (uint64_t start = segment->address & ~(uint64_t) (PAGE_SIZE - 1); start < end; start += PAGE_SIZE) {
        char *page;
        if (!add_page(space, start, segment->flags & SEGMENT_WRITE, segment->flags & SEGMENT_EXECUTE, &page)) {
            return "not enough memory, or its parts overlap";
        }

        // The part of this page that comes from the file
        uint64_t from = start > segment->address ? start : segment->address;
        uint64_t to = start + PAGE_SIZE < file_end ? start + PAGE_SIZE : file_end;
        if (from < to) {
            memcpy(page + (from - start), source + (from - segment->address), to - from);
        }
    }
    return NULL;
}

const char *program_load(const char *data, size_t length, struct program *program) {
    struct elf_header header;

    if (length < sizeof(header)) {
        return "not a program";
    }
    memcpy(&header, data, sizeof(header));
    if (memcmp(header.magic, "\x7f" "ELF", 4) != 0 || header.bits != 2 || header.byte_order != 1
        || header.type != ELF_EXECUTABLE || header.machine != ELF_X86_64
        || header.segment_size != sizeof(struct elf_segment)) {
        return "not a program";
    }
    if (header.entry < USER_START || header.entry >= USER_END // going to an impossible address crashes the kernel
        || header.segments_offset > length
        || header.segment_count > (length - header.segments_offset) / sizeof(struct elf_segment)) {
        return "the file is damaged";
    }

    program->entry = header.entry;
    program->space = paging_create();
    if (!program->space) {
        return "out of memory";
    }

    const char *error = NULL;
    for (int i = 0; i < header.segment_count && !error; i++) {
        struct elf_segment segment;
        memcpy(&segment, data + header.segments_offset + i * sizeof(segment), sizeof(segment));
        if (segment.type == SEGMENT_LOAD) {
            error = load_segment(program->space, &segment, data, length);
        }
    }

    if (error) {
        paging_destroy(program->space);
    }
    return error;
}

// Creates the stack, with the arguments at the top. Returns where argv is, which
// is also where the stack starts, or 0 if there is no room.
static uint64_t create_stack(uint64_t space, int argc, char **argv) {
    char *page = NULL;

    for (uint64_t address = STACK_START; address < USER_END; address += PAGE_SIZE) {
        if (!add_page(space, address, true, false, &page)) {
            return 0;
        }
    }

    // `page` is the last one now. Fill it from the end: strings, then argv.
    uint64_t page_start = USER_END - PAGE_SIZE;
    size_t position = PAGE_SIZE;
    size_t array_size = (argc + 1) * sizeof(uint64_t);
    uint64_t pointers[argc + 1];

    for (int i = 0; i < argc; i++) {
        size_t size = str_len(argv[i]) + 1;
        if (size + array_size + 16 > position) {
            return 0;
        }
        position -= size;
        memcpy(page + position, argv[i], size);
        pointers[i] = page_start + position;
    }
    pointers[argc] = 0;

    position = (position - array_size) & ~(size_t) 15;
    memcpy(page + position, pointers, array_size);
    return page_start + position;
}

// ---- Running ----------------------------------------------------------------

int program_run(const char *path, int argc, char **argv) {
    struct task *task = task_current();
    struct buffer file = { 0 };
    struct program program;

    enum fs_status status = fs_read(path, &file);
    if (status != FS_OK) {
        print_error("%s: %s\n", path, fs_error(status));
        return 1;
    }

    // The address space is only attached to the task once it's complete, but
    // the task could be killed before that. Don't let that happen half way.
    preempt_disable();
    const char *error = program_load(file.data, file.length, &program);
    uint64_t stack = error ? 0 : create_stack(program.space, argc, argv);
    if (!error && !stack) {
        paging_destroy(program.space);
        error = "out of memory";
    }
    if (!error) {
        task->program = argv[0];
        task->space = program.space;
        paging_switch(program.space);
    }
    preempt_enable();
    buffer_free(&file);

    if (error) {
        print_error("%s: %s\n", argv[0], error);
        return 1;
    }

    int result = user_enter(program.entry, stack, argc, stack, &task->kernel_stack);

    preempt_disable();
    task->space = 0;
    paging_switch(0);
    paging_destroy(program.space);
    preempt_enable();

    if (task_is_foreground()) { // in case it ended without cleaning up
        speaker_off();
        screen_end();
    }
    return result;
}

void program_exit(int status) {
    interrupts_enable();
    user_leave(task_current()->kernel_stack, status);
}

void program_fault(struct registers *regs) {
    uint64_t address;
    asm volatile ("mov %%cr2, %0" : "=r"(address));

    if (task_is_foreground()) {
        screen_end();
    }

    if (regs->vector == 14) {
        print_error("%s: stopped, it tried to %s 0x%lx, which isn't its memory\n", task_current()->program,
            regs->error_code & 16 ? "run code at" : regs->error_code & 2 ? "write to" : "read from", address);
    } else if (regs->vector == 13) {
        print_error("%s: stopped, it did something only the kernel may do\n", task_current()->program);
    } else {
        print_error("%s: stopped, it crashed (exception %lu)\n", task_current()->program, regs->vector);
    }
    program_exit(-1);
}

void programs_install(const struct multiboot_info *info) {
    const struct multiboot_module *module = NULL;

    fs_create("/bin", true);
    while ((module = multiboot_next(info, MULTIBOOT_TAG_MODULE, module))) {
        char path[FS_PATH_MAX];
        const char *name = module->name;

        for (const char *c = name; *c; c++) {
            name = *c == '/' ? c + 1 : name;
        }
        str_format(path, sizeof(path), "/bin/%s", name);
        fs_write(path, (const void*) (uint64_t) module->start, module->end - module->start, false);
    }
}
