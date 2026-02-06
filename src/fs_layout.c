#include "fs_layout.h"
#include <string.h>
#include <stdint.h>

/* ____________________________________________________________________________

    static int64_t ceil_div_i64(int64_t num, int64_t den)

    Integer ceil division used for bitmap sizing and alignment.
   ____________________________________________________________________________
*/
static int64_t ceil_div_i64(int64_t num, int64_t den) {
    return (num + den - 1) / den; // Ceil division avoids truncation when size is not multiple of den.
}

/* ____________________________________________________________________________

    static int64_t align_up_i64(int64_t value, int64_t alignment)

    Aligns value up to the next multiple of alignment.
   ____________________________________________________________________________
*/
static int64_t align_up_i64(int64_t value, int64_t alignment) {
    return ceil_div_i64(value, alignment) * alignment; // Data area start must be cluster-aligned.
}

/* ____________________________________________________________________________

    fs_status fs_layout_compute(int32_t disk_size, int32_t cluster_size, fs_layout *out)

    Computes stable layout values (bitmaps, inode table, data start) for a VFS.
   ____________________________________________________________________________
*/
fs_status fs_layout_compute(int32_t disk_size, int32_t cluster_size, fs_layout *out) {
    if (!out || disk_size <= 0 || cluster_size <= 0) {
        return FS_ERR_INVALID;
    }

    int64_t ds = (int64_t)disk_size;    // Use 64-bit to prevent overflow in size arithmetic.
    int64_t cs = (int64_t)cluster_size; // Cluster size participates in alignment math.
    if (ds < FS_SUPERBLOCK_SIZE) {
        return FS_ERR_NO_SPACE;
    }

    int64_t data_clusters = ds / cs; // Initial guess before metadata is accounted for.
    int64_t inode_count = 0;
    int64_t inode_bitmap_size = 0;
    int64_t data_block_bitmap_size = 0;
    int64_t inode_table_size = 0;
    int64_t metadata_size = 0;
    int64_t metadata_aligned = 0;

    int iter = 0; // Hard cap to prevent infinite loops on bad input.
    int64_t new_data_clusters = data_clusters;
    int64_t prev_data_clusters = data_clusters;
    do {
        prev_data_clusters = data_clusters; // Keep previous value to detect convergence.
        inode_count = data_clusters / 4; // Policy: 1 inode per 4 data clusters.
        if (inode_count == 0) {
            return FS_ERR_NO_SPACE;
        }

        inode_bitmap_size = ceil_div_i64(inode_count, 8);   // 1 bit per inode.
        data_block_bitmap_size = ceil_div_i64(data_clusters, 8);  // 1 bit per data cluster.
        inode_table_size = inode_count * (int64_t)sizeof(inode);

        metadata_size = (int64_t)FS_SUPERBLOCK_SIZE + inode_bitmap_size + data_block_bitmap_size + inode_table_size;
        metadata_aligned = align_up_i64(metadata_size, cs); // Ensure data area starts on cluster boundary.

        if (ds <= metadata_aligned) {
            return FS_ERR_NO_SPACE;
        }

        new_data_clusters = (ds - metadata_aligned) / cs; // Recompute after metadata takes space.
        data_clusters = new_data_clusters; // Update for next iteration (or exit if stable).
        iter++;
    } while (new_data_clusters != prev_data_clusters && iter < 8);

    inode_count = data_clusters / 4; // Final inode count after convergence.
    if (inode_count == 0) {
        return FS_ERR_NO_SPACE;
    }

    inode_bitmap_size = ceil_div_i64(inode_count, 8);   // 1 bit per inode.
    data_block_bitmap_size = ceil_div_i64(data_clusters, 8);  // 1 bit per data cluster.
    inode_table_size = inode_count * (int64_t)sizeof(inode);
    metadata_size = (int64_t)FS_SUPERBLOCK_SIZE + inode_bitmap_size + data_block_bitmap_size + inode_table_size;
    metadata_aligned = align_up_i64(metadata_size, cs);

    if (data_clusters > INT32_MAX || inode_count > INT32_MAX ||
        inode_bitmap_size > INT32_MAX || data_block_bitmap_size > INT32_MAX ||
        inode_table_size > INT32_MAX || metadata_aligned > INT32_MAX) {
        return FS_ERR_INVALID; // Prevent truncation when storing into int32_t fields.
    }

    out->inode_count = (int32_t)inode_count;
    out->cluster_count = (int32_t)data_clusters;
    out->inode_bitmap_size = (int32_t)inode_bitmap_size;
    out->data_block_bitmap_size = (int32_t)data_block_bitmap_size;
    out->inode_table_size = (int32_t)inode_table_size;
    out->data_start = (int32_t)metadata_aligned;

    return FS_OK;
}

/* ____________________________________________________________________________

    fs_status fs_superblock_init(superblock *sb, int32_t disk_size, int32_t cluster_size)

    Initializes the superblock fields that are independent of layout offsets.
   ____________________________________________________________________________
*/
fs_status fs_superblock_init(superblock *sb, int32_t disk_size, int32_t cluster_size) {
    if (!sb) {
        return FS_ERR_INVALID;
    }
    memset(sb, 0, sizeof(*sb));     // Zero-fill to avoid garbage in unused fields.

    fs_layout layout;
    fs_status st = fs_layout_compute(disk_size, cluster_size, &layout);
    if (st != FS_OK) {
        return st;
    }

    memcpy(sb->signature, "== ext ==", FS_SIGNATURE_LEN); // Fixed signature used by the example layout (example_v02 - main.c).
    // volume_descriptor stays zero-filled here; format command can set a human-readable label.
    sb->disk_size = disk_size;                             // Total image size in bytes.
    sb->cluster_size = cluster_size;                       // Allocation unit size in bytes.
    sb->cluster_count = layout.cluster_count;              // Number of data clusters.
    sb->inode_count = layout.inode_count;                  // Number of inodes in the inode table.
    sb->inode_bitmap_start = FS_SUPERBLOCK_SIZE;           // Inode bitmap starts right after reserved SB area.
    sb->data_block_bitmap_start = sb->inode_bitmap_start + layout.inode_bitmap_size;
    sb->inode_table_start = sb->data_block_bitmap_start + layout.data_block_bitmap_size;
    sb->data_start = layout.data_start;                    // Aligned start of data area.

    return FS_OK;
}
