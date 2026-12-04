/*
 * update.c - Part 5: the write and mv commands.
 *
 * The real work is done by fatWrite() and mv() in fat32_ops.c. This file runs
 * the checks that depend on the shared open-file table (which lives in
 * read.c), hands fat32_ops.c what it needs, and copies the new offset back.
 */
#include <string.h>

#include "fat32.h"
#include "fat32_ops.h"

void cmd_write(struct fat32 *fs, int argc, char **argv)
{
    struct dir_entry entry;
    uint64_t entry_offset;
    struct open_file *file;

    if (argc != 3) {
        printf("Error: usage: write [FILENAME] \"[STRING]\"\n");
        return;
    }
    if (fat32_find_entry(fs, fs->cwd_cluster, argv[1], &entry, &entry_offset) != 0) {
        printf("Error: '%s' does not exist\n", argv[1]);
        return;
    }
    if (entry.attr & ATTR_DIRECTORY) {
        printf("Error: '%s' is a directory\n", argv[1]);
        return;
    }
    file = openfile_find(fs, argv[1]);
    if (file == NULL || !(file->mode & OPEN_WRITE)) {
        printf("Error: '%s' is not opened for writing\n", argv[1]);
        return;
    }

    ops_attach(fs);
    memset(openFiles, 0, sizeof(openFiles));
    strncpy(openFiles[0].name, argv[1], sizeof(openFiles[0].name) - 1);
    openFiles[0].used = true;
    openFiles[0].writeMode = true;
    openFiles[0].offset = file->offset;
    openFiles[0].entrySector = entry_offset / fs->bytes_per_sector;
    openFiles[0].entryOffset = (size_t)(entry_offset % fs->bytes_per_sector);

    fatWrite(argv[1], argv[2]);
    file->offset = (uint32_t)openFiles[0].offset;
    memset(openFiles, 0, sizeof(openFiles));
    fat32_sync_fsinfo(fs);
}

void cmd_mv(struct fat32 *fs, int argc, char **argv)
{
    if (argc != 3) {
        printf("Error: usage: mv [FILENAME/DIRNAME] [NEW_FILENAME/DIRECTORY]\n");
        return;
    }
    if (openfile_find(fs, argv[1]) != NULL) {
        printf("Error: '%s' must be closed before it can be moved\n", argv[1]);
        return;
    }
    ops_attach(fs);
    memset(openFiles, 0, sizeof(openFiles));
    mv(fs->cwd_cluster, argv[1], argv[2]);
    fat32_sync_fsinfo(fs);
}
