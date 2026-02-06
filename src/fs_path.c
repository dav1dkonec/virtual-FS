#include "fs_path.h"
#include "fs_dir.h"
#include "fs_io.h"
#include "fs_types.h"
#include <string.h>

/* ____________________________________________________________________________

    fs_status fs_path_resolve(fs_ctx *ctx, const char *path, int32_t *out_inode)

    Resolves a path to a target inode id using the directory tree.
   ____________________________________________________________________________
*/
fs_status fs_path_resolve(fs_ctx *ctx, const char *path, int32_t *out_inode) {
    if (!ctx || !path || !out_inode) {
        return FS_ERR_INVALID;
    }
    if (path[0] == '\0') {
        return FS_ERR_INVALID;
    }

    if (strcmp(path, "/") == 0) {
        *out_inode = 0; // Root inode is always 0 in this layout.
        return FS_OK;
    }

    size_t len = strlen(path);
    if (len >= FS_LINE_LEN) {
        return FS_ERR_INVALID;
    }

    char buffer[FS_LINE_LEN];
    strncpy(buffer, path, sizeof(buffer) - 1); // Make a writable copy for tokenization.
    buffer[sizeof(buffer) - 1] = '\0';

    int32_t current = fs_path_is_absolute(path) ? 0 : ctx->cwd_inode;

    char *token = strtok(buffer, "/");
    while (token) {
        if (strcmp(token, ".") == 0) {
            token = strtok(NULL, "/");
            continue;
        }
        if (strcmp(token, "..") == 0) {
            int32_t parent = -1;
            fs_status st = fs_dir_find(ctx, current, "..", &parent);
            if (st != FS_OK) {
                return st;
            }
            current = parent;
            token = strtok(NULL, "/");
            continue;
        }

        inode dir;
        fs_status st = fs_io_read_inode(ctx, current, &dir);
        if (st != FS_OK) {
            return st;
        }
        if (!dir.is_dir) {
            return FS_ERR_INVALID;
        }

        int32_t next = -1;
        st = fs_dir_find(ctx, current, token, &next);
        if (st != FS_OK) {
            return st;
        }
        current = next;
        token = strtok(NULL, "/");
    }

    *out_inode = current;
    return FS_OK;
}

/* ____________________________________________________________________________

    fs_status fs_path_resolve_parent(fs_ctx *ctx, const char *path, int32_t *out_parent, char *out_name)

    Resolves a path to its parent directory and final component name.
   ____________________________________________________________________________
*/
fs_status fs_path_resolve_parent(fs_ctx *ctx, const char *path, int32_t *out_parent, char *out_name) {
    if (!ctx || !path || !out_parent || !out_name) {
        return FS_ERR_INVALID;
    }
    if (path[0] == '\0') {
        return FS_ERR_INVALID;
    }

    size_t len = strlen(path);
    if (len >= FS_LINE_LEN) {
        return FS_ERR_INVALID;
    }

    char buffer[FS_LINE_LEN];
    strncpy(buffer, path, sizeof(buffer) - 1); // Make a writable copy for tokenization.
    buffer[sizeof(buffer) - 1] = '\0';

    int32_t current = fs_path_is_absolute(path) ? 0 : ctx->cwd_inode;

    char *token = strtok(buffer, "/");
    char *next = strtok(NULL, "/");

    if (!token) {
        return FS_ERR_INVALID;
    }

    while (next) {
        if (strcmp(token, ".") == 0) {
            token = next;
            next = strtok(NULL, "/");
            continue;
        }
        if (strcmp(token, "..") == 0) {
            int32_t parent = -1;
            fs_status st = fs_dir_find(ctx, current, "..", &parent);
            if (st != FS_OK) {
                return st;
            }
            current = parent;
            token = next;
            next = strtok(NULL, "/");
            continue;
        }

        inode dir;
        fs_status st = fs_io_read_inode(ctx, current, &dir);
        if (st != FS_OK) {
            return st;
        }
        if (!dir.is_dir) {
            return FS_ERR_INVALID;
        }

        int32_t child = -1;
        st = fs_dir_find(ctx, current, token, &child);
        if (st != FS_OK) {
            return st;
        }
        current = child;

        token = next;
        next = strtok(NULL, "/");
    }

    if (strcmp(token, ".") == 0 || strcmp(token, "..") == 0) {
        return FS_ERR_INVALID;
    }
    if ((int32_t)strlen(token) >= FS_NAME_LEN) {
        return FS_ERR_INVALID;
    }

    memset(out_name, 0, FS_NAME_LEN);            // Ensure output buffer is clean.
    strncpy(out_name, token, FS_NAME_LEN - 1);   // Copy final component into output buffer.
    *out_parent = current;
    return FS_OK;
}

/* ____________________________________________________________________________

    int fs_path_is_absolute(const char *path)

    Checks whether a path is absolute (starts with '/').
   ____________________________________________________________________________
*/
int fs_path_is_absolute(const char *path) {
    return (path && path[0] == '/'); // Guard against NULL before reading first char.
}
