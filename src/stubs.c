/*
 * stubs.c - placeholder commands for the parts that are not finished yet.
 *
 * Every function here is "weak": as soon as another source file defines a
 * real cmd_cd, cmd_mkdir, and so on, the linker silently picks the real one.
 * Delete this file once all of the parts have been merged.
 */
#include "fat32.h"

#define STUB(fn) \
    __attribute__((weak)) void fn(struct fat32 *fs, int argc, char **argv) \
    { \
        (void)fs; \
        (void)argc; \
        printf("error: '%s' is not implemented yet\n", argv[0]); \
    }

STUB(cmd_cd)
STUB(cmd_ls)
STUB(cmd_mkdir)
STUB(cmd_creat)
STUB(cmd_write)
STUB(cmd_mv)
STUB(cmd_rm)
STUB(cmd_rmdir)
