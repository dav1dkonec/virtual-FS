#pragma once
#include <stdint.h>
#include "fs_ctx.h"
#include "fs_errors.h"

/**
 * Allocates a free inode and initializes its basic fields.
 * @param ctx Filesystem context with opened image.
 * @param is_dir Non-zero if the inode represents a directory.
 * @param out_inode_id Output inode id of the allocated inode.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_inode_alloc(fs_ctx *ctx, int is_dir, int32_t *out_inode_id);

/**
 * Frees an inode and clears its bitmap entry.
 * @param ctx Filesystem context with opened image.
 * @param inode_id Inode id to free.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_inode_free(fs_ctx *ctx, int32_t inode_id);
