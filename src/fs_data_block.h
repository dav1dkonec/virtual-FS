#pragma once
#include <stdint.h>
#include "fs_ctx.h"
#include "fs_errors.h"

/**
 * Allocates one free data block (cluster).
 * @param ctx Filesystem context with opened image.
 * @param out_cluster Output cluster index of the allocated data block.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_data_block_alloc(fs_ctx *ctx, int32_t *out_cluster);

/**
 * Frees a data block and clears its bitmap entry.
 * @param ctx Filesystem context with opened image.
 * @param cluster_index Data cluster index to free.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_data_block_free(fs_ctx *ctx, int32_t cluster_index);
