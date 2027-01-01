#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "buffer.h"

// Files and directories, kept in memory. store.h saves them to disk.
//
// Everything takes paths. Relative ones start at the current task's directory.
// Each call is atomic, and nothing returned points into the tree, so another
// task deleting a file can't pull it out from under you.

#define FS_NAME_MAX 32 // including the terminator
#define FS_DEPTH_MAX 15
#define FS_PATH_MAX (FS_NAME_MAX * FS_DEPTH_MAX + 2)

enum fs_status {
    FS_OK,
    FS_REFUSED, // a program passed something that makes no sense
    FS_NOT_FOUND,
    FS_EXISTS,
    FS_NOT_A_DIRECTORY,
    FS_IS_A_DIRECTORY,
    FS_NOT_EMPTY,
    FS_BAD_NAME,
    FS_TOO_DEEP,
    FS_NOT_ALLOWED,
    FS_NO_MEMORY,
};

struct fs_info {
    char name[FS_NAME_MAX];
    bool directory;
    size_t size;       // bytes in a file, or entries in a directory
    uint32_t modified; // see fs_unpack_time()
};

struct datetime;

void fs_init(void);
const char *fs_error(enum fs_status status);

enum fs_status fs_get(const char *path, struct fs_info *info);
enum fs_status fs_list(const char *directory, size_t index, struct fs_info *info); // sorted by name
enum fs_status fs_absolute(const char *path, char *result);                        // at least FS_PATH_MAX

enum fs_status fs_create(const char *path, bool directory);
enum fs_status fs_touch(const char *path);
enum fs_status fs_read(const char *path, struct buffer *result);
enum fs_status fs_write(const char *path, const void *data, size_t length, bool append);
enum fs_status fs_remove(const char *path, bool recursive);
enum fs_status fs_move(const char *from, const char *to);

size_t fs_size(void); // bytes in all files
struct datetime fs_unpack_time(uint32_t packed);

// The whole tree as one block of bytes, and back
void fs_export(struct buffer *result);
bool fs_import(const void *data, size_t length); // changes nothing if it's damaged
