#include "fs_bitmap.h"
#include "fs_io.h"
#include <stdint.h>

/* ____________________________________________________________________________

    static uint8_t fs_bitmap_mask(int32_t index)

    Returns the bit mask for a bitmap index using MSB-first bit order.
   ____________________________________________________________________________
*/
static uint8_t fs_bitmap_mask(int32_t index) {
    return (uint8_t)(1u << (7 - (index & 7))); // Index 0 maps to bit 7 (0x80), like in the example bitmap (example_v02 - main.c).
}

/* ____________________________________________________________________________

    fs_status fs_bitmap_get(fs_ctx *ctx, int32_t bitmap_start, int32_t index, int *out_value)

    Reads a bit value from a bitmap stored in the filesystem image.
   ____________________________________________________________________________
*/
fs_status fs_bitmap_get(fs_ctx *ctx, int32_t bitmap_start, int32_t index, int *out_value) {
    if (!ctx || !out_value || index < 0) {
        return FS_ERR_INVALID;
    }

    int64_t byte_offset = (int64_t)bitmap_start + (int64_t)(index / 8); // Locate byte containing the requested bit.
    uint8_t byte = 0;
    fs_status st = fs_io_read_at(ctx, &byte, sizeof(byte), byte_offset);
    if (st != FS_OK) {
        return st;
    }

    uint8_t mask = fs_bitmap_mask(index);
    *out_value = (byte & mask) ? 1 : 0; // Convert bit to 0/1 for callers.
    return FS_OK;
}

/* ____________________________________________________________________________

    fs_status fs_bitmap_set(fs_ctx *ctx, int32_t bitmap_start, int32_t index, int value)

    Sets or clears a bit value in a bitmap stored in the filesystem image.
   ____________________________________________________________________________
*/
fs_status fs_bitmap_set(fs_ctx *ctx, int32_t bitmap_start, int32_t index, int value) {
    if (!ctx || index < 0 || (value != 0 && value != 1)) {
        return FS_ERR_INVALID;
    }

    int64_t byte_offset = (int64_t)bitmap_start + (int64_t)(index / 8); // Locate byte containing the target bit.
    uint8_t byte = 0;
    fs_status st = fs_io_read_at(ctx, &byte, sizeof(byte), byte_offset);
    if (st != FS_OK) {
        return st;
    }

    uint8_t mask = fs_bitmap_mask(index);
    if (value) {
        byte |= mask;  // Set bit as used.
    } else {
        byte &= (uint8_t)~mask; // Clear bit as free.
    }

    return fs_io_write_at(ctx, &byte, sizeof(byte), byte_offset);
}

/* ____________________________________________________________________________

    fs_status fs_bitmap_find_free(fs_ctx *ctx, int32_t bitmap_start, int32_t count, int32_t *out_index)

    Scans a bitmap for the first zero bit and returns its index.
   ____________________________________________________________________________
*/
fs_status fs_bitmap_find_free(fs_ctx *ctx, int32_t bitmap_start, int32_t count, int32_t *out_index) {
    if (!ctx || !out_index || count <= 0) {
        return FS_ERR_INVALID;
    }

    int32_t byte_count = (count + 7) / 8; // Round up to cover all bits.
    for (int32_t byte_index = 0; byte_index < byte_count; byte_index++) {
        int64_t byte_offset = (int64_t)bitmap_start + byte_index;
        uint8_t byte = 0;
        fs_status st = fs_io_read_at(ctx, &byte, sizeof(byte), byte_offset);
        if (st != FS_OK) {
            return st;
        }

        if (byte == 0xFF) {
            continue; // All bits used in this byte, skip quickly.
        }

        for (int32_t bit = 0; bit < 8; bit++) {
            int32_t index = byte_index * 8 + bit;
            if (index >= count) {
                break; // Do not scan beyond requested bit count.
            }
            uint8_t mask = (uint8_t)(1u << (7 - bit)); // MSB-first bit order.
            if ((byte & mask) == 0) {
                *out_index = index; // First free bit found.
                return FS_OK;
            }
        }
    }

    return FS_ERR_NO_SPACE; // No free bit was found in the scanned range.
}
