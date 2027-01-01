#include "commands.h"
#include "fs.h"
#include "memory.h"
#include "print.h"
#include "program.h"
#include "string.h"
#include "task.h"
#include "timer.h"

// Checks the parts of the kernel that are hard to see from the outside. The
// rest is tested by typing commands: see tests/run.py.

static int failures;

static void expect(bool condition, const char *what) {
    if (!condition) {
        failures++;
        print_color(PRINT_COLOR_LIGHT_RED, "FAILED: %s\n", what);
    }
}

static void test_strings(void) {
    char text[32];

    str_format(text, sizeof(text), "%d|%5d|%-5d|%05d", -7, 42, 42, -42);
    expect(str_equal(text, "-7|   42|42   |-0042"), "formatting numbers");
    str_format(text, sizeof(text), "%x|%lx|%s|%c|%%", 0xBEEFu, 0x123456789ABCul, "hi", 'x');
    expect(str_equal(text, "beef|123456789abc|hi|x|%"), "formatting other things");
    str_format(text, 5, "too long");
    expect(str_equal(text, "too "), "cutting off text that doesn't fit");

    str_copy(text, "0123456789", sizeof(text));
    memmove(text + 2, text, 8);
    expect(str_equal(text, "0101234567"), "memmove to a higher address");
    memmove(text, text + 2, 8);
    expect(str_equal(text, "0123456767"), "memmove to a lower address");
}

static void test_heap(void) {
    enum { COUNT = 200 };
    uint8_t *blocks[COUNT];
    size_t before = heap_used();
    uint32_t random = 12345;

    for (int i = 0; i < COUNT; i++) {
        random = random * 1103515245 + 12345;
        size_t size = 1 + (random >> 16) % 3000;
        blocks[i] = kmalloc(size);
        expect(blocks[i] && (uint64_t) blocks[i] % 16 == 0, "allocating an aligned block");
        memset(blocks[i], i, size);
    }

    for (int i = 0; i < COUNT; i += 2) { // leave holes, then fill them
        kfree(blocks[i]);
        blocks[i] = kmalloc(64);
        memset(blocks[i], i, 64);
    }

    bool intact = true;
    for (int i = 0; i < COUNT; i++) {
        intact &= blocks[i][0] == (uint8_t) i;
        kfree(blocks[i]);
    }

    expect(intact, "blocks don't overlap");
    expect(heap_used() == before, "everything is freed again");
    expect(heap_check(), "the heap is consistent");
    expect(kmalloc(1ull << 60) == NULL, "refusing an impossible size");
}

static void test_pages(void) {
    size_t before = pages_used();
    char *one = pages_alloc(1);
    char *many = pages_alloc(10);

    expect(one && many && (many + 10 * PAGE_SIZE <= one || one + PAGE_SIZE <= many), "pages don't overlap");
    expect(pages_used() == before + 11, "counting used pages");
    pages_free(one, 1);
    pages_free(many, 10);
    expect(pages_used() == before, "counting freed pages");
    expect(pages_alloc(pages_total() + 1) == NULL, "refusing more pages than there are");
}

static void test_files(void) {
    static const char *const damaged[] = { "x", "\x01\x00\xFF\xFF____________", "\x05\x01\x01\x00\0\0\0\0\0\0\0\0a" };
    struct buffer saved = { 0 }, again = { 0 };
    char deep[FS_PATH_MAX] = "/tmp";

    fs_remove("/tmp/selftest", true);
    expect(fs_create("/tmp/selftest", true) == FS_OK, "creating a directory");
    expect(fs_write("/tmp/selftest/a", "one", 3, false) == FS_OK, "creating a file");
    expect(fs_write("/tmp/selftest/../selftest/./a", "two", 3, true) == FS_OK, "paths with . and ..");
    expect(fs_read("/tmp/selftest/a", &again) == FS_OK && again.length == 6
        && memcmp(again.data, "onetwo", 6) == 0, "reading back what was written");
    expect(fs_move("/tmp/selftest", "/tmp/selftest/inside") == FS_NOT_ALLOWED, "moving a directory into itself");
    expect(fs_remove("/tmp/selftest", false) == FS_NOT_EMPTY, "keeping a directory that isn't empty");
    expect(fs_remove("/", true) == FS_NOT_ALLOWED, "keeping the root");
    expect(fs_create("/tmp/this-name-is-much-too-long-to-be-allowed", false) == FS_BAD_NAME, "long names");

    enum fs_status status = FS_OK;
    int levels = 1;
    while (status == FS_OK && levels < 100) {
        str_copy(deep + str_len(deep), "/d", 3);
        status = fs_create(deep, true);
        levels += status == FS_OK;
    }
    expect(status == FS_TOO_DEEP && levels == FS_DEPTH_MAX, "limiting how deep directories go");
    fs_remove("/tmp/d", true);

    buffer_free(&again);
    fs_export(&saved);
    expect(fs_import(saved.data, saved.length), "loading what was saved");
    fs_export(&again);
    expect(saved.length == again.length && memcmp(saved.data, again.data, saved.length) == 0,
        "saving gives the same result after loading");
    expect(!fs_import(saved.data, saved.length - 1), "refusing files that were cut off");
    expect(!fs_import(damaged[0], 1) && !fs_import(damaged[1], 16) && !fs_import(damaged[2], 13),
        "refusing damaged files");

    buffer_free(&saved);
    buffer_free(&again);
    fs_remove("/tmp/selftest", true);
}

static volatile int counter;

static void count_forever(void *unused) {
    (void) unused;
    kmalloc(100000); // never freed here, so it has to be cleaned up for us
    while (true) {
        counter++;
    }
}

static void test_tasks(void) {
    uint64_t start = timer_ticks();
    task_sleep(100);
    uint64_t slept = timer_ticks() - start;
    expect(slept >= TIMER_HZ / 10 && slept < TIMER_HZ, "sleeping for the right time");

    task_cleanup();
    size_t heap_before = heap_used();
    counter = 0;
    int id = task_create("counter", count_forever, NULL);
    expect(id != 0, "starting a task");
    task_sleep(100);
    expect(counter > 0, "a task runs");

    // It never gives up the CPU, so getting here at all means it was preempted
    expect(task_kill(id), "stopping a task");
    task_wait(id);
    int stopped_at = counter;
    task_sleep(50);
    expect(counter == stopped_at, "a stopped task stays stopped");
    task_cleanup();
    expect(heap_used() == heap_before, "a stopped task's memory is freed");
    expect(!task_kill(0) && !task_kill(id), "refusing to stop what can't be stopped");
}

// Damages a program in every way that matters: one byte at a time
static void test_programs(void) {
    static const uint8_t values[] = { 0x00, 0x01, 0x7F, 0x80, 0xFF };
    struct buffer file = { 0 };
    struct program program;
    size_t before = pages_used();

    expect(fs_read("/bin/pong", &file) == FS_OK, "finding a program");
    expect(!program_load(file.data, file.length, &program), "loading a program");
    paging_destroy(program.space);
    expect(program_load(file.data, 10, &program) != NULL, "refusing a program that was cut off");
    expect(program_load("#!/bin/sh and some more, so that it's long enough to be a program", 65, &program) != NULL,
        "refusing something else");

    file.data[31] ^= 0x7F; // where it starts
    expect(program_load(file.data, file.length, &program) != NULL, "refusing to start at an impossible address");
    file.data[31] ^= 0x7F;

    for (size_t i = 0; i < 64 + 3 * 56 && i < file.length; i++) { // the ELF headers
        char original = file.data[i];
        for (size_t j = 0; j < sizeof(values); j++) {
            file.data[i] = values[j];
            if (!program_load(file.data, file.length, &program)) {
                paging_destroy(program.space);
            }
        }
        file.data[i] = original;
    }

    buffer_free(&file);
    expect(pages_used() <= before + 1, "damaged programs don't use up memory");
}

int selftest_run(void) {
    static const struct {
        const char *name;
        void (*run)(void);
    } tests[] = {
        { "strings", test_strings },
        { "heap", test_heap },
        { "pages", test_pages },
        { "files", test_files },
        { "tasks", test_tasks },
        { "programs", test_programs },
    };

    failures = 0;
    for (size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        int before = failures;
        tests[i].run();
        print_fmt("%-8s %s\n", tests[i].name, failures == before ? "ok" : "FAILED");
    }
    print_fmt("%s\n", failures ? "Something is broken." : "All tests passed.");
    return failures;
}
