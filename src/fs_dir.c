#include "fs_dir.h"
#include "fs_data_block.h"
#include "fs_io.h"
#include <string.h>

/* ____________________________________________________________________________

    static fs_status fs_dir_load(fs_ctx *ctx, int32_t dir_inode, inode *out_dir)

    Loads an inode and validates that it is a directory.
   ____________________________________________________________________________
*/
static fs_status fs_dir_load(fs_ctx *ctx, int32_t dir_inode, inode *out_dir) {
    if (!ctx || !out_dir) {
        return FS_ERR_INVALID;
    }

    fs_status st = fs_io_read_inode(ctx, dir_inode, out_dir);
    if (st != FS_OK) {
        return st;
    }
    if (!out_dir->is_dir) {
        return FS_ERR_INVALID;
    }

    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_dir_entry_offset(const fs_ctx *ctx, const inode *dir,
                                         int32_t entry_index, int64_t *out_offset)

    Computes byte offset of a directory entry by its index.
   ____________________________________________________________________________
*/
static fs_status fs_dir_entry_offset(const fs_ctx *ctx, const inode *dir,
                                     int32_t entry_index, int64_t *out_offset) {
    if (!ctx || !dir || !out_offset || entry_index < 0) {
        return FS_ERR_INVALID;
    }

    int32_t entries_per_block = ctx->sb.cluster_size / (int32_t)sizeof(dir_entry);
    if (entries_per_block <= 0) {
        return FS_ERR_INVALID; // Guard against invalid cluster sizes.
    }
    int32_t block_index = entry_index / entries_per_block;
    int32_t index_in_block = entry_index % entries_per_block;

    if (block_index >= FS_DIRECT_COUNT) {
        return FS_ERR_NO_SPACE; // Directory uses only direct blocks for now.
    }

    int32_t cluster_index = dir->direct[block_index];
    if (cluster_index < 0) {
        return FS_ERR_NO_SPACE; // Block not allocated yet.
    }
    int64_t block_offset = fs_cluster_offset(ctx, cluster_index);
    *out_offset = block_offset + (int64_t)index_in_block * (int64_t)sizeof(dir_entry);
    return FS_OK;
}

/* ____________________________________________________________________________

    static fs_status fs_dir_read_entry(fs_ctx *ctx, const inode *dir,
                                       int32_t entry_index, dir_entry *out_entry)

    Reads a directory entry by index.
   ____________________________________________________________________________
*/
fs_status fs_dir_read_entry(fs_ctx *ctx, const inode *dir,
                            int32_t entry_index, dir_entry *out_entry) {
    if (!ctx || !dir || !out_entry) {
        return FS_ERR_INVALID;
    }

    int64_t entry_offset = 0;
    fs_status st = fs_dir_entry_offset(ctx, dir, entry_index, &entry_offset);
    if (st != FS_OK) {
        return st;
    }

    return fs_io_read_at(ctx, out_entry, sizeof(*out_entry), entry_offset);
}

/* ____________________________________________________________________________

    static fs_status fs_dir_write_entry(fs_ctx *ctx, const inode *dir,
                                        int32_t entry_index, const dir_entry *entry)

    Writes a directory entry by index.
   ____________________________________________________________________________
*/
static fs_status fs_dir_write_entry(fs_ctx *ctx, const inode *dir,
                                    int32_t entry_index, const dir_entry *entry) {
    if (!ctx || !dir || !entry) {
        return FS_ERR_INVALID;
    }

    int64_t entry_offset = 0;
    fs_status st = fs_dir_entry_offset(ctx, dir, entry_index, &entry_offset);
    if (st != FS_OK) {
        return st;
    }

    return fs_io_write_at(ctx, entry, sizeof(*entry), entry_offset);
}

/* ____________________________________________________________________________

    static fs_status fs_dir_find_empty_slot(fs_ctx *ctx, const inode *dir,
                                            int32_t *out_index)

    Finds an empty directory slot within current file_size.
   ____________________________________________________________________________
*/
static fs_status fs_dir_find_empty_slot(fs_ctx *ctx, const inode *dir,
                                        int32_t *out_index) {
    if (!ctx || !dir || !out_index) {
        return FS_ERR_INVALID;
    }

    int32_t total_entries = dir->file_size / (int32_t)sizeof(dir_entry);
    for (int32_t i = 0; i < total_entries; i++) {
        dir_entry entry;
        fs_status st = fs_dir_read_entry(ctx, dir, i, &entry);
        if (st == FS_ERR_NO_SPACE) {
            break; // Directory uses only direct blocks for now.
        } else if (st != FS_OK) {
            return st;
        }
        if (entry.name[0] == '\0') {
            *out_index = i;
            return FS_OK;
        }
    }

    return FS_ERR_NOT_FOUND;
}



/* ____________________________________________________________________________

    static fs_status fs_dir_find_in_dir(fs_ctx *ctx, const inode *dir, const char *name, int32_t *out_inode)

    Finds an entry by name inside a directory inode already loaded in memory.
   ____________________________________________________________________________
*/
static fs_status fs_dir_find_in_dir(fs_ctx *ctx, const inode *dir, const char *name, int32_t *out_inode) {
    if (!ctx || !dir || !name || !out_inode) {
        return FS_ERR_INVALID;
    }
    if (!dir->is_dir) {
        return FS_ERR_INVALID;
    }

    int32_t total_entries = dir->file_size / (int32_t)sizeof(dir_entry);
    if (total_entries <= 0) {
        return FS_ERR_NOT_FOUND;
    }

    for (int32_t entry_index = 0; entry_index < total_entries; entry_index++) {
        dir_entry entry;
        fs_status st = fs_dir_read_entry(ctx, dir, entry_index, &entry);
        if (st == FS_ERR_NO_SPACE) {
            break; // Directory uses only direct blocks for now.
        } else if (st != FS_OK) {
            return st;
        }
        if (entry.name[0] == '\0') {
            continue; // Empty slot.
        }
        if (strncmp(entry.name, name, FS_NAME_LEN) == 0) {
            *out_inode = entry.inode;
            return FS_OK;
        }
    }

    return FS_ERR_NOT_FOUND;
}

/* ____________________________________________________________________________

    fs_status fs_dir_find_name_by_inode(fs_ctx *ctx, int32_t dir_inode, int32_t target_inode, char *out_name)

    Finds the entry name in a directory that points to a target inode.
   ____________________________________________________________________________
*/
fs_status fs_dir_find_name_by_inode(fs_ctx *ctx, int32_t dir_inode, int32_t target_inode, char *out_name) {
    if (!ctx || !out_name) {
        return FS_ERR_INVALID;
    }

    inode dir;
    fs_status st = fs_dir_load(ctx, dir_inode, &dir);
    if (st != FS_OK) {
        return st;
    }

    int32_t total_entries = dir.file_size / (int32_t)sizeof(dir_entry);
    if (total_entries <= 0) {
        return FS_ERR_NOT_FOUND;
    }

    for (int32_t entry_index = 0; entry_index < total_entries; entry_index++) {
        dir_entry entry;
        st = fs_dir_read_entry(ctx, &dir, entry_index, &entry);
        if (st == FS_ERR_NO_SPACE) {
            break; // Directory uses only direct blocks for now.
        } else if (st != FS_OK) {
            return st;
        }
        if (entry.name[0] == '\0') {
            continue; // Empty slot.
        }
        if (entry.inode == target_inode) {
            strncpy(out_name, entry.name, FS_NAME_LEN);
            out_name[FS_NAME_LEN - 1] = '\0';
            return FS_OK;
        }
    }

    return FS_ERR_NOT_FOUND;
}

/* ____________________________________________________________________________

    fs_status fs_dir_find(fs_ctx *ctx, int32_t dir_inode, const char *name, int32_t *out_inode)

    Looks up a name inside a directory and returns its inode id.
   ____________________________________________________________________________
*/
fs_status fs_dir_find(fs_ctx *ctx, int32_t dir_inode, const char *name, int32_t *out_inode) {
    if (!ctx || !name || !out_inode) {
        return FS_ERR_INVALID;
    }

    inode dir;
    fs_status st = fs_dir_load(ctx, dir_inode, &dir);
    if (st != FS_OK) {
        return st;
    }
    return fs_dir_find_in_dir(ctx, &dir, name, out_inode);
}

/* ____________________________________________________________________________

    fs_status fs_dir_add(fs_ctx *ctx, int32_t dir_inode, const char *name, int32_t inode_id)

    Adds a new entry to a directory.
   ____________________________________________________________________________
*/
fs_status fs_dir_add(fs_ctx *ctx, int32_t dir_inode, const char *name, int32_t inode_id) {
    if (!ctx || !name || name[0] == '\0') {
        return FS_ERR_INVALID;
    }
    if ((int32_t)strlen(name) >= FS_NAME_LEN) {
        return FS_ERR_INVALID;
    }

    inode dir;
    int32_t existing = -1;
    fs_status st = fs_dir_load(ctx, dir_inode, &dir);
    if (st != FS_OK) {
        return st;
    }

    if (fs_dir_find_in_dir(ctx, &dir, name, &existing) == FS_OK) {
        return FS_ERR_EXISTS;
    }

    int32_t entries_per_block = ctx->sb.cluster_size / (int32_t)sizeof(dir_entry);
    int32_t total_entries = dir.file_size / (int32_t)sizeof(dir_entry);
    int32_t used_blocks = (dir.file_size + ctx->sb.cluster_size - 1) / ctx->sb.cluster_size;

    // First, try to reuse an empty slot within current file_size.
    int32_t empty_index = -1;
    st = fs_dir_find_empty_slot(ctx, &dir, &empty_index);
    if (st == FS_OK) {
        dir_entry entry;
        memset(&entry, 0, sizeof(entry));             // Clear entry to ensure clean padding.
        entry.inode = inode_id;
        strncpy(entry.name, name, FS_NAME_LEN - 1);
        return fs_dir_write_entry(ctx, &dir, empty_index, &entry);
    } else if (st != FS_ERR_NOT_FOUND) {
        return st;
    }

    // Append a new entry at the end.
    int32_t new_entry_index = total_entries;
    int32_t block_index = new_entry_index / entries_per_block;
    if (block_index >= FS_DIRECT_COUNT) {
        return FS_ERR_NO_SPACE;
    }

    if (block_index >= used_blocks) {
        int32_t new_block = -1;
        st = fs_data_block_alloc(ctx, &new_block);
        if (st != FS_OK) {
            return st;
        }
        st = fs_io_zero_region(ctx, fs_cluster_offset(ctx, new_block), ctx->sb.cluster_size);
        if (st != FS_OK) {
            fs_data_block_free(ctx, new_block);
            return st;
        }
        dir.direct[block_index] = new_block; // Attach new data block to the directory inode.
    }

    dir_entry entry;
    memset(&entry, 0, sizeof(entry));                 // Clear entry to ensure clean padding.
    entry.inode = inode_id;
    strncpy(entry.name, name, FS_NAME_LEN - 1);

    st = fs_dir_write_entry(ctx, &dir, new_entry_index, &entry);
    if (st != FS_OK) {
        return st;
    }

    dir.file_size += (int32_t)sizeof(dir_entry); // Increase directory size by one entry.
    return fs_io_write_inode(ctx, dir_inode, &dir);
}

/* ____________________________________________________________________________

    fs_status fs_dir_remove(fs_ctx *ctx, int32_t dir_inode, const char *name)

    Removes an entry from a directory.
   ____________________________________________________________________________
*/
fs_status fs_dir_remove(fs_ctx *ctx, int32_t dir_inode, const char *name) {
    if (!ctx || !name || name[0] == '\0') {
        return FS_ERR_INVALID;
    }

    inode dir;
    fs_status st = fs_dir_load(ctx, dir_inode, &dir);
    if (st != FS_OK) {
        return st;
    }

    int32_t total_entries = dir.file_size / (int32_t)sizeof(dir_entry);

    for (int32_t entry_index = 0; entry_index < total_entries; entry_index++) {
        dir_entry entry;
        st = fs_dir_read_entry(ctx, &dir, entry_index, &entry);
        if (st != FS_OK) {
            return st;
        }
        if (entry.name[0] == '\0') {
            continue;
        }
        if (strncmp(entry.name, name, FS_NAME_LEN) == 0) {
            memset(&entry, 0, sizeof(entry)); // Zero entry to mark slot as free.
            return fs_dir_write_entry(ctx, &dir, entry_index, &entry);
        }
    }

    return FS_ERR_NOT_FOUND;
}
