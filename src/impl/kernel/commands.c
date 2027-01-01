#include "commands.h"
#include "disk.h"
#include "fs.h"
#include "keyboard.h"
#include "memory.h"
#include "panic.h"
#include "power.h"
#include "print.h"
#include "program.h"
#include "shell.h"
#include "store.h"
#include "string.h"
#include "task.h"
#include "timer.h"

// ---- Helpers ----------------------------------------------------------------

static int usage(const char *name) {
    const struct command *command = command_find(name);
    print_error("usage: %s %s\n", command->name, command->arguments);
    return 1;
}

static int check(const char *path, enum fs_status status) {
    if (status != FS_OK) {
        print_error("%s: %s\n", path, fs_error(status));
        return 1;
    }
    return 0;
}

// Takes "-x" off the arguments if it is there
static bool take_flag(int *argc, char **argv, const char *flag) {
    for (int i = 1; i < *argc; i++) {
        if (str_equal(argv[i], flag)) {
            for (; i < *argc; i++) {
                argv[i] = argv[i + 1];
            }
            (*argc)--;
            return true;
        }
    }
    return false;
}

static bool is_directory(const char *path) {
    struct fs_info info;
    return fs_get(path, &info) == FS_OK && info.directory;
}

static const char *last_part(const char *path) {
    const char *last = path;
    for (; *path; path++) {
        if (path[0] == '/' && path[1] && path[1] != '/') {
            last = path + 1;
        }
    }
    return last;
}

// Appends "/name". Returns the old length, to undo it, or -1 if it won't fit.
static int path_push(char *path, const char *name) {
    size_t length = str_len(path);
    bool slash = length > 0 && path[length - 1] != '/';

    if (length + slash + str_len(name) >= FS_PATH_MAX) {
        return -1;
    }
    str_format(path + length, FS_PATH_MAX - length, "%s%s", slash ? "/" : "", name);
    return length;
}

// Calls visit() for everything below a directory. `path` is used as scratch.
static void visit_all(char *path, void (*visit)(const char*, const struct fs_info*, void*), void *context) {
    struct fs_info info;

    for (size_t i = 0; fs_list(path, i, &info) == FS_OK; i++) {
        int length = path_push(path, info.name);
        if (length < 0) {
            continue;
        }
        visit(path, &info, context);
        if (info.directory) {
            visit_all(path, visit, context);
        }
        path[length] = '\0';
    }
}

// Reads a file, or what was piped in if there is no file name
static bool read_input(const char *command, const char *path, struct buffer *result) {
    struct buffer *input = task_current()->input;

    if (path) {
        return check(path, fs_read(path, result)) == 0;
    }
    if (!input) {
        usage(command);
        return false;
    }
    buffer_append(result, input->data, input->length);
    return !result->failed;
}

static void print_bytes(const char *data, size_t length) {
    for (size_t i = 0; i < length; i++) {
        print_char(data[i]);
    }
}

static void print_uptime(void) {
    uint64_t seconds = timer_ticks() / TIMER_HZ;
    print_fmt("%lu:%02lu:%02lu", seconds / 3600, seconds / 60 % 60, seconds % 60);
}

// ---- Files ------------------------------------------------------------------

static int run_ls(int argc, char **argv) {
    bool details = take_flag(&argc, argv, "-l");
    const char *path = argc > 1 ? argv[1] : ".";
    struct fs_info info;

    if (argc > 2) {
        return usage("ls");
    }

    enum fs_status status = fs_get(path, &info);
    if (status != FS_OK) {
        return check(path, status);
    }
    if (!info.directory) {
        print_fmt("%s\n", path);
        return 0;
    }

    for (size_t i = 0; fs_list(path, i, &info) == FS_OK; i++) {
        if (details) {
            struct datetime time = fs_unpack_time(info.modified);
            print_fmt("%-4s %8zu  %d-%02d-%02d %02d:%02d  ", info.directory ? "dir" : "file", info.size,
                time.year, time.month, time.day, time.hour, time.minute);
        }
        if (info.directory) {
            print_color(PRINT_COLOR_LIGHT_RED, "%s/", info.name);
            print_char('\n');
        } else {
            print_fmt("%s\n", info.name);
        }
    }
    return 0;
}

static int run_cd(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "/home";
    char absolute[FS_PATH_MAX];

    if (argc > 2) {
        return usage("cd");
    }

    enum fs_status status = fs_absolute(path, absolute);
    if (status == FS_OK && !is_directory(absolute)) {
        status = FS_NOT_A_DIRECTORY;
    }
    if (status == FS_OK) {
        str_copy(task_current()->directory, absolute, FS_PATH_MAX);
    }
    return check(path, status);
}

static int run_pwd(int argc, char **argv) {
    (void) argc, (void) argv;
    print_fmt("%s\n", task_current()->directory);
    return 0;
}

static int run_cat(int argc, char **argv) {
    int result = 0;

    for (int i = 1; i < argc || (i == 1 && argc == 1); i++) {
        struct buffer data = { 0 };

        if (read_input("cat", argc > 1 ? argv[i] : NULL, &data)) {
            print_bytes(data.data, data.length);
        } else {
            result = 1;
        }
        buffer_free(&data);
    }
    return result;
}

static int run_touch(int argc, char **argv) {
    int result = argc < 2 ? usage("touch") : 0;
    for (int i = 1; i < argc; i++) {
        result |= check(argv[i], fs_touch(argv[i]));
    }
    return result;
}

static int run_echo(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        print_fmt("%s%s", i > 1 ? " " : "", argv[i]);
    }
    print_char('\n');
    return 0;
}

static int run_mkdir(int argc, char **argv) {
    int result = argc < 2 ? usage("mkdir") : 0;
    for (int i = 1; i < argc; i++) {
        result |= check(argv[i], fs_create(argv[i], true));
    }
    return result;
}

static int run_rmdir(int argc, char **argv) {
    int result = argc < 2 ? usage("rmdir") : 0;
    for (int i = 1; i < argc; i++) {
        struct fs_info info;
        enum fs_status status = fs_get(argv[i], &info);

        if (status == FS_OK) {
            status = info.directory ? fs_remove(argv[i], false) : FS_NOT_A_DIRECTORY;
        }
        result |= check(argv[i], status);
    }
    return result;
}

static int run_rm(int argc, char **argv) {
    bool recursive = take_flag(&argc, argv, "-r");
    int result = argc < 2 ? usage("rm") : 0;

    for (int i = 1; i < argc; i++) {
        enum fs_status status = !recursive && is_directory(argv[i])
            ? FS_IS_A_DIRECTORY : fs_remove(argv[i], recursive);
        result |= check(argv[i], status);
    }
    return result;
}

// Copying or moving to an existing directory means into that directory
static bool target_path(const char *from, const char *to, char *result) {
    str_copy(result, to, FS_PATH_MAX);
    if (is_directory(to) && path_push(result, last_part(from)) < 0) {
        return check(to, FS_BAD_NAME) == 0;
    }
    return true;
}

static int copy(char *from, char *to) {
    struct fs_info info;
    enum fs_status status = fs_get(from, &info);
    int result = 0;

    if (status != FS_OK) {
        return check(from, status);
    }

    if (!info.directory) {
        struct buffer data = { 0 };
        status = fs_read(from, &data);
        if (status == FS_OK) {
            status = fs_write(to, data.data, data.length, false);
        }
        buffer_free(&data);
        return check(to, status);
    }

    status = fs_create(to, true);
    if (status != FS_OK && !(status == FS_EXISTS && is_directory(to))) {
        return check(to, status);
    }

    for (size_t i = 0; fs_list(from, i, &info) == FS_OK; i++) {
        int from_length = path_push(from, info.name);
        int to_length = path_push(to, info.name);

        if (from_length >= 0 && to_length >= 0) {
            result |= copy(from, to);
        } else {
            result |= check(from, FS_TOO_DEEP);
        }
        if (from_length >= 0) {
            from[from_length] = '\0';
        }
        if (to_length >= 0) {
            to[to_length] = '\0';
        }
    }
    return result;
}

static int run_cp(int argc, char **argv) {
    bool recursive = take_flag(&argc, argv, "-r");
    char from[FS_PATH_MAX], to[FS_PATH_MAX], parent[FS_PATH_MAX];

    if (argc != 3) {
        return usage("cp");
    }
    if (check(argv[1], fs_absolute(argv[1], from)) || !target_path(from, argv[2], to)) {
        return 1;
    }
    if (is_directory(from) && !recursive) {
        print_error("%s: is a directory (use cp -r)\n", argv[1]);
        return 1;
    }

    // Find out where `to` really is, to refuse copying something onto or into
    // itself. It may not exist yet, but the directory it goes in has to.
    size_t name = str_len(to) - str_len(last_part(to));
    str_copy(parent, to, name + 1);
    if (check(argv[2], fs_absolute(name ? parent : ".", parent))) {
        return 1;
    }
    if (path_push(parent, last_part(to)) < 0) {
        return check(argv[2], FS_BAD_NAME);
    }
    size_t length = str_len(from);
    if (str_starts_with(parent, from) && (parent[length] == '/' || parent[length] == '\0' || length == 1)) {
        print_error("%s: can't be copied to itself\n", argv[1]);
        return 1;
    }

    return copy(from, to);
}

static int run_mv(int argc, char **argv) {
    char to[FS_PATH_MAX];

    if (argc != 3) {
        return usage("mv");
    }
    return !target_path(argv[1], argv[2], to) || check(argv[1], fs_move(argv[1], to));
}

static void find_visit(const char *path, const struct fs_info *info, void *part) {
    if (!part || str_contains(info->name, str_len(info->name), part)) {
        print_fmt("%s\n", path);
    }
}

static int run_find(int argc, char **argv) {
    char path[FS_PATH_MAX];

    if (argc > 3) {
        return usage("find");
    }
    str_copy(path, argc > 1 ? argv[1] : ".", FS_PATH_MAX);
    if (!is_directory(path)) {
        struct fs_info info;
        enum fs_status status = fs_get(path, &info);
        return check(path, status == FS_OK ? FS_NOT_A_DIRECTORY : status);
    }
    visit_all(path, find_visit, argc > 2 ? argv[2] : NULL);
    return 0;
}

static void du_visit(const char *path, const struct fs_info *info, void *total) {
    (void) path;
    *(size_t*) total += info->directory ? 0 : info->size;
}

static int run_du(int argc, char **argv) {
    const char *start = argc > 1 ? argv[1] : ".";
    struct fs_info info;
    size_t total = 0;

    if (argc > 2) {
        return usage("du");
    }
    if (check(start, fs_get(start, &info))) {
        return 1;
    }

    if (!info.directory) {
        print_fmt("%8zu  %s\n", info.size, start);
        return 0;
    }

    for (size_t i = 0; fs_list(start, i, &info) == FS_OK; i++) {
        char path[FS_PATH_MAX];
        size_t size = info.directory ? 0 : info.size;

        str_copy(path, start, FS_PATH_MAX);
        if (path_push(path, info.name) >= 0 && info.directory) {
            visit_all(path, du_visit, &size);
        }
        print_fmt("%8zu  %s%s\n", size, info.name, info.directory ? "/" : "");
        total += size;
    }
    print_fmt("%8zu  total\n", total);
    return 0;
}

static int run_df(int argc, char **argv) {
    (void) argc, (void) argv;
    size_t used = fs_size();
    uint64_t capacity = store_capacity();

    switch (store_state()) {
        case STORE_NO_DISK:
            print_fmt("%zu bytes of files, in memory only (no disk)\n", used);
            break;
        case STORE_NOT_OURS:
            print_fmt("%zu bytes of files, in memory only (the disk isn't a DarkOS disk)\n", used);
            break;
        case STORE_READY:
        case STORE_DAMAGED:
            print_fmt("%zu bytes of files, room for %lu KiB on the disk (%lu%% used)\n",
                used, capacity / 1024, used * 100 / capacity);
            break;
    }
    return 0;
}

static int run_sync(int argc, char **argv) {
    (void) argc, (void) argv;

    if (store_state() == STORE_NO_DISK) {
        print_error("sync: there is no disk\n");
        return 1;
    }
    if (store_state() == STORE_NOT_OURS) {
        print_error("sync: the disk isn't a DarkOS disk (see 'help mkfs')\n");
        return 1;
    }
    if (!store_sync()) {
        print_error("sync: couldn't save (disk full or broken?). The previous save is still there.\n");
        return 1;
    }
    print_str("Saved.\n");
    return 0;
}

static int run_mkfs(int argc, char **argv) {
    bool force = take_flag(&argc, argv, "--erase-disk");

    if (argc > 1) {
        return usage("mkfs");
    }
    if (store_state() == STORE_NO_DISK) {
        print_error("mkfs: there is no disk\n");
        return 1;
    }
    if (!force) {
        print_error("This erases everything on the disk. To go ahead, run: mkfs --erase-disk\n");
        return 1;
    }
    if (!store_format(true)) {
        print_error("mkfs: couldn't write to the disk\n");
        return 1;
    }
    print_str("Done. Run 'sync' to save your files to it.\n");
    return 0;
}

// ---- Text -------------------------------------------------------------------

static int run_grep(int argc, char **argv) {
    struct buffer data = { 0 };
    bool found = false;

    if (argc < 2 || argc > 3) {
        return usage("grep");
    }
    if (!read_input("grep", argc > 2 ? argv[2] : NULL, &data)) {
        return 1;
    }

    for (size_t start = 0; start < data.length;) {
        size_t end = start;
        while (end < data.length && data.data[end] != '\n') {
            end++;
        }
        if (str_contains(data.data + start, end - start, argv[1])) {
            print_bytes(data.data + start, end - start);
            print_char('\n');
            found = true;
        }
        start = end + 1;
    }

    buffer_free(&data);
    return !found;
}

static int run_wc(int argc, char **argv) {
    struct buffer data = { 0 };
    size_t lines = 0, words = 0;

    if (argc > 2) {
        return usage("wc");
    }
    if (!read_input("wc", argc > 1 ? argv[1] : NULL, &data)) {
        return 1;
    }

    for (size_t i = 0; i < data.length; i++) {
        bool space = data.data[i] <= ' ';
        bool space_before = i == 0 || data.data[i - 1] <= ' ';

        lines += data.data[i] == '\n';
        words += !space && space_before;
    }
    print_fmt("%zu lines, %zu words, %zu bytes\n", lines, words, data.length);
    buffer_free(&data);
    return 0;
}

// ---- System -----------------------------------------------------------------

static void cpu_name(char *name) { // 49 bytes
    uint32_t *part = (uint32_t*) name;
    uint32_t highest, b, c, d;

    str_copy(name, "unknown", 49);
    asm volatile ("cpuid" : "=a"(highest), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000000));
    if (highest < 0x80000004) {
        return;
    }

    for (uint32_t i = 0; i < 3; i++) {
        asm volatile ("cpuid" : "=a"(part[i * 4]), "=b"(part[i * 4 + 1]), "=c"(part[i * 4 + 2]),
            "=d"(part[i * 4 + 3]) : "a"(0x80000002 + i));
    }
    name[48] = '\0';
}

static void print_hostname(void) {
    struct buffer name = { 0 };
    if (fs_read("/etc/hostname", &name) == FS_OK && name.length > 0) {
        print_bytes(name.data, name.data[name.length - 1] == '\n' ? name.length - 1 : name.length);
    } else {
        print_str("darkos");
    }
    print_char('\n');
    buffer_free(&name);
}

void print_system_information(void) {
    static const char *const disk_states[] = {
        [STORE_NO_DISK] = "none, files are lost when you turn it off",
        [STORE_NOT_OURS] = "not a DarkOS disk, left alone",
        [STORE_READY] = "ready",
        [STORE_DAMAGED] = "the saved files are damaged and were not loaded",
    };
    char cpu[49] __attribute__((aligned(4)));
    size_t total = pages_total() * PAGE_SIZE;

    cpu_name(cpu);
    print_str("System Information:\n-------------------\nHostname: ");
    print_hostname();
    print_fmt("CPU:      %s\n", cpu);
    print_fmt("Memory:   %zu MiB total, %zu MiB free\n", total >> 20,
        (total - pages_used() * PAGE_SIZE) >> 20);
    print_fmt("Disk:     ");
    if (disk_sectors()) {
        print_fmt("%u MiB, ", disk_sectors() / 2048);
    }
    print_fmt("%s\n", disk_states[store_state()]);
    print_fmt("Files:    %zu bytes\n", fs_size());
}

static int run_sysinfo(int argc, char **argv) {
    (void) argc, (void) argv;
    print_system_information();
    print_str("Uptime:   ");
    print_uptime();
    print_char('\n');
    return 0;
}

static int run_free(int argc, char **argv) {
    (void) argc, (void) argv;
    size_t total = pages_total() * PAGE_SIZE / 1024;
    size_t used = pages_used() * PAGE_SIZE / 1024;

    print_fmt("Total  %8zu KiB\nUsed   %8zu KiB\nFree   %8zu KiB\n", total, used, total - used);
    print_fmt("Heap   %8zu KiB of the used part\n", heap_used() / 1024);
    return 0;
}

static int run_date(int argc, char **argv) {
    (void) argc, (void) argv;
    struct datetime now = clock_now();
    print_fmt("%d-%02d-%02d %02d:%02d:%02d\n", now.year, now.month, now.day, now.hour, now.minute, now.second);
    return 0;
}

static int run_uptime(int argc, char **argv) {
    (void) argc, (void) argv;
    print_uptime();
    print_char('\n');
    return 0;
}

static int run_hostname(int argc, char **argv) {
    if (argc > 2) {
        return usage("hostname");
    }
    if (argc == 2) {
        char line[FS_NAME_MAX + 1];
        str_format(line, sizeof(line), "%s\n", argv[1]);
        return check("/etc/hostname", fs_write("/etc/hostname", line, str_len(line), false));
    }
    print_hostname();
    return 0;
}

static int run_whoami(int argc, char **argv) {
    (void) argc, (void) argv;
    print_str("root (DarkOS only has one user)\n");
    return 0;
}

static int run_clear(int argc, char **argv) {
    (void) argc, (void) argv;
    print_clear();
    return 0;
}

static int run_history(int argc, char **argv) {
    (void) argc, (void) argv;
    const char *line;
    for (int i = 0; (line = shell_history(i)); i++) {
        print_fmt("%3d  %s\n", i + 1, line);
    }
    return 0;
}

static void save_before_leaving(void) {
    if (store_state() == STORE_READY) {
        print_str(store_sync() ? "Files saved.\n" : "Could not save files!\n");
    }
}

static int run_reboot(int argc, char **argv) {
    (void) argc, (void) argv;
    save_before_leaving();
    power_restart();
}

static int run_shutdown(int argc, char **argv) {
    (void) argc, (void) argv;
    save_before_leaving();
    power_off();
    print_str("It is now safe to turn off your computer.\n");
    return 0;
}

static int run_crash(int argc, char **argv) {
    if (argc == 2 && str_equal(argv[1], "null")) {
        *(volatile int*) 0 = 1;
    } else if (argc == 2 && str_equal(argv[1], "divide")) {
        asm volatile ("div %%cl" : : "a"(1), "c"(0));
    } else if (argc == 2 && str_equal(argv[1], "stack")) {
        volatile char big[2048];
        big[0] = argc;
        return run_crash(argc, argv) + big[0]; // never stops
    } else if (argc == 2 && str_equal(argv[1], "heap")) {
        void *block = kmalloc(16);
        kfree(block);
        kfree(block);
    }
    return usage("crash");
}

static int run_selftest(int argc, char **argv) {
    (void) argc, (void) argv;
    return selftest_run();
}

// ---- Tasks ------------------------------------------------------------------

static const char *state_name(enum task_state state) {
    switch (state) {
        case TASK_READY: return "ready";
        case TASK_RUNNING: return "running";
        case TASK_SLEEPING: return "sleeping";
        case TASK_BLOCKED: return "waiting";
        default: return "?";
    }
}

static int run_ps(int argc, char **argv) {
    (void) argc, (void) argv;
    struct task task;

    print_str(" ID  STATE     CPU TIME  NAME\n");
    for (int id = -1; task_next(id, &task); id = task.id) {
        print_fmt("%3d  %-8s  %4lu.%02lus  %s\n", task.id, state_name(task.state),
            task.ticks / TIMER_HZ, task.ticks % TIMER_HZ * 100 / TIMER_HZ, task.name);
    }
    return 0;
}

static void put_text(int row, const char *text, uint8_t color) {
    for (int col = 0; col < SCREEN_COLS; col++) {
        screen_put(row, col, *text ? *text : ' ', color);
        text += *text != '\0';
    }
}

static int run_top(int argc, char **argv) {
    (void) argc, (void) argv;
    struct { int id; uint64_t ticks; } before[MAX_TASKS] = { 0 };
    uint64_t last = timer_ticks();
    int count = 0;

    screen_begin();
    put_text(0, " ID  STATE      CPU  NAME", PRINT_COLOR_WHITE);
    put_text(SCREEN_ROWS - 1, "Press q to go back", PRINT_COLOR_DARK_GRAY);

    while (true) {
        uint64_t now = timer_ticks();
        uint64_t elapsed = now > last ? now - last : 1;
        struct task task;
        int row = 1, new_count = 0;

        struct { int id; uint64_t ticks; } current[MAX_TASKS];
        for (int id = -1; task_next(id, &task) && new_count < MAX_TASKS; id = task.id) {
            uint64_t ticks = task.ticks;
            for (int i = 0; i < count; i++) {
                if (before[i].id == task.id) {
                    ticks -= before[i].ticks;
                }
            }
            current[new_count].id = task.id;
            current[new_count++].ticks = task.ticks;

            if (row < SCREEN_ROWS - 2) {
                char line[SCREEN_COLS + 1];
                uint64_t percent = ticks * 100 / elapsed;
                str_format(line, sizeof(line), "%3d  %-8s  %3lu%%  %s", task.id, state_name(task.state),
                    percent > 100 ? 100 : percent, task.name);
                put_text(row++, line, percent >= 50 && task.id != 0 ? PRINT_COLOR_LIGHT_RED : PRINT_COLOR_LIGHT_GRAY);
            }
        }
        while (row < SCREEN_ROWS - 1) {
            put_text(row++, "", PRINT_COLOR_LIGHT_GRAY);
        }
        memcpy(before, current, sizeof(before));
        count = new_count;
        last = now;

        for (int i = 0; i < 20; i++) {
            int key = keyboard_try_read();
            if (key == 'q' || key == KEY_ESCAPE) {
                screen_end();
                return 0;
            }
            task_sleep(50);
        }
    }
}

static int run_kill(int argc, char **argv) {
    int id;

    if (argc != 2 || !str_to_int(argv[1], &id)) {
        return usage("kill");
    }
    if (!task_kill(id)) {
        print_error("kill: there is no task %d, or DarkOS can't run without it\n", id);
        return 1;
    }
    return 0;
}

static int run_sleep(int argc, char **argv) {
    int seconds;

    if (argc != 2 || !str_to_int(argv[1], &seconds) || seconds > 1000000) {
        return usage("sleep");
    }
    task_sleep(seconds * 1000);
    return 0;
}

static int run_spin(int argc, char **argv) {
    (void) argc, (void) argv;
    while (true) {
        asm volatile ("pause");
    }
    return 0;
}

static int run_help(int argc, char **argv);

// Programs are in /bin, unless you say where
static void program_path(const char *name, char *path) {
    bool has_slash = str_contains(name, str_len(name), "/");
    str_format(path, FS_PATH_MAX, "%s%s", has_slash ? "" : "/bin/", name);
}

static int run_program(int argc, char **argv) {
    char path[FS_PATH_MAX];
    program_path(argv[0], path);
    return program_run(path, argc, argv);
}

// ---- The list ---------------------------------------------------------------

static const struct command file_commands[] = {
    { "ls", "[-l] [directory]", "List files", run_ls, false, false },
    { "cd", "[directory]", "Go to a directory, or /home", run_cd, true, false },
    { "pwd", "", "Show which directory you are in", run_pwd, false, false },
    { "cat", "<file>...", "Show files, or what is piped in", run_cat, false, false },
    { "echo", "[text]...", "Print text. Use > or >> to put it in a file", run_echo, false, false },
    { "touch", "<file>...", "Create empty files, or update their time", run_touch, false, false },
    { "mkdir", "<directory>...", "Create directories", run_mkdir, false, false },
    { "rmdir", "<directory>...", "Remove empty directories", run_rmdir, false, false },
    { "rm", "[-r] <path>...", "Remove files, or directories with -r", run_rm, false, false },
    { "cp", "[-r] <from> <to>", "Copy a file, or a directory with -r", run_cp, false, false },
    { "mv", "<from> <to>", "Move or rename", run_mv, false, false },
    { "find", "[directory] [part of name]", "List everything below a directory", run_find, false, false },
    { "grep", "<text> [file]", "Show lines containing text", run_grep, false, false },
    { "wc", "[file]", "Count lines, words and bytes", run_wc, false, false },
    { 0 },
};

static const struct command disk_commands[] = {
    { "df", "", "Show how much space files use", run_df, false, false },
    { "du", "[path]", "Show the size of everything in a directory", run_du, false, false },
    { "sync", "", "Save all files to the disk", run_sync, false, false },
    { "mkfs", "--erase-disk", "Set up a disk for DarkOS, erasing it", run_mkfs, false, false },
    { 0 },
};

static const struct command system_commands[] = {
    { "sysinfo", "", "Show what this machine is", run_sysinfo, false, false },
    { "free", "", "Show memory use", run_free, false, false },
    { "date", "", "Show the date and time", run_date, false, false },
    { "uptime", "", "Show how long DarkOS has been running", run_uptime, false, false },
    { "hostname", "[new name]", "Show or change the name of this machine", run_hostname, false, false },
    { "whoami", "", "Show who you are", run_whoami, false, false },
    { "reboot", "", "Save files and restart", run_reboot, false, false },
    { "shutdown", "", "Save files and turn off", run_shutdown, false, false },
    { "exit", "", "Same as shutdown", run_shutdown, false, false },
    { 0 },
};

static const struct command task_commands[] = {
    { "ps", "", "List running tasks", run_ps, false, false },
    { "top", "", "Watch what is using the CPU", run_top, false, true },
    { "kill", "<id>", "Stop a task", run_kill, false, false },
    { "sleep", "<seconds>", "Wait", run_sleep, false, false },
    { "spin", "", "Keep the CPU busy. Try 'spin &' and then 'top'", run_spin, false, false },
    { 0 },
};

static const struct command other_commands[] = {
    { "help", "[command]", "Show this, or how to use a command", run_help, false, false },
    { "clear", "", "Clear the screen", run_clear, false, false },
    { "history", "", "Show what you typed before", run_history, false, false },
    { "selftest", "", "Check that the kernel works", run_selftest, false, false },
    { "crash", "null|divide|stack|heap", "Crash on purpose, to see the crash screen", run_crash, false, false },
    { 0 },
};

// These are separate programs, see src/programs/. They are listed here so that
// help and Tab know them. Anything else in /bin works too.
static const struct command program_commands[] = {
    { "edit", "<file>", "Change a text file, or write a new one", run_program, false, true },
    { "pong", "", "Play Pong", run_program, false, true },
    { "snake", "", "Play Snake", run_program, false, true },
    { "intruder", "[read|write|ask|freeze|inject|overflow]", "Try to get around the kernel, and get stopped",
        run_program, false, false },
    { 0 },
};

static const struct command any_program = { "program", "", "A program", run_program, false, false };

const struct command_group command_groups[] = {
    { "Files", file_commands },
    { "Disk", disk_commands },
    { "System", system_commands },
    { "Tasks", task_commands },
    { "Programs", program_commands },
    { "Other", other_commands },
    { 0 },
};

const struct command *command_find(const char *name) {
    for (const struct command_group *group = command_groups; group->name; group++) {
        for (const struct command *command = group->commands; command->name; command++) {
            if (str_equal(command->name, name)) {
                return command;
            }
        }
    }

    char path[FS_PATH_MAX];
    struct fs_info info;
    program_path(name, path);
    return fs_get(path, &info) == FS_OK && !info.directory ? &any_program : NULL;
}

static int run_help(int argc, char **argv) {
    if (argc > 1) {
        const struct command *command = command_find(argv[1]);
        if (!command) {
            print_error("help: there is no command called %s\n", argv[1]);
            return 1;
        }
        print_fmt("%s %s\n%s\n", command->name, command->arguments, command->help);
        return 0;
    }

    for (const struct command_group *group = command_groups; group->name; group++) {
        print_color(PRINT_COLOR_LIGHT_RED, "%-9s", group->name);
        for (const struct command *command = group->commands; command->name; command++) {
            print_fmt("%s ", command->name);
        }
        print_char('\n');
    }
    print_str(
        "\n"
        "help <command>    How to use a command\n"
        "a | b             Give the output of a to b\n"
        "a > file          Put the output of a in a file (>> adds to the end)\n"
        "a &               Run a in the background\n"
        "\n"
        "Tab completes names. Up and Down go through history. Page Up scrolls back.\n"
        "Ctrl+C stops a command.\n");
    return 0;
}
