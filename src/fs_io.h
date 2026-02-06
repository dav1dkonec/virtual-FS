#pragma once
#include <stddef.h>
#include <stdint.h>
#include "fs_ctx.h"
#include "fs_errors.h"

/**
 * Reads raw bytes from the filesystem image at a given offset.
 * @param ctx Filesystem context with opened image.
 * @param buf Output buffer to fill.
 * @param size Number of bytes to read.
 * @param offset Byte offset within the image.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_io_read_at(fs_ctx *ctx, void *buf, size_t size, int64_t offset);

/**
 * Writes raw bytes to the filesystem image at a given offset.
 * @param ctx Filesystem context with opened image.
 * @param buf Input buffer to write.
 * @param size Number of bytes to write.
 * @param offset Byte offset within the image.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_io_write_at(fs_ctx *ctx, const void *buf, size_t size, int64_t offset);

/**
 * Writes zero bytes to a region of the filesystem image.
 * @param ctx Filesystem context with opened image.
 * @param offset Byte offset within the image to start zeroing.
 * @param size Number of bytes to zero.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_io_zero_region(fs_ctx *ctx, int64_t offset, int64_t size);

/**
 * Computes byte offset of a data cluster within the image.
 * @param ctx Filesystem context with loaded superblock.
 * @param cluster_index Index of the data cluster.
 * @return Byte offset of the cluster start, or -1 on invalid context.
 */
int64_t fs_cluster_offset(const fs_ctx *ctx, int32_t cluster_index);

/**
 * Computes byte offset of an inode within the inode table.
 * @param ctx Filesystem context with loaded superblock.
 * @param inode_id Inode index in the inode table.
 * @return Byte offset of the inode, or -1 on invalid context.
 */
int64_t fs_inode_offset(const fs_ctx *ctx, int32_t inode_id);

/**
 * Reads the superblock from disk into the context.
 * @param ctx Filesystem context to update.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_io_read_superblock(fs_ctx *ctx);

/**
 * Writes the superblock from the context to disk.
 * @param ctx Filesystem context with initialized superblock.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_io_write_superblock(fs_ctx *ctx);

/**
 * Reads a single inode from disk.
 * @param ctx Filesystem context with loaded superblock.
 * @param inode_id Inode index in the inode table.
 * @param out Output inode structure to fill.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_io_read_inode(fs_ctx *ctx, int32_t inode_id, inode *out);

/**
 * Writes a single inode to disk.
 * @param ctx Filesystem context with loaded superblock.
 * @param inode_id Inode index in the inode table.
 * @param in Input inode structure to write.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_io_write_inode(fs_ctx *ctx, int32_t inode_id, const inode *in);
