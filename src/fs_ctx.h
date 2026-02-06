#pragma once
#include <stdio.h>
#include <stdint.h>
#include "fs_types.h"
#include "fs_errors.h"

// Runtime filesystem context used by most operations.
typedef struct {
    FILE *fp;            // Opened filesystem image file.
    superblock sb;     // Cached superblock data.
    int32_t cwd_inode;   // Current working directory inode.
} fs_ctx;

/**
 * Opens a filesystem image file and initializes the context.
 * @param ctx Context structure to initialize.
 * @param path Path to the filesystem image file.
 * @param mode fopen mode string (e.g., "r+b" or "w+b").
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_ctx_open(fs_ctx *ctx, const char *path, const char *mode);

/**
 * Closes the filesystem image file in the context.
 * @param ctx Context structure to close.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_ctx_close(fs_ctx *ctx);
