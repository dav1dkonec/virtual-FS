#pragma once
#include <stdint.h>
#include "fs_ctx.h"
#include "fs_errors.h"

/**
 * Resolves a path to an inode id, handling absolute and relative paths.
 * @param ctx Filesystem context with opened image.
 * @param path Path string to resolve.
 * @param out_inode Output inode id for the resolved path.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_path_resolve(fs_ctx *ctx, const char *path, int32_t *out_inode);

/**
 * Resolves a path to its parent inode and final component name.
 * @param ctx Filesystem context with opened image.
 * @param path Path string to resolve.
 * @param out_parent Output inode id of the parent directory.
 * @param out_name Output buffer for the final path component.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_path_resolve_parent(fs_ctx *ctx, const char *path, int32_t *out_parent, char *out_name);

/**
 * Checks whether a path is absolute (starts with '/').
 * @param path Path string to check.
 * @return Non-zero if the path is absolute, otherwise zero.
 */
int fs_path_is_absolute(const char *path);
