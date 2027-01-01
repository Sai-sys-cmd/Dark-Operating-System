#include "fs.h"

// On its own because programs use it too
const char *fs_error(enum fs_status status) {
    switch (status) {
        case FS_OK: return "no error";
        case FS_REFUSED: return "refused";
        case FS_NOT_FOUND: return "no such file or directory";
        case FS_EXISTS: return "already exists";
        case FS_NOT_A_DIRECTORY: return "not a directory";
        case FS_IS_A_DIRECTORY: return "is a directory";
        case FS_NOT_EMPTY: return "directory is not empty";
        case FS_BAD_NAME: return "not a valid name (31 characters at most)";
        case FS_TOO_DEEP: return "too many nested directories";
        case FS_NOT_ALLOWED: return "not allowed";
        case FS_NO_MEMORY: return "out of memory";
    }
    return "unknown error";
}
