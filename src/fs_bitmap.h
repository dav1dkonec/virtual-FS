#pragma once
#include <stdint.h>
#include "fs_ctx.h"
#include "fs_errors.h"

/**
 * Reads a single bit from a bitmap stored on disk.
 * @param ctx Filesystem context with opened image.
 * @param bitmap_start Byte offset of the bitmap start.
 * @param index Bit index to read.
 * @param out_value Output value (0 or 1).
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_bitmap_get(fs_ctx *ctx, int32_t bitmap_start, int32_t index, int *out_value);

/**
 * Sets or clears a single bit in a bitmap stored on disk.
 * @param ctx Filesystem context with opened image.
 * @param bitmap_start Byte offset of the bitmap start.
 * @param index Bit index to modify.
 * @param value Value to set (0 or 1).
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_bitmap_set(fs_ctx *ctx, int32_t bitmap_start, int32_t index, int value);

/**
 * Finds the first free (0) bit in a bitmap.
 * @param ctx Filesystem context with opened image.
 * @param bitmap_start Byte offset of the bitmap start.
 * @param count Number of bits to scan.
 * @param out_index Output index of the first free bit.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_bitmap_find_free(fs_ctx *ctx, int32_t bitmap_start, int32_t count, int32_t *out_index);
