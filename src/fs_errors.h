#pragma once

// Common status codes returned by filesystem functions.
typedef enum {
    FS_OK = 0,        // Operation completed successfully.
    FS_ERR_IO,        // I/O error while reading or writing the image.
    FS_ERR_INVALID,   // Invalid argument or inconsistent state.
    FS_ERR_NOT_FOUND, // Requested path or entry does not exist.
    FS_ERR_EXISTS,    // Entry already exists where creation is requested.
    FS_ERR_NOT_EMPTY, // Directory is not empty when removal is requested.
    FS_ERR_NO_SPACE,  // No space left for allocation or layout.
    FS_ERR_SHRINK,    // Requested size would shrink an existing image.
    FS_ERR_NOT_IMPL   // Placeholder for unimplemented functionality.
} fs_status;
