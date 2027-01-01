#include "shell.h"
#include "commands.h"
#include "fs.h"
#include "keyboard.h"
#include "memory.h"
#include "print.h"
#include "string.h"
#include "task.h"
#include "timer.h"

#define LINE_MAX 256
#define HISTORY_MAX 32
#define MAX_ARGS 32
#define MAX_STAGES 8

// One command in a pipeline
struct stage {
    const struct command *command;
    int argc;
    char *argv[MAX_ARGS + 1];
};

// A parsed line: stage | stage | stage > file &
struct job {
    struct stage stages[MAX_STAGES];
    int stage_count;
    const char *file;
    bool append;
    bool background;
    char text[LINE_MAX * 2]; // what the argv pointers point into
};

static char history[HISTORY_MAX][LINE_MAX];
static int history_count = 0; // ever, so it can be more than HISTORY_MAX

const char *shell_history(int index) {
    int oldest = history_count > HISTORY_MAX ? history_count - HISTORY_MAX : 0;
    return oldest + index < history_count ? history[(oldest + index) % HISTORY_MAX] : NULL;
}

static void history_add(const char *line) {
    if (history_count > 0 && str_equal(history[(history_count - 1) % HISTORY_MAX], line)) {
        return;
    }
    str_copy(history[history_count % HISTORY_MAX], line, LINE_MAX);
    history_count++;
}

// ---- Editing a line ---------------------------------------------------------

struct editor {
    char line[LINE_MAX];
    size_t length;
    size_t cursor;
    char prompt[SCREEN_COLS];
};

static void editor_set_prompt(struct editor *editor) {
    char host[FS_NAME_MAX] = "darkos";
    struct buffer file = { 0 };
    const char *directory = task_current()->directory;

    if (fs_read("/etc/hostname", &file) == FS_OK) {
        size_t length = 0;
        while (length < file.length && length < sizeof(host) - 1 && file.data[length] > ' ') {
            host[length] = file.data[length];
            length++;
        }
        host[length] = '\0';
    }
    buffer_free(&file);

    // Leave room to type: only show the end of a long path
    size_t length = str_len(directory);
    bool shorten = length > 30;
    str_format(editor->prompt, sizeof(editor->prompt), "%s:%s%s$ ", host, shorten ? "..." : "",
        shorten ? directory + length - 27 : directory);
}

static void editor_draw(struct editor *editor) {
    // Lines that don't fit scroll sideways
    size_t width = SCREEN_COLS - 1 - str_len(editor->prompt);
    size_t start = editor->cursor > width ? editor->cursor - width : 0;
    size_t length = editor->length - start;

    print_edit(editor->prompt, editor->line + start,
        length > width ? width : length, editor->cursor - start);
}

static void editor_insert(struct editor *editor, const char *text, size_t length) {
    if (editor->length + length >= LINE_MAX) {
        return;
    }

    char *cursor = editor->line + editor->cursor;
    memmove(cursor + length, cursor, editor->length - editor->cursor + 1);
    memcpy(cursor, text, length);
    editor->length += length;
    editor->cursor += length;
}

static void editor_erase(struct editor *editor, size_t from, size_t to) {
    memmove(editor->line + from, editor->line + to, editor->length - to + 1);
    editor->length -= to - from;
    editor->cursor = from;
}

static void editor_set(struct editor *editor, const char *line) {
    str_copy(editor->line, line, LINE_MAX);
    editor->length = str_len(editor->line);
    editor->cursor = editor->length;
}

// Goes through everything the word at the cursor could become. Returns false
// when `index` is past the last one.
static bool completion(const char *word, bool is_command, int index, char *result, bool *directory) {
    *directory = false;

    if (is_command) {
        for (const struct command_group *group = command_groups; group->name; group++) {
            for (const struct command *command = group->commands; command->name; command++) {
                if (str_starts_with(command->name, word) && index-- == 0) {
                    str_copy(result, command->name, FS_NAME_MAX);
                    return true;
                }
            }
        }
        return false;
    }

    // Split "some/dir/na" into where to look and what to look for
    char path[LINE_MAX];
    size_t name = str_len(word);
    while (name > 0 && word[name - 1] != '/') {
        name--;
    }
    str_copy(path, word, name + 1);

    struct fs_info info;
    for (size_t i = 0; fs_list(path, i, &info) == FS_OK; i++) {
        if (str_starts_with(info.name, word + name) && index-- == 0) {
            str_copy(result, info.name, FS_NAME_MAX);
            *directory = info.directory;
            return true;
        }
    }
    return false;
}

static void editor_complete(struct editor *editor) {
    size_t start = editor->cursor;
    while (start > 0 && !str_contains(" |>&", 4, (char[]) { editor->line[start - 1], '\0' })) {
        start--;
    }

    // It's a command name if nothing, or only a pipe, comes before it
    size_t before = start;
    while (before > 0 && editor->line[before - 1] == ' ') {
        before--;
    }
    bool is_command = before == 0 || editor->line[before - 1] == '|' || editor->line[before - 1] == '&';

    char word[LINE_MAX];
    str_copy(word, editor->line + start, editor->cursor - start + 1);
    size_t typed = str_len(word);
    while (typed > 0 && !is_command && word[typed - 1] != '/') {
        typed--;
    }
    typed = is_command ? str_len(word) : str_len(word) - typed;

    // Find what all the options have in common
    char common[FS_NAME_MAX];
    char option[FS_NAME_MAX];
    bool directory;
    int count = 0;

    for (; completion(word, is_command, count, option, &directory); count++) {
        if (count == 0) {
            str_copy(common, option, FS_NAME_MAX);
        }
        size_t same = 0;
        while (common[same] && common[same] == option[same]) {
            same++;
        }
        common[same] = '\0';
    }

    if (count == 0) {
        return;
    }

    if (count == 1) {
        completion(word, is_command, 0, option, &directory);
        editor_insert(editor, common + typed, str_len(common) - typed);
        editor_insert(editor, directory ? "/" : " ", 1);
    } else if (str_len(common) > typed) {
        editor_insert(editor, common + typed, str_len(common) - typed);
    } else {
        print_char('\n');
        for (int i = 0; completion(word, is_command, i, option, &directory); i++) {
            print_fmt("%s%s  ", option, directory ? "/" : "");
        }
        print_char('\n');
    }
}

static void editor_read(struct editor *editor) {
    int position = history_count;
    char unfinished[LINE_MAX] = "";

    editor_set(editor, "");
    editor_set_prompt(editor);
    print_fresh_line();
    editor_draw(editor);

    while (true) {
        int key = keyboard_read();

        switch (key) {
            case '\n':
                editor->cursor = editor->length;
                editor_draw(editor);
                print_char('\n');
                return;

            case CTRL('c'):
                editor->cursor = editor->length;
                editor_draw(editor);
                print_str("^C\n");
                editor_set(editor, "");
                return;

            case CTRL('l'):
                print_clear();
                break;

            case KEY_UP:
            case KEY_DOWN: {
                int target = position + (key == KEY_UP ? -1 : 1);
                if (target < 0 || target < history_count - HISTORY_MAX || target > history_count) {
                    continue;
                }
                if (position == history_count) {
                    str_copy(unfinished, editor->line, LINE_MAX);
                }
                position = target;
                editor_set(editor, position == history_count ? unfinished : history[position % HISTORY_MAX]);
                break;
            }

            case '\b':
                if (editor->cursor > 0) {
                    editor_erase(editor, editor->cursor - 1, editor->cursor);
                }
                break;

            case KEY_DELETE:
                if (editor->cursor < editor->length) {
                    editor_erase(editor, editor->cursor, editor->cursor + 1);
                }
                break;

            case KEY_LEFT:
                editor->cursor -= editor->cursor > 0;
                break;

            case KEY_RIGHT:
                editor->cursor += editor->cursor < editor->length;
                break;

            case KEY_HOME:
            case CTRL('a'):
                editor->cursor = 0;
                break;

            case KEY_END:
            case CTRL('e'):
                editor->cursor = editor->length;
                break;

            case CTRL('u'):
                editor_erase(editor, 0, editor->cursor);
                break;

            case '\t':
                editor_complete(editor);
                break;

            case KEY_PAGE_UP:
                print_scroll(SCREEN_ROWS / 2);
                continue;

            case KEY_PAGE_DOWN:
                print_scroll(-(SCREEN_ROWS / 2));
                continue;

            default:
                if (key < ' ' || key > '~') {
                    continue;
                }
                editor_insert(editor, (char[]) { key }, 1);
                break;
        }

        editor_draw(editor);
    }
}

// ---- Understanding a line ---------------------------------------------------

// Fills in `job`. Returns an error message, or NULL if the line makes sense.
static const char *parse(const char *line, struct job *job) {
    struct stage *stage = &job->stages[0];
    char *out = job->text;
    bool want_file = false;

    job->stage_count = 1;

    while (true) {
        while (*line == ' ') {
            line++;
        }
        if (!*line) {
            break;
        }
        if (job->background) {
            return "nothing can come after '&'";
        }

        if (*line == '|' || *line == '>' || *line == '&') {
            if (want_file) {
                return "expected a file name after '>'";
            }
            if (stage->argc == 0) {
                return "expected a command first";
            }
        }

        if (*line == '|') {
            if (job->file) {
                return "output can't go to a file and a pipe";
            }
            if (job->stage_count == MAX_STAGES) {
                return "too many pipes";
            }
            stage = &job->stages[job->stage_count++];
            line++;
            continue;
        }
        if (*line == '>') {
            if (job->file) {
                return "output can only go to one file";
            }
            job->append = line[1] == '>';
            line += job->append ? 2 : 1;
            want_file = true;
            continue;
        }
        if (*line == '&') {
            job->background = true;
            line++;
            continue;
        }

        // A word. Quotes keep spaces and special characters as they are.
        char *word = out;
        char quote = '\0';
        for (; *line && (quote || !str_contains(" |>&", 4, (char[]) { *line, '\0' })); line++) {
            if (quote ? *line == quote : *line == '"' || *line == '\'') {
                quote = quote ? '\0' : *line;
            } else {
                *out++ = *line;
            }
        }
        *out++ = '\0';

        if (quote) {
            return "missing closing quote";
        }
        if (want_file) {
            job->file = word;
            want_file = false;
        } else if (job->file) {
            return "nothing can come after the file name";
        } else if (stage->argc == MAX_ARGS) {
            return "too many arguments";
        } else {
            stage->argv[stage->argc++] = word;
        }
    }

    if (want_file) {
        return "expected a file name after '>'";
    }
    if (stage->argc == 0 && job->stage_count > 1) {
        return "expected a command after '|'";
    }
    return NULL;
}

// ---- Running it -------------------------------------------------------------

static void run_job(struct job *job) {
    struct task *task = task_current();
    struct buffer input = { 0 };

    for (int i = 0; i < job->stage_count; i++) {
        struct stage *stage = &job->stages[i];
        struct buffer output = { 0 };
        bool last = i == job->stage_count - 1;

        // Each stage runs to the end before the next one starts
        task->input = i > 0 ? &input : NULL;
        task->output = !last || job->file ? &output : NULL;
        stage->command->run(stage->argc, stage->argv);
        task->input = NULL;
        task->output = NULL;

        buffer_free(&input);
        input = output;

        if (output.failed) {
            print_error("%s: out of memory, so some output is missing\n", stage->argv[0]);
        }
    }

    if (job->file) {
        enum fs_status status = fs_write(job->file, input.data, input.length, job->append);
        if (status != FS_OK) {
            print_error("%s: %s\n", job->file, fs_error(status));
        }
    }
    buffer_free(&input);
}

static void job_task(void *argument) {
    run_job(argument);
}

static void run_line(const char *line) {
    struct job *job = kmalloc(sizeof(struct job));
    if (!job) {
        print_error("out of memory\n");
        return;
    }
    *job = (struct job) { 0 };

    const char *error = parse(line, job);
    if (error) {
        print_error("%s\n", error);
        kfree(job);
        return;
    }

    bool in_shell = false;
    for (int i = 0; i < job->stage_count; i++) {
        const struct command *command = command_find(job->stages[i].argv[0]);

        if (!command) {
            print_error("%s: no such command. Try 'help'.\n", job->stages[i].argv[0]);
            kfree(job);
            return;
        }
        if (command->full_screen && (job->background || job->file || job->stage_count > 1)) {
            print_error("%s: needs the screen and keyboard to itself\n", command->name);
            kfree(job);
            return;
        }
        job->stages[i].command = command;
        in_shell |= command->in_shell;
    }

    if (in_shell && !job->background) {
        run_job(job);
        kfree(job);
        return;
    }

    // Keep a slot free, or there would be no way to run `kill`
    if (job->background && task_slots_left() < 2) {
        print_error("too many tasks are running\n");
        kfree(job);
        return;
    }

    preempt_disable(); // so it can't finish before it is set up
    bool background = job->background;
    int id = task_create(line, job_task, job);
    if (id) {
        heap_set_owner(job, id); // freed along with the task
        if (!background) {
            task_set_foreground(id);
        }
    }
    preempt_enable();

    if (!id) {
        print_error("can't start another task\n");
        kfree(job);
    } else if (background) {
        print_fmt("[%d] running in the background\n", id);
    } else {
        task_wait(id);
        // It may have been stopped half way through
        speaker_off();
        screen_end();
    }
}

void shell_run(void *unused) {
    static struct editor editor;
    (void) unused;

    task_current()->essential = true;
    str_copy(task_current()->directory, "/home", FS_PATH_MAX);

    while (true) {
        struct fs_info info;
        if (fs_get(".", &info) != FS_OK) {
            str_copy(task_current()->directory, "/", FS_PATH_MAX); // it was removed
        }

        editor_read(&editor);

        size_t start = 0;
        while (editor.line[start] == ' ') {
            start++;
        }
        if (editor.line[start]) {
            history_add(editor.line + start);
            run_line(editor.line + start);
        }
    }
}
