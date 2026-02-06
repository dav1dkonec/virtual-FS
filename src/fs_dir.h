#pragma once
#include <stdint.h>
#include "fs_ctx.h"
#include "fs_errors.h"

/**
 * Finds a directory entry by name within a directory inode.
 * @param ctx Filesystem context with opened image.
 * @param dir_inode Inode id of the directory to search.
 * @param name Entry name to search for.
 * @param out_inode Output inode id if found.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_dir_find(fs_ctx *ctx, int32_t dir_inode, const char *name, int32_t *out_inode);

/**
 * Finds the entry name in a directory that points to a target inode.
 * @param ctx Filesystem context with opened image.
 * @param dir_inode Inode id of the directory to search.
 * @param target_inode Inode id to match.
 * @param out_name Output buffer for the found name (size FS_NAME_LEN).
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_dir_find_name_by_inode(fs_ctx *ctx, int32_t dir_inode, int32_t target_inode, char *out_name);

/**
 * Reads a directory entry by index from a directory inode.
 * @param ctx Filesystem context with opened image.
 * @param dir Directory inode already loaded in memory.
 * @param entry_index Index of the entry inside the directory.
 * @param out_entry Output entry structure to fill.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_dir_read_entry(fs_ctx *ctx, const inode *dir, int32_t entry_index, dir_entry *out_entry);

/**
 * Adds a directory entry to a directory inode.
 * @param ctx Filesystem context with opened image.
 * @param dir_inode Inode id of the directory to modify.
 * @param name Entry name to add.
 * @param inode_id Inode id referenced by the new entry.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_dir_add(fs_ctx *ctx, int32_t dir_inode, const char *name, int32_t inode_id);

/**
 * Removes a directory entry from a directory inode.
 * @param ctx Filesystem context with opened image.
 * @param dir_inode Inode id of the directory to modify.
 * @param name Entry name to remove.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_dir_remove(fs_ctx *ctx, int32_t dir_inode, const char *name);
