#pragma once
#include "fs_ctx.h"
#include "fs_errors.h"

/**
 * Parses and executes a single command line on the filesystem.
 * @param ctx Filesystem context with opened image.
 * @param line Input line containing the command and arguments.
 * @return FS_OK on success, otherwise an error status.
 */
fs_status fs_cmd_execute(fs_ctx *ctx, const char *line);
