#pragma once
#include <stdint.h>
#include "fs_ctx.h"
#include "fs_errors.h"
#include "fs_types.h"

/**
 * Returns how many 32-bit pointers fit in one cluster.
 * @param ctx Filesystem context with loaded superblock.
 * @return Count of pointers per block.
 */
int32_t fs_blockmap_ptrs_per_block(const fs_ctx *ctx);

/**
 * Returns how many data blocks are needed for a given file size.
 * @param ctx Filesystem context with loaded superblock.
 * @param file_size File size in bytes.
 * @return Number of data blocks required.
 */
int32_t fs_blockmap_blocks_needed(const fs_ctx *ctx, int32_t file_size);

/**
 * Gets a data block index for a logical block number.
 * @param ctx Filesystem context with loaded superblock.
 * @param node Inode describing the file.
 * @param logical_index Logical block index (0-based).
 * @param out_cluster Output data block index.
 * @return FS_OK on success, FS_ERR_NOT_FOUND if logical_index is beyond file_size.
 */
fs_status fs_blockmap_get(fs_ctx *ctx, const inode *node,
                          int32_t logical_index, int32_t *out_cluster);

/**
 * Sets a data block index for a logical block number (allocates pointer blocks if needed).
 * @param ctx Filesystem context with opened image.
 * @param node Inode to update (direct/indirect pointers).
 * @param logical_index Logical block index (0-based).
 * @param cluster_index Data block index to assign.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_blockmap_set(fs_ctx *ctx, inode *node,
                          int32_t logical_index, int32_t cluster_index);

/**
 * Frees all data blocks and pointer blocks referenced by the inode.
 * @param ctx Filesystem context with opened image.
 * @param node Inode to free and reset.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_blockmap_free(fs_ctx *ctx, inode *node);
