#include "fs_cmd.h"
#include "fs_bitmap.h"
#include "fs_blockmap.h"
#include "fs_data_block.h"
#include "fs_dir.h"
#include "fs_file.h"
#include "fs_inode.h"
#include "fs_layout.h"
#include "fs_io.h"
#include "fs_path.h"
#include "fs_types.h"
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <stdio.h>

/* ____________________________________________________________________________

    static fs_status fs_parse_size_bytes(const char *token, int32_t *out_size)

    Parses a size token like "600MB" into bytes (base-2 units).
   ____________________________________________________________________________
*/
static fs_status fs_parse_size_bytes(const char *token, int32_t *out_size) {
    if (!token || !out_size) {
        return FS_ERR_INVALID;
    }

    char *end = NULL;
    long value = strtol(token, &end, 10);
    if (value <= 0) {
        return FS_ERR_INVALID;
    }

    int64_t mult = 1;
    if (end && *end) {
        char c0 = (char)toupper((unsigned char)end[0]);
        char c1 = (char)toupper((unsigned char)end[1]);
        char c2 = (char)toupper((unsigned char)end[2]);

        if (c0 == 'B') {
            mult = 1; // Explicit bytes suffix.
        } else if (c0 == 'K' && (c1 == '\0' || c1 == 'B')) {
            mult = 1024LL; // KiB
        } else if (c0 == 'M' && (c1 == '\0' || c1 == 'B')) {
            mult = 1024LL * 1024LL; // MiB
        } else if (c0 == 'G' && (c1 == '\0' || c1 == 'B')) {
            mult = 1024LL * 1024LL * 1024LL; // GiB
        } else if (c0 == 'K' && c1 == 'I' && (c2 == '\0' || c2 == 'B')) {
            mult = 1024LL; // KiB
        } else if (c0 == 'M' && c1 == 'I' && (c2 == '\0' || c2 == 'B')) {
            mult = 1024LL * 1024LL; // MiB
        } else if (c0 == 'G' && c1 == 'I' && (c2 == '\0' || c2 == 'B')) {
            mult = 1024LL * 1024LL * 1024LL; // GiB
        } else {
            return FS_ERR_INVALID;
        }
    }

    int64_t size = (int64_t)value * mult;
    if (size <= 0 || size > INT32_MAX) {
        return FS_ERR_INVALID;
    }

    *out_size = (int32_t)size;
    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_resize_image(fs_ctx *ctx, int32_t size)

    Resizes the filesystem image file to the requested size.
   ____________________________________________________________________________
*/
static fs_status fs_resize_image(fs_ctx *ctx, int32_t size) {
    if (!ctx || !ctx->fp || size <= 0) {
        return FS_ERR_INVALID;
    }

    if (fseek(ctx->fp, 0, SEEK_END) != 0) { // Seek to end to determine current file size.
        return FS_ERR_IO;
    }
    long current_size = ftell(ctx->fp);
    if (current_size < 0) {
        return FS_ERR_IO;
    }
    if ((int64_t)current_size > size) {
        return FS_ERR_SHRINK; // Do not shrink existing image to avoid data loss.
    }
    if ((int64_t)current_size == size) {
        return FS_OK; // Size already matches requested value.
    }

    if (fseek(ctx->fp, (long)(size - 1), SEEK_SET) != 0) { // Seek to last byte to set file size.
        return FS_ERR_IO;
    }

    if (fputc(0, ctx->fp) == EOF) { // Write a single zero byte to commit the size.
        return FS_ERR_IO;
    }

    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_host_file_size(FILE *fp, int32_t *out_size)

    Returns the size of a host file stream and rewinds it to the beginning.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_host_file_size(FILE *fp, int32_t *out_size) {
    if (!fp || !out_size) {
        return FS_ERR_INVALID;
    }

    if (fseek(fp, 0, SEEK_END) != 0) { // Seek to end to determine file size.
        return FS_ERR_IO;
    }

    long size = ftell(fp);
    if (size < 0 || size > INT32_MAX) {
        return FS_ERR_INVALID;
    }

    if (fseek(fp, 0, SEEK_SET) != 0) { // Rewind so reading starts at the beginning.
        return FS_ERR_IO;
    }

    *out_size = (int32_t)size;
    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_basename(const char *path, char *out_name)

    Extracts the last component from a path into a fixed-size name buffer.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_basename(const char *path, char *out_name) {
    if (!path || !out_name) {
        return FS_ERR_INVALID;
    }

    size_t len = strlen(path);
    if (len == 0) {
        return FS_ERR_INVALID;
    }

    while (len > 1 && path[len - 1] == '/') {
        len--; // Trim trailing slashes but keep root "/" intact.
    }
    if (len == 1 && path[0] == '/') {
        return FS_ERR_INVALID; // Root has no basename for an entry.
    }

    const char *start = path;
    for (size_t i = 0; i < len; i++) {
        if (path[i] == '/') {
            start = path + i + 1; // Keep last slash position.
        }
    }

    size_t name_len = len - (size_t)(start - path);
    if (name_len == 0 || name_len >= FS_NAME_LEN) {
        return FS_ERR_INVALID;
    }
    if ((name_len == 1 && start[0] == '.') ||
        (name_len == 2 && start[0] == '.' && start[1] == '.')) {
        return FS_ERR_INVALID; // Disallow "." and ".." as real entry names.
    }

    memset(out_name, 0, FS_NAME_LEN);           // Ensure output buffer is clean.
    strncpy(out_name, start, name_len);         // Copy basename into fixed buffer.
    out_name[name_len] = '\0';
    return FS_OK;
}

/* ____________________________________________________________________________

    static int fs_cmd_popcount(uint8_t byte)

    Counts the number of set bits in a byte.
   ____________________________________________________________________________
*/
static int fs_cmd_popcount(uint8_t byte) {
    int count = 0;
    for (int bit = 0; bit < 8; bit++) {
        if (byte & (uint8_t)(1u << bit)) {
            count++;
        }
    }
    return count;
}

/* ____________________________________________________________________________

    static void fs_cmd_format_size(int32_t bytes, char *out, size_t out_len)

    Formats byte size into B/KB/MB using decimal thresholds.
   ____________________________________________________________________________
*/
static void fs_cmd_format_size(int32_t bytes, char *out, size_t out_len) {
    if (!out || out_len == 0) {
        return;
    }

    int64_t value = bytes;
    if (value < 0) {
        value = 0;
    }

    if (value < 1000) {
        snprintf(out, out_len, "%lld B", (long long)value);
    } else if (value < 1000000) {
        snprintf(out, out_len, "%lld KB", (long long)(value / 1000));
    } else {
        snprintf(out, out_len, "%lld MB", (long long)(value / 1000000));
    }
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_count_used_bits(fs_ctx *ctx, int32_t bitmap_start,
                                            int32_t count, int32_t *out_used)

    Counts how many bits are set in a bitmap region.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_count_used_bits(fs_ctx *ctx, int32_t bitmap_start,
                                        int32_t count, int32_t *out_used) {
    if (!ctx || !out_used || count < 0) {
        return FS_ERR_INVALID;
    }

    int32_t byte_count = (count + 7) / 8;
    int32_t used = 0;
    for (int32_t byte_index = 0; byte_index < byte_count; byte_index++) {
        uint8_t byte = 0;
        int64_t offset = (int64_t)bitmap_start + byte_index;
        fs_status st = fs_io_read_at(ctx, &byte, sizeof(byte), offset);
        if (st != FS_OK) {
            return st;
        }

        if (byte_index == byte_count - 1 && (count % 8) != 0) {
            int valid = count % 8;
            uint8_t mask = (uint8_t)(0xFFu << (8 - valid)); // Keep MSB-first valid bits.
            byte &= mask;
        }

        used += fs_cmd_popcount(byte);
    }

    *out_used = used;
    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_resolve_destination(fs_ctx *ctx, const char *path, const char *fallback_name, int32_t *out_parent, char *out_name, int *out_exists, int32_t *out_inode, int *out_is_dir)

    Resolves destination path to a parent directory and target name.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_resolve_destination(fs_ctx *ctx, const char *path, const char *fallback_name, int32_t *out_parent, char *out_name, int *out_exists, int32_t *out_inode, int *out_is_dir) {
    if (!ctx || !path || !out_parent || !out_name || !out_exists || !out_inode || !out_is_dir) {
        return FS_ERR_INVALID;
    }

    *out_exists = 0;
    *out_inode = -1;
    *out_is_dir = 0;

    int32_t resolved = -1;
    fs_status st = fs_path_resolve(ctx, path, &resolved);
    if (st == FS_OK) {
        inode node;
        st = fs_io_read_inode(ctx, resolved, &node);
        if (st != FS_OK) {
            return st;
        }

        if (node.is_dir) {
            if (!fallback_name || (int32_t)strlen(fallback_name) >= FS_NAME_LEN) {
                return FS_ERR_INVALID;
            }

            memset(out_name, 0, FS_NAME_LEN);            // Ensure output buffer is clean.
            strncpy(out_name, fallback_name, FS_NAME_LEN - 1);
            *out_parent = resolved;

            int32_t child = -1;
            st = fs_dir_find(ctx, resolved, out_name, &child);
            if (st == FS_OK) {
                inode child_node;
                st = fs_io_read_inode(ctx, child, &child_node);
                if (st != FS_OK) {
                    return st;
                }
                *out_exists = 1;
                *out_inode = child;
                *out_is_dir = child_node.is_dir ? 1 : 0;
                return FS_OK;
            }
            if (st == FS_ERR_NOT_FOUND) {
                return FS_OK; // Destination is a directory, entry does not exist yet.
            }
            return st;
        }

        st = fs_path_resolve_parent(ctx, path, out_parent, out_name);
        if (st != FS_OK) {
            return st;
        }

        *out_exists = 1;
        *out_inode = resolved;
        *out_is_dir = 0;
        return FS_OK;
    }

    st = fs_path_resolve_parent(ctx, path, out_parent, out_name);
    if (st != FS_OK) {
        return st;
    }

    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_remove_file_entry(fs_ctx *ctx, int32_t parent_inode, const char *name, int32_t inode_id)

    Removes a file entry and frees its inode and data blocks.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_remove_file_entry(fs_ctx *ctx, int32_t parent_inode, const char *name, int32_t inode_id) {
    if (!ctx || !name) {
        return FS_ERR_INVALID;
    }

    inode node;
    fs_status st = fs_io_read_inode(ctx, inode_id, &node);
    if (st != FS_OK) {
        return st;
    }
    if (node.is_dir) {
        return FS_ERR_INVALID; // Reject removal of directories in file removal path.
    }

    st = fs_dir_remove(ctx, parent_inode, name);
    if (st != FS_OK) {
        return st;
    }

    st = fs_file_free_blocks(ctx, &node);
    if (st != FS_OK) {
        return st;
    }

    return fs_inode_free(ctx, inode_id);
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_load(fs_ctx *ctx, const char *path)

    Executes commands from a host file line by line.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_load(fs_ctx *ctx, const char *path) {
    if (!ctx || !path) {
        return FS_ERR_INVALID;
    }

    FILE *fp = fopen(path, "r");
    if (!fp) {
        return FS_ERR_NOT_FOUND;
    }

    char line[FS_LINE_LEN];
    while (fgets(line, sizeof(line), fp)) {
        fs_cmd_execute(ctx, line); // Execute command lines
    }

    fclose(fp);
    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_format(fs_ctx *ctx, const char *size_token)

    Formats the image with a fresh filesystem layout and root directory.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_format(fs_ctx *ctx, const char *size_token) {
    if (!ctx || !size_token) {
        return FS_ERR_INVALID;
    }

    int32_t disk_size = 0;
    fs_status st = fs_parse_size_bytes(size_token, &disk_size);
    if (st != FS_OK) {
        return st;
    }

    fs_layout layout;
    st = fs_layout_compute(disk_size, FS_CLUSTER_SIZE_DEFAULT, &layout);
    if (st != FS_OK) {
        return st;
    }

    superblock sb;
    st = fs_superblock_init(&sb, disk_size, FS_CLUSTER_SIZE_DEFAULT);
    if (st != FS_OK) {
        return st;
    }
    snprintf(sb.volume_descriptor, sizeof(sb.volume_descriptor),
             "ZOS_FS - 2026");

    ctx->sb = sb; // Store superblock in context before doing I/O.

    st = fs_resize_image(ctx, disk_size);
    if (st != FS_OK) {
        return st;
    }

    uint8_t sb_buf[FS_SUPERBLOCK_SIZE];
    memset(sb_buf, 0, sizeof(sb_buf));       // Zero-fill reserved superblock area.
    memcpy(sb_buf, &sb, sizeof(sb));         // Copy superblock struct to the front of the buffer.
    st = fs_io_write_at(ctx, sb_buf, sizeof(sb_buf), 0);
    if (st != FS_OK) {
        return st;
    }

    st = fs_io_zero_region(ctx, sb.inode_bitmap_start, layout.inode_bitmap_size);
    if (st != FS_OK) {
        return st;
    }

    st = fs_io_zero_region(ctx, sb.data_block_bitmap_start, layout.data_block_bitmap_size);
    if (st != FS_OK) {
        return st;
    }

    st = fs_io_zero_region(ctx, sb.inode_table_start, layout.inode_table_size);
    if (st != FS_OK) {
        return st;
    }

    int32_t root_inode_id = -1;
    st = fs_inode_alloc(ctx, 1, &root_inode_id);
    if (st != FS_OK) {
        return st;
    }
    if (root_inode_id != 0) {
        return FS_ERR_INVALID; // Root inode must be the first inode.
    }

    int32_t root_block = -1;
    st = fs_data_block_alloc(ctx, &root_block);
    if (st != FS_OK) {
        return st;
    }

    inode root;
    memset(&root, 0, sizeof(root));               // Start with clean inode content.
    root.nodeid = root_inode_id;                  // Root inode id.
    root.is_dir = 1;                              // Root is a directory.
    root.references = 1;                          // One link from the directory tree.
    root.file_size = (int32_t)(2 * sizeof(dir_entry)); // "." and ".." entries.
    for (int32_t i = 0; i < FS_DIRECT_COUNT; i++) {
        root.direct[i] = -1;                      // Mark unused direct pointers as empty.
    }
    root.direct[0] = root_block;                  // First data block holds root directory entries.
    root.indirect1 = -1;                          // No indirect blocks for root directory.
    root.indirect2 = -1;                          // No indirect blocks for root directory.

    st = fs_io_write_inode(ctx, root_inode_id, &root);
    if (st != FS_OK) {
        return st;
    }

    dir_entry entries[2];
    memset(entries, 0, sizeof(entries));          // Clear entries before setting names.
    entries[0].inode = root_inode_id;
    strncpy(entries[0].name, ".", FS_NAME_LEN - 1);
    entries[1].inode = root_inode_id;
    strncpy(entries[1].name, "..", FS_NAME_LEN - 1);

    int64_t root_offset = fs_cluster_offset(ctx, root_block);
    uint8_t dir_buf[FS_CLUSTER_SIZE_DEFAULT];
    memset(dir_buf, 0, sizeof(dir_buf));          // Ensure unused directory slots are zeroed.
    memcpy(dir_buf, entries, sizeof(entries));

    st = fs_io_write_at(ctx, dir_buf, sizeof(dir_buf), root_offset);
    if (st != FS_OK) {
        return st;
    }

    ctx->cwd_inode = root_inode_id;               // Set current working directory to root.
    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_mkdir(fs_ctx *ctx, const char *path)

    Creates a new directory at the given path.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_mkdir(fs_ctx *ctx, const char *path) {
    if (!ctx || !path) {
        return FS_ERR_INVALID;
    }
    if (memcmp(ctx->sb.signature, "== ext ==", FS_SIGNATURE_LEN) != 0) {
        return FS_ERR_INVALID; // Reject operations on unformatted images.
    }

    int32_t parent_inode = -1;
    char name[FS_NAME_LEN];
    fs_status st = fs_path_resolve_parent(ctx, path, &parent_inode, name);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    inode parent;
    st = fs_io_read_inode(ctx, parent_inode, &parent);
    if (st != FS_OK) {
        return st;
    }
    if (!parent.is_dir) {
        return FS_ERR_NOT_FOUND;
    }

    int32_t new_inode_id = -1;
    st = fs_inode_alloc(ctx, 1, &new_inode_id);
    if (st != FS_OK) {
        return st;
    }

    int32_t new_block = -1;
    st = fs_data_block_alloc(ctx, &new_block);
    if (st != FS_OK) {
        fs_inode_free(ctx, new_inode_id);
        return st;
    }

    inode new_dir;
    memset(&new_dir, 0, sizeof(new_dir));              // Ensure clean inode content.
    new_dir.nodeid = new_inode_id;
    new_dir.is_dir = 1;
    new_dir.references = 1;
    new_dir.file_size = (int32_t)(2 * sizeof(dir_entry)); // "." and ".." entries.
    for (int32_t i = 0; i < FS_DIRECT_COUNT; i++) {
        new_dir.direct[i] = -1;                        // Mark unused direct pointers as empty.
    }
    new_dir.direct[0] = new_block;
    new_dir.indirect1 = -1;                            // No indirect blocks for new directory.
    new_dir.indirect2 = -1;                            // No indirect blocks for new directory.

    st = fs_io_write_inode(ctx, new_inode_id, &new_dir);
    if (st != FS_OK) {
        fs_data_block_free(ctx, new_block);
        fs_inode_free(ctx, new_inode_id);
        return st;
    }

    dir_entry entries[2];
    memset(entries, 0, sizeof(entries));               // Clear entries before setting names.
    entries[0].inode = new_inode_id;
    strncpy(entries[0].name, ".", FS_NAME_LEN - 1);
    entries[1].inode = parent_inode;
    strncpy(entries[1].name, "..", FS_NAME_LEN - 1);

    int64_t dir_offset = fs_cluster_offset(ctx, new_block);
    st = fs_io_zero_region(ctx, dir_offset, ctx->sb.cluster_size);
    if (st != FS_OK) {
        fs_data_block_free(ctx, new_block);
        fs_inode_free(ctx, new_inode_id);
        return st;
    }

    st = fs_io_write_at(ctx, entries, sizeof(entries), dir_offset);
    if (st != FS_OK) {
        fs_data_block_free(ctx, new_block);
        fs_inode_free(ctx, new_inode_id);
        return st;
    }

    st = fs_dir_add(ctx, parent_inode, name, new_inode_id);
    if (st != FS_OK) {
        fs_data_block_free(ctx, new_block);
        fs_inode_free(ctx, new_inode_id);
        return st;
    }

    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_is_dir_empty(fs_ctx *ctx, const inode *dir)

    Checks whether a directory contains only "." and ".." entries.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_is_dir_empty(fs_ctx *ctx, const inode *dir) {
    if (!ctx || !dir) {
        return FS_ERR_INVALID;
    }
    if (!dir->is_dir) {
        return FS_ERR_INVALID;
    }

    int32_t total_entries = dir->file_size / (int32_t)sizeof(dir_entry);
    for (int32_t entry_index = 0; entry_index < total_entries; entry_index++) {
        dir_entry entry;
        fs_status st = fs_dir_read_entry(ctx, dir, entry_index, &entry);
        if (st != FS_OK) {
            return st;
        }
        if (entry.name[0] == '\0') {
            continue; // Empty slot.
        }
        if (strcmp(entry.name, ".") == 0 || strcmp(entry.name, "..") == 0) {
            continue; // Allowed entries in an empty directory.
        }
        return FS_ERR_NOT_EMPTY;
    }

    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_rmdir(fs_ctx *ctx, const char *path)

    Removes an empty directory at the given path.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_rmdir(fs_ctx *ctx, const char *path) {
    if (!ctx || !path) {
        return FS_ERR_INVALID;
    }

    int32_t parent_inode = -1;
    char name[FS_NAME_LEN];
    fs_status st = fs_path_resolve_parent(ctx, path, &parent_inode, name);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    int32_t dir_inode = -1;
    st = fs_dir_find(ctx, parent_inode, name, &dir_inode);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    inode dir;
    st = fs_io_read_inode(ctx, dir_inode, &dir);
    if (st != FS_OK) {
        return st;
    }
    if (!dir.is_dir) {
        return FS_ERR_NOT_FOUND;
    }

    st = fs_cmd_is_dir_empty(ctx, &dir);
    if (st != FS_OK) {
        return st;
    }

    st = fs_dir_remove(ctx, parent_inode, name);
    if (st != FS_OK) {
        return st;
    }

    int32_t used_blocks = (dir.file_size + ctx->sb.cluster_size - 1) / ctx->sb.cluster_size;
    for (int32_t i = 0; i < used_blocks && i < FS_DIRECT_COUNT; i++) {
        fs_data_block_free(ctx, dir.direct[i]);
    }

    return fs_inode_free(ctx, dir_inode);
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_rm(fs_ctx *ctx, const char *path)

    Removes a file at the given path.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_rm(fs_ctx *ctx, const char *path) {
    if (!ctx || !path) {
        return FS_ERR_INVALID;
    }

    int32_t parent_inode = -1;
    char name[FS_NAME_LEN];
    fs_status st = fs_path_resolve_parent(ctx, path, &parent_inode, name);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    int32_t inode_id = -1;
    st = fs_dir_find(ctx, parent_inode, name, &inode_id);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    return fs_cmd_remove_file_entry(ctx, parent_inode, name, inode_id);
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_cat(fs_ctx *ctx, const char *path)

    Prints the contents of a file to stdout.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_cat(fs_ctx *ctx, const char *path) {
    if (!ctx || !path) {
        return FS_ERR_INVALID;
    }

    int32_t inode_id = -1;
    fs_status st = fs_path_resolve(ctx, path, &inode_id);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    inode node;
    st = fs_io_read_inode(ctx, inode_id, &node);
    if (st != FS_OK) {
        return st;
    }
    if (node.is_dir) {
        return FS_ERR_NOT_FOUND;
    }

    return fs_file_read_to_stream(ctx, &node, stdout);
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_info(fs_ctx *ctx, const char *path)

    Prints information about a file or directory inode.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_info(fs_ctx *ctx, const char *path) {
    if (!ctx || !path) {
        return FS_ERR_INVALID;
    }

    int32_t inode_id = -1;
    fs_status st = fs_path_resolve(ctx, path, &inode_id);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    inode node;
    st = fs_io_read_inode(ctx, inode_id, &node);
    if (st != FS_OK) {
        return st;
    }

    char name[FS_NAME_LEN];
    if (strcmp(path, "/") == 0) {
        strncpy(name, "/", FS_NAME_LEN - 1); // Use "/" as a display name for root.
        name[FS_NAME_LEN - 1] = '\0';
    } else {
        st = fs_cmd_basename(path, name);
        if (st != FS_OK) {
            return st;
        }
    }

    char size_text[32];
    fs_cmd_format_size(node.file_size, size_text, sizeof(size_text));

    int32_t total_blocks = fs_blockmap_blocks_needed(ctx, node.file_size);
    int32_t ptrs_per = fs_blockmap_ptrs_per_block(ctx);
    int32_t direct_count = (total_blocks < FS_DIRECT_COUNT) ? total_blocks : FS_DIRECT_COUNT;
    int32_t indirect1_count = 0;
    if (total_blocks > direct_count) {
        int32_t remaining = total_blocks - direct_count;
        indirect1_count = (remaining < ptrs_per) ? remaining : ptrs_per;
    }
    int32_t indirect2_count = total_blocks - direct_count - indirect1_count;

    printf("%s - %s - i-uzel %d - prime odkazy", name, size_text, inode_id);
    for (int32_t i = 0; i < direct_count; i++) {
        printf("%s%d", (i == 0) ? " " : ", ", node.direct[i]);
    }

    if (indirect1_count > 0) {
        printf(" - neprime1");
        int32_t shown = (indirect1_count < 2) ? indirect1_count : 2;
        for (int32_t i = 0; i < shown; i++) {
            int32_t cluster = -1;
            fs_status st = fs_blockmap_get(ctx, &node, direct_count + i, &cluster);
            if (st != FS_OK) {
                return st;
            }
            printf("%s%d", (i == 0) ? " " : ", ", cluster);
        }
        if (indirect1_count > shown) {
            printf(" +%d dalsich", indirect1_count - shown);
        }
    }

    if (indirect2_count > 0) {
        printf(" - neprime2");
        int32_t start = direct_count + indirect1_count;
        int32_t shown = (indirect2_count < 2) ? indirect2_count : 2;
        for (int32_t i = 0; i < shown; i++) {
            int32_t cluster = -1;
            fs_status st = fs_blockmap_get(ctx, &node, start + i, &cluster);
            if (st != FS_OK) {
                return st;
            }
            printf("%s%d", (i == 0) ? " " : ", ", cluster);
        }
        if (indirect2_count > shown) {
            printf(" +%d dalsich", indirect2_count - shown);
        }
    }

    printf("\n");
    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_statfs(fs_ctx *ctx)

    Prints filesystem statistics such as sizes and usage counts.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_statfs(fs_ctx *ctx) {
    if (!ctx) {
        return FS_ERR_INVALID;
    }

    int32_t used_inodes = 0;
    fs_status st = fs_cmd_count_used_bits(ctx, ctx->sb.inode_bitmap_start, ctx->sb.inode_count, &used_inodes);
    if (st != FS_OK) {
        return st;
    }

    int32_t used_blocks = 0;
    st = fs_cmd_count_used_bits(ctx, ctx->sb.data_block_bitmap_start, ctx->sb.cluster_count, &used_blocks);
    if (st != FS_OK) {
        return st;
    }

    int32_t dir_count = 0;
    for (int32_t i = 0; i < ctx->sb.inode_count; i++) {
        int used = 0;
        st = fs_bitmap_get(ctx, ctx->sb.inode_bitmap_start, i, &used);
        if (st != FS_OK) {
            return st;
        }
        if (!used) {
            continue; // Skip free inodes.
        }

        inode node;
        st = fs_io_read_inode(ctx, i, &node);
        if (st != FS_OK) {
            return st;
        }
        if (node.is_dir) {
            dir_count++;
        }
    }


    int32_t cc = ctx->sb.cluster_count;
    int32_t cu = used_blocks;
    int32_t ic = ctx->sb.inode_count;
    int32_t iu = used_inodes;

    double pct_block = (cc > 0) ? (100.0 * (double)cu) / (double)cc : 0.0;
    double pct_inodes = (ic > 0) ? (100.0 * (double)iu) / (double)ic : 0.0;

    char size_text[32];
    fs_cmd_format_size(ctx->sb.disk_size, size_text, sizeof(size_text));

    printf("VOLUME %s\n", ctx->sb.volume_descriptor);
    printf("SIZE %s\n", size_text);
    printf("BLOCKS %d; used %d (%.2f %%)\n", ctx->sb.cluster_count, used_blocks, pct_block);
    printf("INODES %d; used %d (%.2f %%)\n", ctx->sb.inode_count, used_inodes, pct_inodes);
    printf("DIRS %d\n", dir_count);
    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_incp(fs_ctx *ctx, const char *src_path, const char *dst_path)

    Copies a host file into the filesystem.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_incp(fs_ctx *ctx, const char *src_path, const char *dst_path) {
    if (!ctx || !src_path || !dst_path) {
        return FS_ERR_INVALID;
    }

    FILE *in = fopen(src_path, "rb");
    if (!in) {
        return FS_ERR_NOT_FOUND;
    }

    int32_t size = 0;
    fs_status st = fs_cmd_host_file_size(in, &size);
    if (st != FS_OK) {
        fclose(in);
        return st;
    }

    char src_name[FS_NAME_LEN];
    st = fs_cmd_basename(src_path, src_name);
    if (st != FS_OK) {
        fclose(in);
        return st;
    }

    int32_t parent_inode = -1;
    char name[FS_NAME_LEN];
    int dest_exists = 0;
    int32_t dest_inode = -1;
    int dest_is_dir = 0;
    st = fs_cmd_resolve_destination(ctx, dst_path, src_name, &parent_inode, name, &dest_exists, &dest_inode, &dest_is_dir);
    if (st != FS_OK) {
        if (st == FS_ERR_NOT_FOUND) {
            return FS_ERR_INVALID; // Map missing destination path to PATH NOT FOUND.
        }
        fclose(in);
        return st;
    }
    if (dest_exists && dest_is_dir) {
        fclose(in);
        return FS_ERR_INVALID;
    }

    if (dest_exists) {
        inode node;
        st = fs_io_read_inode(ctx, dest_inode, &node);
        if (st != FS_OK) {
            fclose(in);
            return st;
        }
        if (node.is_dir) {
            fclose(in);
            return FS_ERR_INVALID;
        }

        st = fs_file_free_blocks(ctx, &node);
        if (st != FS_OK) {
            fclose(in);
            return st;
        }

        st = fs_file_write_from_stream(ctx, &node, in, size);
        if (st != FS_OK) {
            fclose(in);
            return st;
        }

        st = fs_io_write_inode(ctx, dest_inode, &node);
        fclose(in);
        return st;
    }

    int32_t new_inode_id = -1;
    st = fs_inode_alloc(ctx, 0, &new_inode_id);
    if (st != FS_OK) {
        fclose(in);
        return st;
    }

    inode node;
    st = fs_io_read_inode(ctx, new_inode_id, &node);
    if (st != FS_OK) {
        fs_inode_free(ctx, new_inode_id);
        fclose(in);
        return st;
    }

    st = fs_file_write_from_stream(ctx, &node, in, size);
    if (st != FS_OK) {
        fs_inode_free(ctx, new_inode_id);
        fclose(in);
        return st;
    }

    st = fs_io_write_inode(ctx, new_inode_id, &node);
    if (st != FS_OK) {
        fs_inode_free(ctx, new_inode_id);
        fclose(in);
        return st;
    }

    st = fs_dir_add(ctx, parent_inode, name, new_inode_id);
    if (st != FS_OK) {
        fs_file_free_blocks(ctx, &node);
        fs_inode_free(ctx, new_inode_id);
        fclose(in);
        return st;
    }

    fclose(in);
    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_outcp(fs_ctx *ctx, const char *src_path, const char *dst_path)

    Copies a filesystem file to the host filesystem.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_outcp(fs_ctx *ctx, const char *src_path, const char *dst_path) {
    if (!ctx || !src_path || !dst_path) {
        return FS_ERR_INVALID;
    }

    int32_t inode_id = -1;
    fs_status st = fs_path_resolve(ctx, src_path, &inode_id);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    inode node;
    st = fs_io_read_inode(ctx, inode_id, &node);
    if (st != FS_OK) {
        return st;
    }
    if (node.is_dir) {
        return FS_ERR_NOT_FOUND;
    }

    FILE *out = fopen(dst_path, "wb");
    if (!out) {
        return FS_ERR_INVALID;
    }

    st = fs_file_read_to_stream(ctx, &node, out);
    fclose(out);
    return st;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_cp(fs_ctx *ctx, const char *src_path, const char *dst_path)

    Copies a file inside the filesystem.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_cp(fs_ctx *ctx, const char *src_path, const char *dst_path) {
    if (!ctx || !src_path || !dst_path) {
        return FS_ERR_INVALID;
    }

    int32_t src_inode_id = -1;
    fs_status st = fs_path_resolve(ctx, src_path, &src_inode_id);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    inode src;
    st = fs_io_read_inode(ctx, src_inode_id, &src);
    if (st != FS_OK) {
        return st;
    }
    if (src.is_dir) {
        return FS_ERR_NOT_FOUND;
    }

    char src_name[FS_NAME_LEN];
    st = fs_cmd_basename(src_path, src_name);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    int32_t dest_parent = -1;
    char dest_name[FS_NAME_LEN];
    int dest_exists = 0;
    int32_t dest_inode = -1;
    int dest_is_dir = 0;
    st = fs_cmd_resolve_destination(ctx, dst_path, src_name,
                                    &dest_parent, dest_name,
                                    &dest_exists, &dest_inode, &dest_is_dir);
    if (st != FS_OK) {
        return FS_ERR_INVALID;
    }
    if (dest_exists && dest_is_dir) {
        return FS_ERR_INVALID;
    }

    if (dest_exists) {
        if (dest_inode == src_inode_id) {
            return FS_OK; // Copying onto itself is a no-op.
        }

        inode dst;
        st = fs_io_read_inode(ctx, dest_inode, &dst);
        if (st != FS_OK) {
            return st;
        }
        if (dst.is_dir) {
            return FS_ERR_INVALID;
        }

        st = fs_file_free_blocks(ctx, &dst);
        if (st != FS_OK) {
            return st;
        }

        st = fs_file_copy(ctx, &src, &dst);
        if (st != FS_OK) {
            return st;
        }

        return fs_io_write_inode(ctx, dest_inode, &dst);
    }

    int32_t new_inode_id = -1;
    st = fs_inode_alloc(ctx, 0, &new_inode_id);
    if (st != FS_OK) {
        return st;
    }

    inode dst;
    st = fs_io_read_inode(ctx, new_inode_id, &dst);
    if (st != FS_OK) {
        fs_inode_free(ctx, new_inode_id);
        return st;
    }

    st = fs_file_copy(ctx, &src, &dst);
    if (st != FS_OK) {
        fs_inode_free(ctx, new_inode_id);
        return st;
    }

    st = fs_io_write_inode(ctx, new_inode_id, &dst);
    if (st != FS_OK) {
        fs_inode_free(ctx, new_inode_id);
        return st;
    }

    st = fs_dir_add(ctx, dest_parent, dest_name, new_inode_id);
    if (st != FS_OK) {
        fs_file_free_blocks(ctx, &dst);
        fs_inode_free(ctx, new_inode_id);
        return st;
    }

    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_mv(fs_ctx *ctx, const char *src_path, const char *dst_path)

    Moves or renames a file inside the filesystem.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_mv(fs_ctx *ctx, const char *src_path, const char *dst_path) {
    if (!ctx || !src_path || !dst_path) {
        return FS_ERR_INVALID;
    }

    int32_t src_parent = -1;
    char src_name[FS_NAME_LEN];
    fs_status st = fs_path_resolve_parent(ctx, src_path, &src_parent, src_name);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    int32_t src_inode_id = -1;
    st = fs_dir_find(ctx, src_parent, src_name, &src_inode_id);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    inode src;
    st = fs_io_read_inode(ctx, src_inode_id, &src);
    if (st != FS_OK) {
        return st;
    }
    if (src.is_dir) {
        return FS_ERR_NOT_FOUND;
    }

    int32_t dest_parent = -1;
    char dest_name[FS_NAME_LEN];
    int dest_exists = 0;
    int32_t dest_inode = -1;
    int dest_is_dir = 0;
    st = fs_cmd_resolve_destination(ctx, dst_path, src_name,
                                    &dest_parent, dest_name,
                                    &dest_exists, &dest_inode, &dest_is_dir);
    if (st != FS_OK) {
        return FS_ERR_INVALID;
    }

    if (dest_parent == src_parent && strcmp(dest_name, src_name) == 0) {
        return FS_OK; // No change requested.
    }
    if (dest_exists && dest_is_dir) {
        return FS_ERR_INVALID;
    }
    if (dest_exists) {
        if (dest_inode == src_inode_id) {
            return FS_OK; // Same inode targeted, nothing to do.
        }
        st = fs_cmd_remove_file_entry(ctx, dest_parent, dest_name, dest_inode);
        if (st != FS_OK) {
            return st;
        }
    }

    st = fs_dir_add(ctx, dest_parent, dest_name, src_inode_id);
    if (st != FS_OK) {
        return st;
    }

    st = fs_dir_remove(ctx, src_parent, src_name);
    if (st != FS_OK) {
        fs_dir_remove(ctx, dest_parent, dest_name); // Roll back new entry on failure.
        return st;
    }

    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_xcp(fs_ctx *ctx, const char *src1_path,
                                const char *src2_path, const char *dst_path)

    Creates a new file that is the concatenation of two source files.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_xcp(fs_ctx *ctx, const char *src1_path,
                            const char *src2_path, const char *dst_path) {
    if (!ctx || !src1_path || !src2_path || !dst_path) {
        return FS_ERR_INVALID;
    }

    int32_t src1_inode_id = -1;
    fs_status st = fs_path_resolve(ctx, src1_path, &src1_inode_id);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    inode src1;
    st = fs_io_read_inode(ctx, src1_inode_id, &src1);
    if (st != FS_OK) {
        return st;
    }
    if (src1.is_dir) {
        return FS_ERR_NOT_FOUND;
    }

    int32_t src2_inode_id = -1;
    st = fs_path_resolve(ctx, src2_path, &src2_inode_id);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    inode src2;
    st = fs_io_read_inode(ctx, src2_inode_id, &src2);
    if (st != FS_OK) {
        return st;
    }
    if (src2.is_dir) {
        return FS_ERR_NOT_FOUND;
    }

    FILE *tmp = tmpfile();
    if (!tmp) {
        return FS_ERR_IO;
    }

    st = fs_file_read_to_stream(ctx, &src1, tmp);
    if (st != FS_OK) {
        fclose(tmp);
        return st;
    }

    st = fs_file_read_to_stream(ctx, &src2, tmp);
    if (st != FS_OK) {
        fclose(tmp);
        return st;
    }

    int32_t size = 0;
    st = fs_cmd_host_file_size(tmp, &size);
    if (st != FS_OK) {
        fclose(tmp);
        return st;
    }

    int32_t dest_parent = -1;
    char dest_name[FS_NAME_LEN];
    int dest_exists = 0;
    int32_t dest_inode = -1;
    int dest_is_dir = 0;
    st = fs_cmd_resolve_destination(ctx, dst_path, NULL,
                                    &dest_parent, dest_name,
                                    &dest_exists, &dest_inode, &dest_is_dir);
    if (st != FS_OK) {
        if (st == FS_ERR_NOT_FOUND) {
            fclose(tmp);
            return FS_ERR_INVALID; // Map missing destination path to PATH NOT FOUND.
        }
        fclose(tmp);
        return st;
    }
    if (dest_exists && dest_is_dir) {
        fclose(tmp);
        return FS_ERR_INVALID;
    }

    if (dest_exists) {
        inode dst;
        st = fs_io_read_inode(ctx, dest_inode, &dst);
        if (st != FS_OK) {
            fclose(tmp);
            return st;
        }
        if (dst.is_dir) {
            fclose(tmp);
            return FS_ERR_INVALID;
        }

        st = fs_file_free_blocks(ctx, &dst);
        if (st != FS_OK) {
            fclose(tmp);
            return st;
        }

        st = fs_file_write_from_stream(ctx, &dst, tmp, size);
        if (st != FS_OK) {
            fclose(tmp);
            return st;
        }

        st = fs_io_write_inode(ctx, dest_inode, &dst);
        fclose(tmp);
        return st;
    }

    int32_t new_inode_id = -1;
    st = fs_inode_alloc(ctx, 0, &new_inode_id);
    if (st != FS_OK) {
        fclose(tmp);
        return st;
    }

    inode dst;
    st = fs_io_read_inode(ctx, new_inode_id, &dst);
    if (st != FS_OK) {
        fs_inode_free(ctx, new_inode_id);
        fclose(tmp);
        return st;
    }

    st = fs_file_write_from_stream(ctx, &dst, tmp, size);
    if (st != FS_OK) {
        fs_inode_free(ctx, new_inode_id);
        fclose(tmp);
        return st;
    }

    st = fs_io_write_inode(ctx, new_inode_id, &dst);
    if (st != FS_OK) {
        fs_inode_free(ctx, new_inode_id);
        fclose(tmp);
        return st;
    }

    st = fs_dir_add(ctx, dest_parent, dest_name, new_inode_id);
    if (st != FS_OK) {
        fs_file_free_blocks(ctx, &dst);
        fs_inode_free(ctx, new_inode_id);
        fclose(tmp);
        return st;
    }

    fclose(tmp);
    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_add(fs_ctx *ctx, const char *dst_path, const char *src_path)

    Appends the contents of one file to another file.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_add(fs_ctx *ctx, const char *dst_path, const char *src_path) {
    if (!ctx || !dst_path || !src_path) {
        return FS_ERR_INVALID;
    }

    int32_t dst_inode_id = -1;
    fs_status st = fs_path_resolve(ctx, dst_path, &dst_inode_id);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    inode dst;
    st = fs_io_read_inode(ctx, dst_inode_id, &dst);
    if (st != FS_OK) {
        return st;
    }
    if (dst.is_dir) {
        return FS_ERR_NOT_FOUND;
    }

    int32_t src_inode_id = -1;
    st = fs_path_resolve(ctx, src_path, &src_inode_id);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    inode src;
    st = fs_io_read_inode(ctx, src_inode_id, &src);
    if (st != FS_OK) {
        return st;
    }
    if (src.is_dir) {
        return FS_ERR_NOT_FOUND;
    }

    FILE *tmp = tmpfile();
    if (!tmp) {
        return FS_ERR_IO;
    }

    st = fs_file_read_to_stream(ctx, &dst, tmp);
    if (st != FS_OK) {
        fclose(tmp);
        return st;
    }

    st = fs_file_read_to_stream(ctx, &src, tmp);
    if (st != FS_OK) {
        fclose(tmp);
        return st;
    }

    int32_t size = 0;
    st = fs_cmd_host_file_size(tmp, &size);
    if (st != FS_OK) {
        fclose(tmp);
        return st;
    }

    st = fs_file_free_blocks(ctx, &dst);
    if (st != FS_OK) {
        fclose(tmp);
        return st;
    }

    st = fs_file_write_from_stream(ctx, &dst, tmp, size);
    if (st != FS_OK) {
        fclose(tmp);
        return st;
    }

    st = fs_io_write_inode(ctx, dst_inode_id, &dst);
    fclose(tmp);
    return st;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_ls(fs_ctx *ctx, const char *path)

    Lists directory contents.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_ls(fs_ctx *ctx, const char *path) {
    if (!ctx) {
        return FS_ERR_INVALID;
    }

    int32_t dir_inode = -1;
    if (!path) {
        dir_inode = ctx->cwd_inode;
    } else {
        fs_status st = fs_path_resolve(ctx, path, &dir_inode);
        if (st != FS_OK) {
            return FS_ERR_NOT_FOUND;
        }
    }

    inode dir;
    fs_status st = fs_io_read_inode(ctx, dir_inode, &dir);
    if (st != FS_OK) {
        return st;
    }
    if (!dir.is_dir) {
        return FS_ERR_NOT_FOUND;
    }

    int32_t total_entries = dir.file_size / (int32_t)sizeof(dir_entry);
    for (int32_t entry_index = 0; entry_index < total_entries; entry_index++) {
        dir_entry entry;
        st = fs_dir_read_entry(ctx, &dir, entry_index, &entry);
        if (st != FS_OK) {
            return st;
        }
        if (entry.name[0] == '\0') {
            continue; // Empty slot.
        }
        if (strcmp(entry.name, ".") == 0 || strcmp(entry.name, "..") == 0) {
            continue; // Skip self/parent entries in listing.
        }

        inode child;
        st = fs_io_read_inode(ctx, entry.inode, &child);
        if (st != FS_OK) {
            return st;
        }
        if (child.is_dir) {
            printf("DIR: %s\n", entry.name);
        } else {
            printf("FILE: %s\n", entry.name);
        }
    }

    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_cd(fs_ctx *ctx, const char *path)

    Changes current working directory.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_cd(fs_ctx *ctx, const char *path) {
    if (!ctx || !path) {
        return FS_ERR_INVALID;
    }

    int32_t inode_id = -1;
    fs_status st = fs_path_resolve(ctx, path, &inode_id);
    if (st != FS_OK) {
        return FS_ERR_NOT_FOUND;
    }

    inode dir;
    st = fs_io_read_inode(ctx, inode_id, &dir);
    if (st != FS_OK) {
        return st;
    }
    if (!dir.is_dir) {
        return FS_ERR_NOT_FOUND;
    }

    ctx->cwd_inode = inode_id;
    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_cmd_pwd(fs_ctx *ctx)

    Prints the current working directory path.
   ____________________________________________________________________________
*/
static fs_status fs_cmd_pwd(fs_ctx *ctx) {
    if (!ctx) {
        return FS_ERR_INVALID;
    }

    if (ctx->cwd_inode == 0) {
        printf("/\n");
        return FS_OK;
    }

    char parts[FS_LINE_LEN / FS_NAME_LEN][FS_NAME_LEN];
    int32_t count = 0;
    int32_t current = ctx->cwd_inode;

    while (current != 0 && count < (int32_t)(FS_LINE_LEN / FS_NAME_LEN)) {
        int32_t parent = -1;
        fs_status st = fs_dir_find(ctx, current, "..", &parent);
        if (st != FS_OK) {
            return st;
        }

        char name[FS_NAME_LEN];
        st = fs_dir_find_name_by_inode(ctx, parent, current, name);
        if (st != FS_OK) {
            return st;
        }

        strncpy(parts[count], name, FS_NAME_LEN);
        parts[count][FS_NAME_LEN - 1] = '\0';
        count++;
        current = parent;
    }

    if (current != 0) {
        return FS_ERR_INVALID;
    }

    char path[FS_LINE_LEN];
    size_t pos = 0;
    path[pos++] = '/';

    for (int32_t i = count - 1; i >= 0; i--) {
        size_t len = strnlen(parts[i], FS_NAME_LEN);
        if (pos + len + 1 >= sizeof(path)) {
            return FS_ERR_INVALID;
        }
        memcpy(path + pos, parts[i], len);
        pos += len;
        if (i > 0) {
            path[pos++] = '/';
        }
    }
    path[pos] = '\0';
    printf("%s\n", path);
    return FS_OK;
}

/* ____________________________________________________________________________

    fs_status fs_cmd_execute(fs_ctx *ctx, const char *line)

    Parses and executes a command line in the filesystem shell.
   ____________________________________________________________________________
*/
fs_status fs_cmd_execute(fs_ctx *ctx, const char *line) {
    if (!ctx || !line) {
        return FS_ERR_INVALID;
    }

    char buffer[FS_LINE_LEN];
    strncpy(buffer, line, sizeof(buffer) - 1); // Make a writable copy for tokenization.
    buffer[sizeof(buffer) - 1] = '\0';

    char *cmd = strtok(buffer, " \t\r\n");
    if (!cmd) {
        return FS_OK; // Empty line, nothing to do.
    }

    if (strcmp(cmd, "format") == 0) {
        char *size_token = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_format(ctx, size_token);
        if (st == FS_OK) {
            printf("OK\n");
        } else {
            printf("CANNOT CREATE FILE\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "load") == 0) {
        char *path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_load(ctx, path);
        if (st == FS_OK) {
            printf("OK\n");
        } else {
            printf("FILE NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "mkdir") == 0) {
        char *path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_mkdir(ctx, path);
        if (st == FS_OK) {
            printf("OK\n");
        } else if (st == FS_ERR_EXISTS) {
            printf("EXIST\n");
        } else {
            printf("PATH NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "rmdir") == 0) {
        char *path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_rmdir(ctx, path);
        if (st == FS_OK) {
            printf("OK\n");
        } else if (st == FS_ERR_NOT_EMPTY) {
            printf("NOT EMPTY\n");
        } else {
            printf("FILE NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "rm") == 0) {
        char *path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_rm(ctx, path);
        if (st == FS_OK) {
            printf("OK\n");
        } else {
            printf("FILE NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "ls") == 0) {
        char *path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_ls(ctx, path);
        if (st != FS_OK) {
            printf("PATH NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "cat") == 0) {
        char *path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_cat(ctx, path);
        if (st != FS_OK) {
            printf("FILE NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "cd") == 0) {
        char *path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_cd(ctx, path);
        if (st == FS_OK) {
            printf("OK\n");
        } else {
            printf("PATH NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "info") == 0) {
        char *path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_info(ctx, path);
        if (st != FS_OK) {
            printf("FILE NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "statfs") == 0) {
        fs_status st = fs_cmd_statfs(ctx);
        if (st != FS_OK) {
            printf("ERROR\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "pwd") == 0) {
        fs_status st = fs_cmd_pwd(ctx);
        if (st != FS_OK) {
            printf("PATH NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "incp") == 0) {
        char *src_path = strtok(NULL, " \t\r\n");
        char *dst_path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_incp(ctx, src_path, dst_path);
        if (st == FS_OK) {
            printf("OK\n");
        } else if (st == FS_ERR_NOT_FOUND) {
            printf("FILE NOT FOUND\n");
        } else {
            printf("PATH NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "outcp") == 0) {
        char *src_path = strtok(NULL, " \t\r\n");
        char *dst_path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_outcp(ctx, src_path, dst_path);
        if (st == FS_OK) {
            printf("OK\n");
        } else if (st == FS_ERR_NOT_FOUND) {
            printf("FILE NOT FOUND\n");
        } else {
            printf("PATH NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "cp") == 0) {
        char *src_path = strtok(NULL, " \t\r\n");
        char *dst_path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_cp(ctx, src_path, dst_path);
        if (st == FS_OK) {
            printf("OK\n");
        } else if (st == FS_ERR_NOT_FOUND) {
            printf("FILE NOT FOUND\n");
        } else {
            printf("PATH NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "xcp") == 0) {
        char *src1_path = strtok(NULL, " \t\r\n");
        char *src2_path = strtok(NULL, " \t\r\n");
        char *dst_path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_xcp(ctx, src1_path, src2_path, dst_path);
        if (st == FS_OK) {
            printf("OK\n");
        } else if (st == FS_ERR_NOT_FOUND) {
            printf("FILE NOT FOUND\n");
        } else {
            printf("PATH NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "add") == 0) {
        char *dst_path = strtok(NULL, " \t\r\n");
        char *src_path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_add(ctx, dst_path, src_path);
        if (st == FS_OK) {
            printf("OK\n");
        } else {
            printf("FILE NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "mv") == 0) {
        char *src_path = strtok(NULL, " \t\r\n");
        char *dst_path = strtok(NULL, " \t\r\n");
        fs_status st = fs_cmd_mv(ctx, src_path, dst_path);
        if (st == FS_OK) {
            printf("OK\n");
        } else if (st == FS_ERR_NOT_FOUND) {
            printf("FILE NOT FOUND\n");
        } else {
            printf("PATH NOT FOUND\n");
        }
        return FS_OK;
    }

    if (strcmp(cmd, "exit") == 0) {
        return FS_OK;
    }

    return FS_ERR_NOT_IMPL;
}
