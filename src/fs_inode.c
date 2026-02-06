#include "fs_inode.h"
#include "fs_bitmap.h"
#include "fs_io.h"
#include <string.h>

/* ____________________________________________________________________________

    fs_status fs_inode_alloc(fs_ctx *ctx, int is_dir, int32_t *out_inode_id)

    Allocates a free inode and initializes its default fields.
   ____________________________________________________________________________
*/
fs_status fs_inode_alloc(fs_ctx *ctx, int is_dir, int32_t *out_inode_id) {
    if (!ctx || !out_inode_id) {
        return FS_ERR_INVALID;
    }

    int32_t inode_id = -1;
    fs_status st = fs_bitmap_find_free(ctx, ctx->sb.inode_bitmap_start, ctx->sb.inode_count, &inode_id);
    if (st != FS_OK) {
        return st;
    }

    st = fs_bitmap_set(ctx, ctx->sb.inode_bitmap_start, inode_id, 1);
    if (st != FS_OK) {
        return st;
    }

    inode node;
    memset(&node, 0, sizeof(node));     // Ensure all fields are zeroed out.
    node.nodeid = inode_id;             // Inode id equals its index in the table.
    node.is_dir = is_dir ? 1 : 0;       // Store directory flag as 0/1.
    node.references = 1;                // One reference from the directory entry.
    node.indirect1 = -1;                // No single-indirect block assigned.
    node.indirect2 = -1;                // No double-indirect block assigned.
    for (int32_t i = 0; i < FS_DIRECT_COUNT; i++) {
        node.direct[i] = -1;            // Mark direct pointers as empty.
    }

    st = fs_io_write_inode(ctx, inode_id, &node);
    if (st != FS_OK) {
		fs_bitmap_set(ctx, ctx->sb.inode_bitmap_start, inode_id, 0); 	// Rollback at failure.
        return st;
    }

    *out_inode_id = inode_id;           // Return allocated inode id to caller.
    return FS_OK;
}

/* ____________________________________________________________________________

    fs_status fs_inode_free(fs_ctx *ctx, int32_t inode_id)

    Frees an inode and clears its bitmap entry.
   ____________________________________________________________________________
*/
fs_status fs_inode_free(fs_ctx *ctx, int32_t inode_id) {
    if (!ctx || inode_id < 0 || inode_id >= ctx->sb.inode_count) {
        return FS_ERR_INVALID;
    }

    inode node;
    memset(&node, 0, sizeof(node)); // Zero out inode on disk to remove stale data.
    fs_status st = fs_io_write_inode(ctx, inode_id, &node);
    if (st != FS_OK) {
        return st;
    }

    return fs_bitmap_set(ctx, ctx->sb.inode_bitmap_start, inode_id, 0);
}
