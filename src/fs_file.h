#pragma once
#include <stdint.h>
#include <stdio.h>
#include "fs_ctx.h"
#include "fs_errors.h"
#include "fs_types.h"

/**
 * Writes file data from a stream into the given inode (direct + indirect blocks).
 * @param ctx Filesystem context with opened image.
 * @param node Inode structure to populate with data block pointers.
 * @param in Input stream providing file data.
 * @param size Number of bytes to write from the stream.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_file_write_from_stream(fs_ctx *ctx, inode *node, FILE *in, int32_t size);

/**
 * Reads file data from an inode and writes it to an output stream.
 * @param ctx Filesystem context with opened image.
 * @param node Inode structure describing the file.
 * @param out Output stream to write file data to.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_file_read_to_stream(fs_ctx *ctx, const inode *node, FILE *out);

/**
 * Frees all data blocks referenced by the inode.
 * @param ctx Filesystem context with opened image.
 * @param node Inode structure to free data blocks from.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_file_free_blocks(fs_ctx *ctx, inode *node);

/**
 * Copies file data from a source inode into a destination inode.
 * @param ctx Filesystem context with opened image.
 * @param src Source inode structure (file).
 * @param dst Destination inode structure to populate.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_file_copy(fs_ctx *ctx, const inode *src, inode *dst);
