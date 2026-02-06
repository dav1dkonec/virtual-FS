#include "fs_file.h"
#include "fs_blockmap.h"
#include "fs_data_block.h"
#include "fs_io.h"
#include <stdlib.h>
#include <string.h>

/* ____________________________________________________________________________

    fs_status fs_file_write_from_stream(fs_ctx *ctx, inode *node, FILE *in, int32_t size)

    Writes file data from a stream into the given inode (direct + indirect blocks).
   ____________________________________________________________________________
*/
fs_status fs_file_write_from_stream(fs_ctx *ctx, inode *node, FILE *in, int32_t size) {
    if (!ctx || !node || !in || size < 0) {
        return FS_ERR_INVALID;
    }

    fs_status st = FS_OK;
    int32_t blocks_needed = fs_blockmap_blocks_needed(ctx, size);
    int32_t ptrs_per = fs_blockmap_ptrs_per_block(ctx);
    int64_t max_blocks = (int64_t)FS_DIRECT_COUNT + (int64_t)ptrs_per + (int64_t)ptrs_per * (int64_t)ptrs_per;
    if (ptrs_per <= 0 || blocks_needed > max_blocks) {
        return FS_ERR_NO_SPACE;
    }

    int32_t mapped_blocks = 0; // Number of logical blocks mapped so far.
    uint8_t *buf = NULL;       // Buffer pointer reused by cleanup path.

    if (blocks_needed == 0) {
        for (int32_t i = 0; i < FS_DIRECT_COUNT; i++) {
            node->direct[i] = -1; // Empty file has no data blocks.
        }
        node->indirect1 = -1;
        node->indirect2 = -1;
        node->file_size = 0;
        return FS_OK;
    }

    buf = (uint8_t *)malloc((size_t)ctx->sb.cluster_size);
    if (!buf) {
        st = FS_ERR_NO_SPACE;
        goto cleanup; // Jump to shared rollback.
    }

    int64_t remaining = size;
    for (int32_t i = 0; i < blocks_needed; i++) {
        int32_t cluster = -1;
        st = fs_data_block_alloc(ctx, &cluster);
        if (st != FS_OK) {
            goto cleanup; // Jump to shared rollback.
        }

        st = fs_blockmap_set(ctx, node, i, cluster);
        if (st != FS_OK) {
            fs_data_block_free(ctx, cluster);
            goto cleanup; // Jump to shared rollback.
        }
        mapped_blocks++;

        memset(buf, 0, (size_t)ctx->sb.cluster_size); // Zero-fill to avoid leaking old data.
        size_t chunk = (remaining > ctx->sb.cluster_size) ? (size_t)ctx->sb.cluster_size : (size_t)remaining;

        if (fread(buf, 1, chunk, in) != chunk) {
            st = FS_ERR_IO;
            goto cleanup; // Jump to shared rollback.
        }

        int64_t offset = fs_cluster_offset(ctx, cluster);
        st = fs_io_write_at(ctx, buf, (size_t)ctx->sb.cluster_size, offset);
        if (st != FS_OK) {
            goto cleanup; // Jump to shared rollback.
        }

        remaining -= (int64_t)chunk;
    }

    free(buf);

    node->file_size = size;

    return FS_OK;

cleanup:
    free(buf); // Free buffer if it was allocated.
    if (st != FS_OK && mapped_blocks > 0) {
        node->file_size = mapped_blocks * ctx->sb.cluster_size; // Ensure blockmap_free sees all mapped blocks.
        fs_blockmap_free(ctx, node);
    }
    return st;
}

/* ____________________________________________________________________________

    fs_status fs_file_read_to_stream(fs_ctx *ctx, const inode *node, FILE *out)

    Reads file data from an inode and writes it to an output stream.
   ____________________________________________________________________________
*/
fs_status fs_file_read_to_stream(fs_ctx *ctx, const inode *node, FILE *out) {
    if (!ctx || !node || !out) {
        return FS_ERR_INVALID;
    }
    if (node->file_size < 0) {
        return FS_ERR_INVALID;
    }

    int32_t blocks_needed = fs_blockmap_blocks_needed(ctx, node->file_size);

    if (blocks_needed == 0) {
        return FS_OK; // Nothing to output.
    }

    uint8_t *buf = NULL;
    buf = (uint8_t *)malloc((size_t)ctx->sb.cluster_size);
    if (!buf) {
        return FS_ERR_NO_SPACE;
    }

    int64_t remaining = node->file_size;
    for (int32_t i = 0; i < blocks_needed; i++) {
        int32_t cluster = -1;
        fs_status st = fs_blockmap_get(ctx, node, i, &cluster);
        if (st != FS_OK) {
            free(buf);
            return st;
        }

        int64_t offset = fs_cluster_offset(ctx, cluster);
        st = fs_io_read_at(ctx, buf, (size_t)ctx->sb.cluster_size, offset);
        if (st != FS_OK) {
            free(buf);
            return st;
        }

        size_t chunk = (remaining > ctx->sb.cluster_size) ? (size_t)ctx->sb.cluster_size : (size_t)remaining;
        if (fwrite(buf, 1, chunk, out) != chunk) {
            free(buf);
            return FS_ERR_IO;
        }

        remaining -= (int64_t)chunk;
    }

    free(buf);
    return FS_OK;
}

/* ____________________________________________________________________________

    fs_status fs_file_free_blocks(fs_ctx *ctx, inode *node)

    Frees all data blocks referenced by the inode.
   ____________________________________________________________________________
*/
fs_status fs_file_free_blocks(fs_ctx *ctx, inode *node) {
    if (!ctx || !node) {
        return FS_ERR_INVALID;
    }

    return fs_blockmap_free(ctx, node);
}

/* ____________________________________________________________________________

    fs_status fs_file_copy(fs_ctx *ctx, const inode *src, inode *dst)

    Copies file data from a source inode into a destination inode.
   ____________________________________________________________________________
*/
fs_status fs_file_copy(fs_ctx *ctx, const inode *src, inode *dst) {
    if (!ctx || !src || !dst) {
        return FS_ERR_INVALID;
    }
    if (src->file_size < 0) {
        return FS_ERR_INVALID;
    }

    fs_status st = FS_OK;
    int32_t blocks_needed = fs_blockmap_blocks_needed(ctx, src->file_size);
    int32_t ptrs_per = fs_blockmap_ptrs_per_block(ctx);
    int64_t max_blocks = (int64_t)FS_DIRECT_COUNT + (int64_t)ptrs_per + (int64_t)ptrs_per * (int64_t)ptrs_per;
    if (ptrs_per <= 0 || blocks_needed > max_blocks) {
        return FS_ERR_NO_SPACE;
    }

    int32_t mapped_blocks = 0; // Number of logical blocks mapped so far.
    uint8_t *buf = NULL;       // Buffer pointer reused by cleanup path.

    if (blocks_needed == 0) {
        for (int32_t i = 0; i < FS_DIRECT_COUNT; i++) {
            dst->direct[i] = -1; // Empty file has no data blocks.
        }
        dst->indirect1 = -1;
        dst->indirect2 = -1;
        dst->file_size = 0;
        return FS_OK;
    }

    buf = (uint8_t *)malloc((size_t)ctx->sb.cluster_size);
    if (!buf) {
        st = FS_ERR_NO_SPACE;
        goto cleanup; // Jump to shared rollback.
    }

    for (int32_t i = 0; i < blocks_needed; i++) {
        int32_t src_cluster = -1;
        st = fs_blockmap_get(ctx, src, i, &src_cluster);
        if (st != FS_OK) {
            goto cleanup; // Jump to shared rollback.
        }

        int64_t src_offset = fs_cluster_offset(ctx, src_cluster);
        st = fs_io_read_at(ctx, buf, (size_t)ctx->sb.cluster_size, src_offset);
        if (st != FS_OK) {
            goto cleanup; // Jump to shared rollback.
        }

        int32_t dst_cluster = -1;
        st = fs_data_block_alloc(ctx, &dst_cluster);
        if (st != FS_OK) {
            goto cleanup; // Jump to shared rollback.
        }

        st = fs_blockmap_set(ctx, dst, i, dst_cluster);
        if (st != FS_OK) {
            fs_data_block_free(ctx, dst_cluster);
            goto cleanup; // Jump to shared rollback.
        }
        mapped_blocks++;

        int64_t dst_offset = fs_cluster_offset(ctx, dst_cluster);
        st = fs_io_write_at(ctx, buf, (size_t)ctx->sb.cluster_size, dst_offset);
        if (st != FS_OK) {
            goto cleanup; // Jump to shared rollback.
        }
    }

    dst->file_size = src->file_size;

    free(buf);
    return FS_OK;

cleanup:
    free(buf); // Free buffer if it was allocated.
    if (st != FS_OK && mapped_blocks > 0) {
        dst->file_size = mapped_blocks * ctx->sb.cluster_size; // Ensure blockmap_free sees all mapped blocks.
        fs_blockmap_free(ctx, dst);
    }
    return st;
}
