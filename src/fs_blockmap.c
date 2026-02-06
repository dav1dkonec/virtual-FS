#include "fs_blockmap.h"
#include "fs_data_block.h"
#include "fs_io.h"
#include <string.h>

/* ____________________________________________________________________________

    static fs_status fs_blockmap_read_ptr_at(fs_ctx *ctx, int32_t block_index,
                                             int32_t entry_index, int32_t *out_value)

    Reads a single pointer entry from a pointer block.
   ____________________________________________________________________________
*/
static fs_status fs_blockmap_read_ptr_at(fs_ctx *ctx, int32_t block_index,
                                         int32_t entry_index, int32_t *out_value) {
    if (!ctx || !out_value || block_index < 0 || entry_index < 0) {
        return FS_ERR_INVALID;
    }

    int64_t offset = fs_cluster_offset(ctx, block_index) + (int64_t)entry_index * (int64_t)sizeof(int32_t);
    return fs_io_read_at(ctx, out_value, sizeof(int32_t), offset);
}

/* ____________________________________________________________________________

    static fs_status fs_blockmap_write_ptr_at(fs_ctx *ctx, int32_t block_index,
                                              int32_t entry_index, int32_t value)

    Writes a single pointer entry into a pointer block.
   ____________________________________________________________________________
*/
static fs_status fs_blockmap_write_ptr_at(fs_ctx *ctx, int32_t block_index,
                                          int32_t entry_index, int32_t value) {
    if (!ctx || block_index < 0 || entry_index < 0) {
        return FS_ERR_INVALID;
    }

    int64_t offset = fs_cluster_offset(ctx, block_index) + (int64_t)entry_index * (int64_t)sizeof(int32_t);
    return fs_io_write_at(ctx, &value, sizeof(int32_t), offset);
}

/* ____________________________________________________________________________

    static fs_status fs_blockmap_fill_block(fs_ctx *ctx, int32_t block_index, uint8_t value)

    Fills an entire block with a constant byte value.
   ____________________________________________________________________________
*/
static fs_status fs_blockmap_fill_block(fs_ctx *ctx, int32_t block_index, uint8_t value) {
    if (!ctx || block_index < 0) {
        return FS_ERR_INVALID;
    }

    uint8_t buf[4096];
    memset(buf, value, sizeof(buf)); // Reused buffer for filling large regions.

    int64_t offset = fs_cluster_offset(ctx, block_index);
    int64_t remaining = ctx->sb.cluster_size;
    int64_t off = offset;
    while (remaining > 0) {
        size_t chunk = (remaining > (int64_t)sizeof(buf)) ? sizeof(buf) : (size_t)remaining;
        fs_status st = fs_io_write_at(ctx, buf, chunk, off);
        if (st != FS_OK) {
            return st;
        }
        off += (int64_t)chunk;
        remaining -= (int64_t)chunk;
    }

    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_blockmap_alloc_ptr_block(fs_ctx *ctx, int32_t *out_block)

    Allocates and initializes a pointer block for indirect references.
   ____________________________________________________________________________
*/
static fs_status fs_blockmap_alloc_ptr_block(fs_ctx *ctx, int32_t *out_block) {
    if (!ctx || !out_block) {
        return FS_ERR_INVALID;
    }

    int32_t block_index = -1;
    fs_status st = fs_data_block_alloc(ctx, &block_index);
    if (st != FS_OK) {
        return st;
    }

    st = fs_blockmap_fill_block(ctx, block_index, 0xFF); // Initialize pointer entries to -1.
    if (st != FS_OK) {
        fs_data_block_free(ctx, block_index);
        return st;
    }

    *out_block = block_index;
    return FS_OK;
}

/* ____________________________________________________________________________

    int32_t fs_blockmap_ptrs_per_block(const fs_ctx *ctx)

    Returns how many 32-bit pointers fit in one cluster.
   ____________________________________________________________________________
*/
int32_t fs_blockmap_ptrs_per_block(const fs_ctx *ctx) {
    if (!ctx || ctx->sb.cluster_size <= 0) {
        return 0;
    }
    return ctx->sb.cluster_size / (int32_t)sizeof(int32_t);
}

/* ____________________________________________________________________________

    int32_t fs_blockmap_blocks_needed(const fs_ctx *ctx, int32_t file_size)

    Returns how many data blocks are needed for a given file size.
   ____________________________________________________________________________
*/
int32_t fs_blockmap_blocks_needed(const fs_ctx *ctx, int32_t file_size) {
    if (!ctx || file_size <= 0) {
        return 0;
    }

    int64_t total = (int64_t)file_size + (int64_t)ctx->sb.cluster_size - 1; // 64-bit math avoids overflow.
    return (int32_t)(total / ctx->sb.cluster_size);
}

/* ____________________________________________________________________________

    fs_status fs_blockmap_get(fs_ctx *ctx, const inode *node, int32_t logical_index, int32_t *out_cluster)

    Gets a data block index for a logical block number.
   ____________________________________________________________________________
*/
fs_status fs_blockmap_get(fs_ctx *ctx, const inode *node, int32_t logical_index, int32_t *out_cluster) {
    if (!ctx || !node || !out_cluster || logical_index < 0) {
        return FS_ERR_INVALID;
    }

    int32_t blocks_needed = fs_blockmap_blocks_needed(ctx, node->file_size);
    if (logical_index >= blocks_needed) {
        return FS_ERR_NOT_FOUND;
    }

    int32_t ptrs_per = fs_blockmap_ptrs_per_block(ctx);
    if (ptrs_per <= 0) {
        return FS_ERR_INVALID;
    }

    if (logical_index < FS_DIRECT_COUNT) {
        if (node->direct[logical_index] < 0) {
            return FS_ERR_INVALID;
        }
        *out_cluster = node->direct[logical_index];
        return FS_OK;
    }

    int32_t index = logical_index - FS_DIRECT_COUNT;
    if (index < ptrs_per) {
        if (node->indirect1 == -1) {
            return FS_ERR_INVALID;
        }

        int32_t value = -1;
        fs_status st = fs_blockmap_read_ptr_at(ctx, node->indirect1, index, &value);
        if (st != FS_OK) {
            return st;
        }
        if (value == -1) {
            return FS_ERR_INVALID;
        }
        *out_cluster = value;
        return FS_OK;
    }

    index -= ptrs_per;
    int64_t max_indirect2 = (int64_t)ptrs_per * (int64_t)ptrs_per;
    if (index >= max_indirect2) {
        return FS_ERR_NO_SPACE;
    }
    if (node->indirect2 == -1) {
        return FS_ERR_INVALID;
    }

    int32_t outer_index = index / ptrs_per;
    int32_t inner_index = index % ptrs_per;

    int32_t inner_block = -1;
    fs_status st = fs_blockmap_read_ptr_at(ctx, node->indirect2, outer_index, &inner_block);
    if (st != FS_OK) {
        return st;
    }
    if (inner_block == -1) {
        return FS_ERR_INVALID;
    }

    int32_t value = -1;
    st = fs_blockmap_read_ptr_at(ctx, inner_block, inner_index, &value);
    if (st != FS_OK) {
        return st;
    }
    if (value == -1) {
        return FS_ERR_INVALID;
    }
    *out_cluster = value;
    return FS_OK;
}

/* ____________________________________________________________________________

    fs_status fs_blockmap_set(fs_ctx *ctx, inode *node, int32_t logical_index, int32_t cluster_index)

    Sets a data block index for a logical block number.
   ____________________________________________________________________________
*/
fs_status fs_blockmap_set(fs_ctx *ctx, inode *node, int32_t logical_index, int32_t cluster_index) {
    if (!ctx || !node || logical_index < 0 || cluster_index < 0) {
        return FS_ERR_INVALID;
    }

    int32_t ptrs_per = fs_blockmap_ptrs_per_block(ctx);
    if (ptrs_per <= 0) {
        return FS_ERR_INVALID;
    }

    int64_t max_blocks = (int64_t)FS_DIRECT_COUNT + ptrs_per + (int64_t)ptrs_per * (int64_t)ptrs_per;
    if (logical_index >= max_blocks) {
        return FS_ERR_NO_SPACE;
    }

    if (logical_index < FS_DIRECT_COUNT) {
        node->direct[logical_index] = cluster_index;
        return FS_OK;
    }

    int32_t index = logical_index - FS_DIRECT_COUNT;
    if (index < ptrs_per) {
        int new_indirect1 = 0;
        if (node->indirect1 == -1) {
            int32_t new_block = -1;
            fs_status st = fs_blockmap_alloc_ptr_block(ctx, &new_block);
            if (st != FS_OK) {
                return st;
            }
            node->indirect1 = new_block;
            new_indirect1 = 1; // Track allocation for rollback on error.
        }

        fs_status st = fs_blockmap_write_ptr_at(ctx, node->indirect1, index, cluster_index);
        if (st != FS_OK && new_indirect1) {
            fs_data_block_free(ctx, node->indirect1);
            node->indirect1 = -1;
        }
        return st;
    }

    index -= ptrs_per;
    int32_t outer_index = index / ptrs_per;
    int32_t inner_index = index % ptrs_per;

    int new_indirect2 = 0;
    if (node->indirect2 == -1) {
        int32_t new_block = -1;
        fs_status st = fs_blockmap_alloc_ptr_block(ctx, &new_block);
        if (st != FS_OK) {
            return st;
        }
        node->indirect2 = new_block;
        new_indirect2 = 1; // Track allocation for rollback on error.
    }

    int32_t inner_block = -1;
    fs_status st = fs_blockmap_read_ptr_at(ctx, node->indirect2, outer_index, &inner_block);
    if (st != FS_OK) {
        if (new_indirect2) {
            fs_data_block_free(ctx, node->indirect2);
            node->indirect2 = -1;
        }
        return st;
    }

    int new_inner = 0;
    if (inner_block == -1) {
        int32_t new_block = -1;
        st = fs_blockmap_alloc_ptr_block(ctx, &new_block);
        if (st != FS_OK) {
            if (new_indirect2) {
                fs_data_block_free(ctx, node->indirect2);
                node->indirect2 = -1;
            }
            return st;
        }
        inner_block = new_block;
        new_inner = 1;

        st = fs_blockmap_write_ptr_at(ctx, node->indirect2, outer_index, inner_block);
        if (st != FS_OK) {
            fs_data_block_free(ctx, inner_block);
            if (new_indirect2) {
                fs_data_block_free(ctx, node->indirect2);
                node->indirect2 = -1;
            }
            return st;
        }
    }

    st = fs_blockmap_write_ptr_at(ctx, inner_block, inner_index, cluster_index);
    if (st != FS_OK) {
        if (new_inner) {
            fs_data_block_free(ctx, inner_block);
            fs_blockmap_write_ptr_at(ctx, node->indirect2, outer_index, -1);
        }
        if (new_indirect2) {
            fs_data_block_free(ctx, node->indirect2);
            node->indirect2 = -1;
        }
        return st;
    }
    return FS_OK;
}

/* ____________________________________________________________________________

    fs_status fs_blockmap_free(fs_ctx *ctx, inode *node)

    Frees all data blocks and pointer blocks referenced by the inode.
   ____________________________________________________________________________
*/
fs_status fs_blockmap_free(fs_ctx *ctx, inode *node) {
    if (!ctx || !node) {
        return FS_ERR_INVALID;
    }


    int32_t ptrs_per = fs_blockmap_ptrs_per_block(ctx);
    if (ptrs_per <= 0) {
        return FS_ERR_INVALID;
    }

    int32_t blocks_needed = fs_blockmap_blocks_needed(ctx, node->file_size);
    int64_t max_blocks = (int64_t)FS_DIRECT_COUNT + ptrs_per + (int64_t)ptrs_per * (int64_t)ptrs_per;
    if (blocks_needed > max_blocks) {
        return FS_ERR_NO_SPACE;
    }
    int32_t direct_count = (blocks_needed < FS_DIRECT_COUNT) ? blocks_needed : FS_DIRECT_COUNT;

    for (int32_t i = 0; i < direct_count; i++) {
        if (node->direct[i] < 0) {
            return FS_ERR_INVALID;
        }
        fs_status st = fs_data_block_free(ctx, node->direct[i]);
        if (st != FS_OK) {
            return st;
        }
    }

    int32_t remaining = blocks_needed - direct_count;
    if (remaining > 0) {
        if (node->indirect1 == -1) {
            return FS_ERR_INVALID;
        }

        int32_t count1 = (remaining < ptrs_per) ? remaining : ptrs_per;

        for (int32_t i = 0; i < count1; i++) {
            int32_t block = -1;
            fs_status st = fs_blockmap_read_ptr_at(ctx, node->indirect1, i, &block);
            if (st != FS_OK) {
                return st;
            }
            if (block == -1) {
                return FS_ERR_INVALID;
            }

            st = fs_data_block_free(ctx, block);
            if (st != FS_OK) {
                return st;
            }
        }

        fs_status st = fs_data_block_free(ctx, node->indirect1);
        if (st != FS_OK) {
            return st;
        }

        remaining -= count1;
    }

    if (remaining > 0) {
        if (node->indirect2 == -1) {
            return FS_ERR_INVALID;
        }

        int32_t outer_needed = (remaining + ptrs_per - 1) / ptrs_per;
        for (int32_t i = 0; i < outer_needed; i++) {
            int32_t inner_block = -1;
            fs_status st = fs_blockmap_read_ptr_at(ctx, node->indirect2, i, &inner_block);
            if (st != FS_OK) {
                return st;
            }
            if (inner_block == -1) {
                return FS_ERR_INVALID;
            }

            int32_t inner_count = (remaining < ptrs_per) ? remaining : ptrs_per;
            for (int32_t j = 0; j < inner_count; j++) {
                int32_t block = -1;
                st = fs_blockmap_read_ptr_at(ctx, inner_block, j, &block);
                if (st != FS_OK) {
                    return st;
                }
                if (block == -1) {
                    return FS_ERR_INVALID;
                }

                st = fs_data_block_free(ctx, block);
                if (st != FS_OK) {
                    return st;
                }
            }

            st = fs_data_block_free(ctx, inner_block);
            if (st != FS_OK) {
                return st;
            }

            remaining -= inner_count;
        }

        fs_status st = fs_data_block_free(ctx, node->indirect2);
        if (st != FS_OK) {
            return st;
        }
    }

    for (int32_t i = 0; i < FS_DIRECT_COUNT; i++) {
        node->direct[i] = -1; // Clear direct pointers after freeing.
    }
    node->indirect1 = -1;
    node->indirect2 = -1;
    node->file_size = 0;
    return FS_OK;
}
