#pragma once
#include <stdint.h>
#include "fs_types.h"
#include "fs_errors.h"

// Layout summary computed from disk size and cluster size.
typedef struct {
    int32_t inode_count;         // Total number of inodes in the inode table.
    int32_t cluster_count;       // Total number of data clusters.
    int32_t inode_bitmap_size;   // Size of inode bitmap in bytes.
    int32_t data_block_bitmap_size;    // Size of data block bitmap in bytes.
    int32_t inode_table_size;    // Size of inode table in bytes.
    int32_t data_start;          // Byte offset where data area starts (aligned).
} fs_layout;

/**
 * Computes filesystem layout parameters for the given disk size and cluster size.
 * @param disk_size Total size of the filesystem image in bytes.
 * @param cluster_size Size of one allocation unit (cluster) in bytes.
 * @param out Output structure filled with computed layout values.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_layout_compute(int32_t disk_size, int32_t cluster_size, fs_layout *out);

/**
 * Initializes a superblock structure based on computed layout.
 * @param sb Superblock structure to initialize.
 * @param disk_size Total size of the filesystem image in bytes.
 * @param cluster_size Size of one allocation unit (cluster) in bytes.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_superblock_init(superblock *sb, int32_t disk_size, int32_t cluster_size);
