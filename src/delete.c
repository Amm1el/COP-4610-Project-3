#include <string.h>

#include "fat32.h"

static void delete_free_chain(struct fat32 *fs, uint32_t cluster)
{
    uint32_t hops = 0;

    while (!fat32_is_end(fs, cluster) && hops++ <= fs->data_clusters) {
        uint32_t next = fat32_read_fat(fs, cluster);

        fat32_write_fat(fs, cluster, 0);
        cluster = next;
    }
}

static int delete_mark_entry(struct fat32 *fs, uint64_t entry_offset)
{
    uint8_t mark = 0xE5;

    return fat32_write_at(fs, entry_offset, &mark, 1);
}

static int delete_dir_is_empty(struct fat32 *fs, uint32_t cluster)
{
    uint32_t hops = 0;
    uint32_t per_cluster = fs->cluster_bytes / sizeof(struct dir_entry);

    while (!fat32_is_end(fs, cluster) && hops++ <= fs->data_clusters) {
        uint64_t base = fat32_cluster_offset(fs, cluster);
        uint32_t i;

        for (i = 0; i < per_cluster; i++) {
            struct dir_entry e;

            if (fat32_read_at(fs, base + (uint64_t)i * sizeof(e), &e,
                              sizeof(e)) != 0)
                return 0;
            if (e.name[0] == 0x00)
                return 1;
            if (e.name[0] == 0xE5)
                continue;
            if (memcmp(e.name, ".          ", 11) == 0 ||
                memcmp(e.name, "..         ", 11) == 0)
                continue;
            return 0;
        }
        cluster = fat32_read_fat(fs, cluster);
    }
    return 1;
}

void cmd_rm(struct fat32 *fs, int argc, char **argv)
{
    char name83[11];
    struct dir_entry entry;
    uint64_t entry_offset;

    if (argc != 2) {
        printf("Error: usage: rm [FILENAME]\n");
        return;
    }
    if (fat32_name_to_83(argv[1], name83) != 0 ||
        fat32_find_entry83(fs, fs->cwd_cluster, name83, &entry,
                           &entry_offset) != 0) {
        printf("Error: rm: '%s' does not exist\n", argv[1]);
        return;
    }
    if (entry.attr & ATTR_DIRECTORY) {
        printf("Error: rm: '%s' is a directory\n", argv[1]);
        return;
    }
    if (openfile_is_open(fs->cwd_cluster, name83)) {
        printf("Error: rm: '%s' is open, close it first\n", argv[1]);
        return;
    }
    if (delete_mark_entry(fs, entry_offset) != 0) {
        printf("Error: rm: could not write to the image\n");
        return;
    }
    delete_free_chain(fs, fat32_entry_cluster(&entry));
    fat32_sync_fsinfo(fs);
}

void cmd_rmdir(struct fat32 *fs, int argc, char **argv)
{
    char name83[11];
    struct dir_entry entry;
    uint64_t entry_offset;
    uint32_t cluster;

    if (argc != 2) {
        printf("Error: usage: rmdir [DIRNAME]\n");
        return;
    }
    if (strcmp(argv[1], ".") == 0 || strcmp(argv[1], "..") == 0) {
        printf("Error: rmdir: cannot remove '%s'\n", argv[1]);
        return;
    }
    if (fat32_name_to_83(argv[1], name83) != 0 ||
        fat32_find_entry83(fs, fs->cwd_cluster, name83, &entry,
                           &entry_offset) != 0) {
        printf("Error: rmdir: '%s' does not exist\n", argv[1]);
        return;
    }
    if (!(entry.attr & ATTR_DIRECTORY)) {
        printf("Error: rmdir: '%s' is not a directory\n", argv[1]);
        return;
    }
    cluster = fat32_entry_cluster(&entry);
    if (cluster >= 2 && openfile_in_dir(fs, cluster)) {
        printf("Error: rmdir: a file is open in '%s'\n", argv[1]);
        return;
    }
    if (cluster >= 2 && !delete_dir_is_empty(fs, cluster)) {
        printf("Error: rmdir: '%s' is not empty\n", argv[1]);
        return;
    }
    if (delete_mark_entry(fs, entry_offset) != 0) {
        printf("Error: rmdir: could not write to the image\n");
        return;
    }
    delete_free_chain(fs, cluster);
    fat32_sync_fsinfo(fs);
}
