#include "fs_ctx.h"
#include "fs_cmd.h"
#include <stdio.h>
#include <string.h>


#include "fs_types.h"

/* ____________________________________________________________________________

    int main(int argc, char **argv)

    Entry point: opens the image and runs a simple command loop.
   ____________________________________________________________________________
*/
int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <fs_file>\n", argv[0]);
        return 1;
    }

    fs_ctx ctx;
    if (fs_ctx_open(&ctx, argv[1], "r+b") != FS_OK) { // Try open existing image for read/write.
        if (fs_ctx_open(&ctx, argv[1], "w+b") != FS_OK) { // Create new image if it does not exist.
            fprintf(stderr, "CANNOT CREATE FILE\n");
            return 2;
        }
    }

    char line[FS_LINE_LEN];
    while (fgets(line, sizeof(line), stdin)) {
        if (fs_cmd_execute(&ctx, line) == FS_ERR_NOT_IMPL) {
            fprintf(stderr, "NOT IMPLEMENTED\n");
        }
        if (strncmp(line, "exit", 4) == 0) { // Allow clean exit when user types "exit".
            break;
        }
    }

    fs_ctx_close(&ctx);
    return 0;
}
