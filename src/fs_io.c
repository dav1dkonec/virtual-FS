#include "fs_io.h"
#include <string.h>

/* ____________________________________________________________________________

    fs_status fs_io_read_at(fs_ctx *ctx, void *buf, size_t size, int64_t offset)

    Reads raw bytes from the filesystem image at the given offset.
   ____________________________________________________________________________
*/
fs_status fs_io_read_at(fs_ctx *ctx, void *buf, size_t size, int64_t offset) {
    if (!ctx || !ctx->fp || !buf || size == 0) {
        return FS_ERR_INVALID;
    }
    if (fseek(ctx->fp, (long)offset, SEEK_SET) != 0) { // fseek expects long; image fits in that range.
        return FS_ERR_IO;
    }
    if (fread(buf, 1, size, ctx->fp) != size) {
        return FS_ERR_IO;
    }
    return FS_OK;
}

/* ____________________________________________________________________________

    fs_status fs_io_write_at(fs_ctx *ctx, const void *buf, size_t size, int64_t offset)

    Writes raw bytes to the filesystem image at the given offset.
   ____________________________________________________________________________
*/
fs_status fs_io_write_at(fs_ctx *ctx, const void *buf, size_t size, int64_t offset) {
    if (!ctx || !ctx->fp || !buf || size == 0) {
        return FS_ERR_INVALID;
    }
    if (fseek(ctx->fp, (long)offset, SEEK_SET) != 0) { // fseek expects long; image fits in that range.
        return FS_ERR_IO;
    }
    if (fwrite(buf, 1, size, ctx->fp) != size) {
        return FS_ERR_IO;
    }
    return FS_OK;
}

/* ____________________________________________________________________________

    fs_status fs_io_zero_region(fs_ctx *ctx, int64_t offset, int64_t size)

    Writes zeros to a region of the filesystem image.
   ____________________________________________________________________________
*/
fs_status fs_io_zero_region(fs_ctx *ctx, int64_t offset, int64_t size) {
    if (!ctx || !ctx->fp || size < 0) {
        return FS_ERR_INVALID;
    }

    uint8_t zero_buf[4096];
    memset(zero_buf, 0, sizeof(zero_buf)); // Reused buffer for zeroing large regions.

    int64_t remaining = size;
    int64_t off = offset;
    while (remaining > 0) {
        size_t chunk = (remaining > (int64_t)sizeof(zero_buf)) ? sizeof(zero_buf) : (size_t)remaining;
        fs_status st = fs_io_write_at(ctx, zero_buf, chunk, off);
        if (st != FS_OK) {
            return st;
        }
        off += (int64_t)chunk;
        remaining -= (int64_t)chunk;
    }

    return FS_OK;
}

/* ____________________________________________________________________________

    int64_t fs_cluster_offset(const fs_ctx *ctx, int32_t cluster_index)

    Computes byte offset of a cluster within the data area.
   ____________________________________________________________________________
*/
int64_t fs_cluster_offset(const fs_ctx *ctx, int32_t cluster_index) {
    if (!ctx) {
        return -1;
    }
    return (int64_t)ctx->sb.data_start + (int64_t)cluster_index * (int64_t)ctx->sb.cluster_size; // 64-bit math prevents overflow.
}

/* ____________________________________________________________________________

    int64_t fs_inode_offset(const fs_ctx *ctx, int32_t inode_id)

    Computes byte offset of an inode within the inode table.
   ____________________________________________________________________________
*/
int64_t fs_inode_offset(const fs_ctx *ctx, int32_t inode_id) {
    if (!ctx) {
        return -1;
    }
    return (int64_t)ctx->sb.inode_table_start + (int64_t)inode_id * (int64_t)sizeof(inode); // 64-bit math prevents overflow.
}

/* ____________________________________________________________________________

    fs_status fs_io_read_superblock(fs_ctx *ctx)

    Reads the superblock from disk into the context.
   ____________________________________________________________________________
*/
fs_status fs_io_read_superblock(fs_ctx *ctx) {
    if (!ctx) {
        return FS_ERR_INVALID;
    }
    return fs_io_read_at(ctx, &ctx->sb, sizeof(ctx->sb), 0);
}

/* ____________________________________________________________________________

    fs_status fs_io_write_superblock(fs_ctx *ctx)

    Writes the superblock from the context to disk.
   ____________________________________________________________________________
*/
fs_status fs_io_write_superblock(fs_ctx *ctx) {
    if (!ctx) {
        return FS_ERR_INVALID;
    }
    return fs_io_write_at(ctx, &ctx->sb, sizeof(ctx->sb), 0);
}

/* ____________________________________________________________________________

    fs_status fs_io_read_inode(fs_ctx *ctx, int32_t inode_id, inode *out)

    Reads a single inode from the inode table.
   ____________________________________________________________________________
*/
fs_status fs_io_read_inode(fs_ctx *ctx, int32_t inode_id, inode *out) {
    if (!ctx || !out) {
        return FS_ERR_INVALID;
    }
    return fs_io_read_at(ctx, out, sizeof(*out), fs_inode_offset(ctx, inode_id));
}

/* ____________________________________________________________________________

    fs_status fs_io_write_inode(fs_ctx *ctx, int32_t inode_id, const inode *in)

    Writes a single inode into the inode table.
   ____________________________________________________________________________
*/
fs_status fs_io_write_inode(fs_ctx *ctx, int32_t inode_id, const inode *in) {
    if (!ctx || !in) {
        return FS_ERR_INVALID;
    }
    return fs_io_write_at(ctx, in, sizeof(*in), fs_inode_offset(ctx, inode_id));
}
