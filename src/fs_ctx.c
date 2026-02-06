#include "fs_ctx.h"
#include "fs_io.h"
#include <string.h>

/* ____________________________________________________________________________

    fs_status fs_ctx_open(fs_ctx *ctx, const char *path, const char *mode)

    Opens the filesystem image and initializes the runtime context.
   ____________________________________________________________________________
*/
fs_status fs_ctx_open(fs_ctx *ctx, const char *path, const char *mode) {
    if (!ctx || !path || !mode) {
        return FS_ERR_INVALID;
    }
    memset(ctx, 0, sizeof(*ctx)); // Ensure context fields start in a clean state.
    ctx->fp = fopen(path, mode);
    if (!ctx->fp) {
        return FS_ERR_IO;
    }

    if (fseek(ctx->fp, 0, SEEK_END) == 0) { // Check if the image already has a superblock.
        long size = ftell(ctx->fp);
        if (size >= FS_SUPERBLOCK_SIZE) {
            if (fs_io_read_superblock(ctx) == FS_OK) {
                static const char sig[FS_SIGNATURE_LEN] = "== ext ==";
                if (memcmp(ctx->sb.signature, sig, FS_SIGNATURE_LEN) == 0) {
                    ctx->cwd_inode = 0; // Start in root if the image is valid.
                } else {
                    memset(&ctx->sb, 0, sizeof(ctx->sb)); // Treat unknown images as unformatted.
                }
            }
        }
        fseek(ctx->fp, 0, SEEK_SET); // Restore position after size check.
    }

    return FS_OK;
}

/* ____________________________________________________________________________

    fs_status fs_ctx_close(fs_ctx *ctx)

    Closes the filesystem image and clears the context handle.
   ____________________________________________________________________________
*/
fs_status fs_ctx_close(fs_ctx *ctx) {
    if (!ctx || !ctx->fp) {
        return FS_ERR_INVALID;
    }
    if (fclose(ctx->fp) != 0) {
        return FS_ERR_IO;
    }
    ctx->fp = NULL; // Prevent accidental reuse after close.
    return FS_OK;
}
