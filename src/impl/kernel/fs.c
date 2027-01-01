#include "fs.h"
#include "memory.h"
#include "string.h"
#include "task.h"
#include "timer.h"

struct node {
    char name[FS_NAME_MAX];
    bool directory;
    uint32_t modified;
    struct node *parent; // the root is its own parent
    struct node *next;   // next entry in the same directory
    struct node *first;  // directories: first entry
    char *data;          // files: contents
    size_t size;
    size_t capacity;
};

// How a file or directory is stored on disk, followed by its name and contents.
// A directory's entries come right after it, one level deeper.
struct record {
    uint8_t depth;
    uint8_t directory;
    uint16_t name_length;
    uint32_t size;
    uint32_t modified;
};

static struct node *root;

// ---- Time -------------------------------------------------------------------

static uint32_t time_now(void) {
    struct datetime now = clock_now();
    return (uint32_t) (now.year - 2000) << 26 | now.month << 22 | now.day << 17
        | now.hour << 12 | now.minute << 6 | now.second;
}

struct datetime fs_unpack_time(uint32_t packed) {
    return (struct datetime) {
        .year = 2000 + (packed >> 26),
        .month = packed >> 22 & 15,
        .day = packed >> 17 & 31,
        .hour = packed >> 12 & 31,
        .minute = packed >> 6 & 63,
        .second = packed & 63,
    };
}

// ---- The tree ---------------------------------------------------------------

static struct node *node_create(const char *name, bool directory) {
    struct node *node = kmalloc(sizeof(struct node));

    if (node) {
        heap_set_owner(node, HEAP_KEEP);
        *node = (struct node) { .directory = directory, .modified = time_now() };
        str_copy(node->name, name, FS_NAME_MAX);
        node->parent = node;
    }
    return node;
}

static void node_attach(struct node *parent, struct node *node) {
    struct node **link = &parent->first;
    while (*link && str_compare((*link)->name, node->name) < 0) {
        link = &(*link)->next;
    }

    node->parent = parent;
    node->next = *link;
    *link = node;
    parent->size++;
}

static void node_detach(struct node *node) {
    struct node **link = &node->parent->first;
    while (*link != node) {
        link = &(*link)->next;
    }

    *link = node->next;
    node->parent->size--;
}

static void node_free(struct node *node) {
    struct node *child = node->first;
    while (child) {
        struct node *next = child->next;
        node_free(child);
        child = next;
    }

    kfree(node->data);
    kfree(node);
}

static int node_depth(struct node *node) {
    int depth = 0;
    for (; node->parent != node; node = node->parent) {
        depth++;
    }
    return depth;
}

// Levels below and including this node
static int node_height(struct node *node) {
    int highest = 0;
    for (struct node *child = node->first; child; child = child->next) {
        int height = node_height(child);
        highest = height > highest ? height : highest;
    }
    return highest + 1;
}

static bool node_is_inside(struct node *node, struct node *directory) {
    while (node != directory && node->parent != node) {
        node = node->parent;
    }
    return node == directory;
}

static struct node *find_child(struct node *directory, const char *name, size_t length) {
    for (struct node *child = directory->first; child; child = child->next) {
        if (str_len(child->name) == length && memcmp(child->name, name, length) == 0) {
            return child;
        }
    }
    return NULL;
}

// ---- Paths ------------------------------------------------------------------

static enum fs_status walk(struct node **node, const char *path, size_t length) {
    size_t i = 0;

    while (i < length) {
        size_t start = i;
        while (i < length && path[i] != '/') {
            i++;
        }

        const char *part = path + start;
        size_t part_length = i - start;
        i++; // skip the slash

        if (part_length == 0 && start == 0) {
            continue; // the slash an absolute path starts with
        }
        if (!(*node)->directory) {
            return FS_NOT_A_DIRECTORY;
        }

        if (part_length == 2 && part[0] == '.' && part[1] == '.') {
            *node = (*node)->parent;
        } else if (part_length > 0 && !(part_length == 1 && part[0] == '.')) {
            *node = find_child(*node, part, part_length);
            if (!*node) {
                return FS_NOT_FOUND;
            }
        }
    }

    return FS_OK;
}

static enum fs_status find(const char *path, size_t length, struct node **node) {
    *node = root;

    if (length == 0 || path[0] != '/') {
        const char *directory = task_current()->directory;
        enum fs_status status = walk(node, directory, str_len(directory));
        if (status != FS_OK) {
            return status;
        }
    }
    return walk(node, path, length);
}

// Splits a path into an existing directory and a name inside it
static enum fs_status find_parent(const char *path, struct node **parent, char *name) {
    size_t length = str_len(path);
    while (length > 1 && path[length - 1] == '/') {
        length--;
    }

    size_t start = length;
    while (start > 0 && path[start - 1] != '/') {
        start--;
    }

    size_t name_length = length - start;
    if (name_length == 0 || name_length >= FS_NAME_MAX) {
        return FS_BAD_NAME;
    }

    memcpy(name, path + start, name_length);
    name[name_length] = '\0';
    if (str_equal(name, ".") || str_equal(name, "..")) {
        return FS_BAD_NAME;
    }

    enum fs_status status = find(path, start, parent);
    if (status == FS_OK && !(*parent)->directory) {
        status = FS_NOT_A_DIRECTORY;
    }
    return status;
}

static void node_path(struct node *node, char *result) {
    if (node == root) {
        str_copy(result, "/", FS_PATH_MAX);
        return;
    }

    // Collect the names from the bottom up, then write them top down
    struct node *parts[FS_DEPTH_MAX];
    int count = 0;
    for (; node != root; node = node->parent) {
        parts[count++] = node;
    }

    size_t length = 0;
    while (count--) {
        str_format(result + length, FS_PATH_MAX - length, "/%s", parts[count]->name);
        length += str_len(result + length);
    }
}

// ---- Operations -------------------------------------------------------------
//
// The public functions only add locking around these.

static void fill_info(struct node *node, struct fs_info *info) {
    str_copy(info->name, node == root ? "/" : node->name, FS_NAME_MAX);
    info->directory = node->directory;
    info->size = node->size;
    info->modified = node->modified;
}

static enum fs_status do_list(const char *path, size_t index, struct fs_info *info) {
    struct node *node;
    enum fs_status status = find(path, str_len(path), &node);

    if (status != FS_OK) {
        return status;
    }
    if (!node->directory) {
        return FS_NOT_A_DIRECTORY;
    }

    node = node->first;
    while (node && index--) {
        node = node->next;
    }
    if (!node) {
        return FS_NOT_FOUND;
    }

    fill_info(node, info);
    return FS_OK;
}

static enum fs_status do_create(const char *path, bool directory, struct node **result) {
    char name[FS_NAME_MAX];
    struct node *parent;
    enum fs_status status = find_parent(path, &parent, name);

    if (status != FS_OK) {
        return status;
    }

    *result = find_child(parent, name, str_len(name));
    if (*result) {
        return FS_EXISTS;
    }
    if (node_depth(parent) >= FS_DEPTH_MAX) {
        return FS_TOO_DEEP;
    }

    *result = node_create(name, directory);
    if (!*result) {
        return FS_NO_MEMORY;
    }

    node_attach(parent, *result);
    parent->modified = (*result)->modified;
    return FS_OK;
}

static enum fs_status do_write(const char *path, const void *data, size_t length, bool append) {
    struct node *node;
    enum fs_status status = do_create(path, false, &node);

    if (status != FS_OK && status != FS_EXISTS) {
        return status;
    }
    if (node->directory) {
        return FS_IS_A_DIRECTORY;
    }

    size_t start = append ? node->size : 0;
    if (start + length > node->capacity) {
        char *bigger = kmalloc(start + length);
        if (!bigger) {
            return FS_NO_MEMORY;
        }

        heap_set_owner(bigger, HEAP_KEEP);
        memcpy(bigger, node->data, start);
        kfree(node->data);
        node->data = bigger;
        node->capacity = start + length;
    }

    memcpy(node->data + start, data, length);
    node->size = start + length;
    node->modified = time_now();
    return FS_OK;
}

static enum fs_status do_remove(const char *path, bool recursive) {
    struct node *node;
    enum fs_status status = find(path, str_len(path), &node);

    if (status != FS_OK) {
        return status;
    }
    if (node == root) {
        return FS_NOT_ALLOWED;
    }
    if (node->first && !recursive) {
        return FS_NOT_EMPTY;
    }

    node->parent->modified = time_now();
    node_detach(node);
    node_free(node);
    return FS_OK;
}

static enum fs_status do_move(const char *from, const char *to) {
    char name[FS_NAME_MAX];
    struct node *node, *parent;
    enum fs_status status = find(from, str_len(from), &node);

    if (status == FS_OK) {
        status = find_parent(to, &parent, name);
    }
    if (status != FS_OK) {
        return status;
    }
    if (node == root || node_is_inside(parent, node)) {
        return FS_NOT_ALLOWED; // a directory can't go inside itself
    }
    if (node_depth(parent) + node_height(node) > FS_DEPTH_MAX) {
        return FS_TOO_DEEP;
    }

    struct node *existing = find_child(parent, name, str_len(name));
    if (existing == node) {
        return FS_OK;
    }
    if (existing && (existing->directory || node->directory)) {
        return FS_EXISTS;
    }
    if (existing) {
        node_detach(existing);
        node_free(existing);
    }

    node_detach(node);
    str_copy(node->name, name, FS_NAME_MAX);
    node_attach(parent, node);
    return FS_OK;
}

enum fs_status fs_get(const char *path, struct fs_info *info) {
    struct node *node;

    preempt_disable();
    enum fs_status status = find(path, str_len(path), &node);
    if (status == FS_OK) {
        fill_info(node, info);
    }
    preempt_enable();
    return status;
}

enum fs_status fs_list(const char *directory, size_t index, struct fs_info *info) {
    preempt_disable();
    enum fs_status status = do_list(directory, index, info);
    preempt_enable();
    return status;
}

enum fs_status fs_absolute(const char *path, char *result) {
    struct node *node;

    preempt_disable();
    enum fs_status status = find(path, str_len(path), &node);
    if (status == FS_OK) {
        node_path(node, result);
    }
    preempt_enable();
    return status;
}

enum fs_status fs_create(const char *path, bool directory) {
    struct node *node;

    preempt_disable();
    enum fs_status status = do_create(path, directory, &node);
    preempt_enable();
    return status;
}

enum fs_status fs_touch(const char *path) {
    struct node *node;

    preempt_disable();
    enum fs_status status = find(path, str_len(path), &node);
    if (status == FS_OK) {
        node->modified = time_now();
    } else {
        status = do_create(path, false, &node);
    }
    preempt_enable();
    return status;
}

enum fs_status fs_read(const char *path, struct buffer *result) {
    struct node *node;

    preempt_disable();
    enum fs_status status = find(path, str_len(path), &node);
    if (status == FS_OK && node->directory) {
        status = FS_IS_A_DIRECTORY;
    }
    if (status == FS_OK) {
        buffer_append(result, node->data, node->size);
        status = result->failed ? FS_NO_MEMORY : FS_OK;
    }
    preempt_enable();
    return status;
}

enum fs_status fs_write(const char *path, const void *data, size_t length, bool append) {
    preempt_disable();
    enum fs_status status = do_write(path, data, length, append);
    preempt_enable();
    return status;
}

enum fs_status fs_remove(const char *path, bool recursive) {
    preempt_disable();
    enum fs_status status = do_remove(path, recursive);
    preempt_enable();
    return status;
}

enum fs_status fs_move(const char *from, const char *to) {
    preempt_disable();
    enum fs_status status = do_move(from, to);
    preempt_enable();
    return status;
}

static size_t total_size(struct node *node) {
    size_t total = node->directory ? 0 : node->size;
    for (struct node *child = node->first; child; child = child->next) {
        total += total_size(child);
    }
    return total;
}

size_t fs_size(void) {
    preempt_disable();
    size_t size = total_size(root);
    preempt_enable();
    return size;
}

// ---- Saving and loading -----------------------------------------------------

static void export_children(struct node *directory, int depth, struct buffer *result) {
    for (struct node *child = directory->first; child; child = child->next) {
        struct record record = {
            .depth = depth,
            .directory = child->directory,
            .name_length = str_len(child->name),
            .size = child->directory ? 0 : child->size,
            .modified = child->modified,
        };

        buffer_append(result, &record, sizeof(record));
        buffer_append(result, child->name, record.name_length);
        buffer_append(result, child->data, record.size);
        export_children(child, depth + 1, result);
    }
}

void fs_export(struct buffer *result) {
    preempt_disable();
    export_children(root, 1, result);
    preempt_enable();
}

// This reads whatever is on the disk, so it can't trust any of the numbers.
static bool import_into(struct node *new_root, const char *data, size_t length) {
    struct node *parents[FS_DEPTH_MAX + 1] = { new_root };
    int deepest = 1; // the level the next record may be at

    while (length > 0) {
        struct record record;
        char name[FS_NAME_MAX];

        if (length < sizeof(record)) {
            return false;
        }
        memcpy(&record, data, sizeof(record));
        data += sizeof(record);
        length -= sizeof(record);

        if (record.depth < 1 || record.depth > deepest || record.depth > FS_DEPTH_MAX
            || record.name_length < 1 || record.name_length >= FS_NAME_MAX
            || length < record.name_length || length - record.name_length < record.size
            || (record.directory && record.size > 0)) {
            return false;
        }

        memcpy(name, data, record.name_length);
        name[record.name_length] = '\0';
        data += record.name_length;
        length -= record.name_length;

        struct node *parent = parents[record.depth - 1];
        if (str_len(name) != record.name_length || str_contains(name, record.name_length, "/")
            || str_equal(name, ".") || str_equal(name, "..")
            || find_child(parent, name, record.name_length)) {
            return false;
        }

        struct node *node = node_create(name, record.directory);
        if (!node) {
            return false;
        }
        node->modified = record.modified;
        node_attach(parent, node);

        if (record.size > 0) {
            node->data = kmalloc(record.size);
            if (!node->data) {
                return false;
            }
            heap_set_owner(node->data, HEAP_KEEP);
            memcpy(node->data, data, record.size);
            node->size = record.size;
            node->capacity = record.size;
        }
        data += record.size;
        length -= record.size;

        deepest = record.depth;
        if (record.directory && record.depth < FS_DEPTH_MAX) {
            parents[record.depth] = node;
            deepest = record.depth + 1;
        }
    }

    return true;
}

bool fs_import(const void *data, size_t length) {
    preempt_disable();
    struct node *new_root = node_create("", true);
    bool success = new_root && import_into(new_root, data, length);

    if (success) {
        node_free(root);
        root = new_root;
    } else if (new_root) {
        node_free(new_root);
    }
    preempt_enable();
    return success;
}

void fs_init(void) {
    static const char welcome[] =
        "This is a real file now.\n"
        "\n"
        "In 2025 DarkOS printed a list of commands that didn't exist yet.\n"
        "Try some of them:\n"
        "\n"
        "  echo hello > note.txt\n"
        "  cat welcome.txt | grep real\n"
        "  top\n"
        "  edit note.txt\n"
        "  snake\n"
        "  pong\n"
        "\n"
        "Files are kept in memory. Run 'sync' to save them to the disk.\n";

    root = node_create("", true);
    fs_create("/etc", true);
    fs_create("/home", true);
    fs_create("/tmp", true);
    fs_write("/etc/hostname", "darkos\n", 7, false);
    fs_write("/home/welcome.txt", welcome, sizeof(welcome) - 1, false);
}
