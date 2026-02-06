#include "fs_data_block.h"
#include "fs_bitmap.h"

/* ____________________________________________________________________________

    fs_status fs_data_block_alloc(fs_ctx *ctx, int32_t *out_cluster)

    Allocates a free data block (cluster) by using the data block bitmap.
   ____________________________________________________________________________
*/
fs_status fs_data_block_alloc(fs_ctx *ctx, int32_t *out_cluster) {
    if (!ctx || !out_cluster) {
        return FS_ERR_INVALID;
    }

    int32_t cluster_index = -1;
    fs_status st = fs_bitmap_find_free(ctx, ctx->sb.data_block_bitmap_start, ctx->sb.cluster_count, &cluster_index);
    if (st != FS_OK) {
        return st;
    }

    st = fs_bitmap_set(ctx, ctx->sb.data_block_bitmap_start, cluster_index, 1);
    if (st != FS_OK) {
        return st;
    }

    *out_cluster = cluster_index; // Return allocated cluster index to caller.
    return FS_OK;
}

/* ____________________________________________________________________________

    fs_status fs_data_block_free(fs_ctx *ctx, int32_t cluster_index)

    Frees a data block (cluster) by clearing its bitmap bit.
   ____________________________________________________________________________
*/
fs_status fs_data_block_free(fs_ctx *ctx, int32_t cluster_index) {
    if (!ctx || cluster_index < 0 || cluster_index >= ctx->sb.cluster_count) {
        return FS_ERR_INVALID;
    }

    return fs_bitmap_set(ctx, ctx->sb.data_block_bitmap_start, cluster_index, 0);
}
