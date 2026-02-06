#pragma once
#include <stdint.h>
#include <stdbool.h>

#define FS_SIGNATURE_LEN 9           // Bytes reserved for filesystem signature text.
#define FS_VOLUME_DESC_LEN 251       // Bytes reserved for human-readable volume description.
#define FS_NAME_LEN 12               // 8.3 name + '\0' stored in fixed 12 bytes.
#define FS_SUPERBLOCK_SIZE 512       // Reserved space at the start of the image.
#define FS_DIRECT_COUNT 5            // Number of direct data pointers in inode.
#define FS_CLUSTER_SIZE_DEFAULT 4096 // Default cluster size for formatting.
#define FS_LINE_LEN 128              // Max length of a single command line.

#pragma pack(push, 1) // Pack on-disk structures to avoid compiler padding.

// On-disk superblock describing filesystem layout and parameters.
typedef struct {
    char    signature[FS_SIGNATURE_LEN];         // Signature to recognize valid FS image.
    char    volume_descriptor[FS_VOLUME_DESC_LEN]; // Optional user description.
    int32_t disk_size;                           // Total image size in bytes.
    int32_t cluster_size;                        // Allocation unit size in bytes.
    int32_t cluster_count;                       // Number of data clusters.
    int32_t inode_count;                         // Number of inodes in table.
    int32_t inode_bitmap_start;                  // Byte offset of inode bitmap.
    int32_t data_block_bitmap_start;             // Byte offset of data block bitmap.
    int32_t inode_table_start;                   // Byte offset of inode table.
    int32_t data_start;                          // Byte offset of data area (aligned).
} superblock;

// On-disk inode describing a file or directory.
typedef struct {
    int32_t nodeid;                    // Inode identifier (index in table).
    uint8_t is_dir;                    // 1 for directory, 0 for file.
    uint8_t references;                // Hardlink count.
    uint8_t _pad[2];                   // Padding to keep fixed inode size.
    int32_t file_size;                 // File size in bytes.
    int32_t direct[FS_DIRECT_COUNT];   // Direct cluster pointers.
    int32_t indirect1;                 // Single-indirect pointer.
    int32_t indirect2;                 // Double-indirect pointer.
} inode;

// On-disk directory entry with fixed-size name.
typedef struct {
    int32_t inode;                     // Referenced inode id.
    char    name[FS_NAME_LEN];         // Fixed-size name (8.3 + '\0').
} dir_entry;

#pragma pack(pop)

_Static_assert(sizeof(superblock) <= FS_SUPERBLOCK_SIZE, "superblock too large"); // Ensure reserved block fits.
_Static_assert(sizeof(inode) == 40, "inode must be 40 bytes");                    // Keep inode layout stable.
_Static_assert(sizeof(dir_entry) == 16, "dir_entry must be 16 bytes");            // Keep dir entry layout stable.
