#include "darkos.h"

// A small text editor. The whole file is in one array, with the cursor as a
// position in it. Inserting moves everything after it, which is fast enough for
// files of this size.

#define FILE_MAX (256 * 1024)
#define TEXT_ROWS (SCREEN_ROWS - 2) // the first is a title, the last shows keys
#define TAB_SIZE 4

#define COLOR_TEXT PRINT_COLOR_LIGHT_GRAY
#define COLOR_BAR (PRINT_COLOR_WHITE | PRINT_COLOR_RED << 4)
#define COLOR_CURSOR (PRINT_COLOR_BLACK | PRINT_COLOR_LIGHT_GRAY << 4)

static char text[FILE_MAX];
static size_t length;
static size_t cursor;
static size_t wanted_column; // where Up and Down try to stay
static size_t top;           // start of the first line on the screen
static bool changed;
static const char *path;
static const char *message;

// ---- Finding things ---------------------------------------------------------

static size_t line_start(size_t position) {
    while (position > 0 && text[position - 1] != '\n') {
        position--;
    }
    return position;
}

static size_t line_end(size_t position) {
    while (position < length && text[position] != '\n') {
        position++;
    }
    return position;
}

// Start of the line above or below, or the same line if there is none
static size_t line_above(size_t position) {
    size_t start = line_start(position);
    return start > 0 ? line_start(start - 1) : start;
}

static size_t line_below(size_t position) {
    size_t end = line_end(position);
    return end < length ? end + 1 : line_start(position);
}

// ---- Drawing ----------------------------------------------------------------

static void draw_bar(int row, const char *left, const char *right) {
    for (int col = 0; col < SCREEN_COLS; col++) {
        screen_put(row, col, ' ', COLOR_BAR);
    }
    screen_text(row, 1, left, COLOR_BAR);
    screen_text(row, SCREEN_COLS - 1 - str_len(right), right, COLOR_BAR);
}

static void draw(void) {
    // Scroll until the cursor is on the screen
    size_t start = line_start(cursor);
    size_t bottom = top;
    for (int i = 0; i < TEXT_ROWS - 1; i++) {
        bottom = line_below(bottom);
    }
    if (start < top) {
        top = start;
    } else if (start > bottom) {
        top = start;
        for (int i = 0; i < TEXT_ROWS - 1; i++) {
            top = line_above(top);
        }
    }

    size_t column = cursor - start;
    size_t left = column >= SCREEN_COLS ? column - SCREEN_COLS + 1 : 0;

    screen_clear();
    size_t line = top;
    for (int row = 0; row < TEXT_ROWS; row++) {
        size_t end = line_end(line);
        for (size_t i = line + left; i < end && i - line - left < SCREEN_COLS; i++) {
            bool visible = text[i] >= ' ' && text[i] <= '~';
            screen_put(row + 1, i - line - left, visible ? text[i] : text[i] == '\t' ? ' ' : '?', COLOR_TEXT);
        }
        if (line == start) {
            bool on_text = cursor < end && text[cursor] >= ' ' && text[cursor] <= '~';
            screen_put(row + 1, column - left, on_text ? text[cursor] : ' ', COLOR_CURSOR);
        }
        if (end >= length) {
            break;
        }
        line = end + 1;
    }

    char title[SCREEN_COLS + 1], position[32];
    int line_number = 1;
    for (size_t i = 0; i < start; i++) {
        line_number += text[i] == '\n';
    }
    str_format(position, sizeof(position), "line %d, column %zu", line_number, column + 1);
    str_format(title, 50, "%s%s", path, changed ? " (changed)" : "");
    draw_bar(0, title, position);
    draw_bar(SCREEN_ROWS - 1, message ? message : "Ctrl+S save    Ctrl+X exit", "");
    screen_show();
}

// ---- Changing things --------------------------------------------------------

static void insert(const char *added, size_t count) {
    if (length + count > FILE_MAX) {
        message = "The file can't get any bigger.";
        return;
    }
    memmove(text + cursor + count, text + cursor, length - cursor);
    memcpy(text + cursor, added, count);
    length += count;
    cursor += count;
    changed = true;
}

static void erase(size_t position) {
    if (position < length) {
        memmove(text + position, text + position + 1, length - position - 1);
        length--;
        changed = true;
    }
}

static bool save(void) {
    static char error[80];

    // Files should end with a complete line, or adding to them later goes wrong
    if (length > 0 && length < FILE_MAX && text[length - 1] != '\n') {
        text[length++] = '\n';
    }

    enum fs_status status = file_write(path, text, length);

    if (status != FS_OK) {
        str_format(error, sizeof(error), "Not saved: %s", fs_error(status));
        message = error;
        return false;
    }
    changed = false;
    message = "Saved.";
    return true;
}

static bool may_exit(void) {
    if (!changed) {
        return true;
    }
    message = "Save your changes?    Y yes    N no    any other key: go back";
    draw();
    int key = keyboard_read();
    message = NULL;
    return key == 'n' || (key == 'y' && save());
}

// Moves to the line starting there, keeping the column if it's long enough
static void go_to_line(size_t start) {
    size_t end = line_end(start);
    cursor = start + wanted_column < end ? start + wanted_column : end;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        print_error("usage: edit <file>\n");
        return 1;
    }
    path = argv[1];

    int64_t size = file_read(path, text, FILE_MAX);
    if (size == -FS_NOT_FOUND) {
        message = "This is a new file.    Ctrl+S save    Ctrl+X exit";
        size = 0;
    }
    if (size < 0 || size > FILE_MAX) {
        print_error("%s: %s\n", path, size < 0 ? fs_error(-size) : "too big to edit");
        return 1;
    }
    length = size;

    screen_begin();
    while (true) {
        draw();
        int key = keyboard_read();
        message = NULL;

        // These use the column, everything else sets it
        size_t target = cursor;
        switch (key) {
            case KEY_UP:
                go_to_line(line_above(cursor));
                continue;
            case KEY_DOWN:
                go_to_line(line_below(cursor));
                continue;
            case KEY_PAGE_UP:
            case KEY_PAGE_DOWN:
                for (int i = 0; i < TEXT_ROWS - 1; i++) {
                    target = key == KEY_PAGE_UP ? line_above(target) : line_below(target);
                }
                go_to_line(line_start(target));
                continue;
        }

        switch (key) {
            case KEY_LEFT:
                cursor -= cursor > 0;
                break;
            case KEY_RIGHT:
                cursor += cursor < length;
                break;
            case KEY_HOME:
                cursor = line_start(cursor);
                break;
            case KEY_END:
                cursor = line_end(cursor);
                break;
            case '\b':
                if (cursor > 0) {
                    erase(--cursor);
                }
                break;
            case KEY_DELETE:
                erase(cursor);
                break;
            case '\t':
                insert("    ", TAB_SIZE - (cursor - line_start(cursor)) % TAB_SIZE);
                break;
            case CTRL('s'):
                save();
                break;
            case CTRL('x'):
            case KEY_ESCAPE:
                if (may_exit()) {
                    screen_end();
                    return 0;
                }
                break;
            default:
                if (key == '\n' || (key >= ' ' && key <= '~')) {
                    insert((char[]) { key }, 1);
                }
        }
        wanted_column = cursor - line_start(cursor);
    }
}
