/*
 * nav.c - Part 2: the cd and ls commands.
 *
 * cd and ls themselves live in fat32_ops.c. They work on a set of global
 * variables (boot sector, image path, current directory cluster), so this file
 * connects them to the mounted image: ops_attach() fills those globals from
 * the shared struct fat32, and the cmd_ wrappers call the real functions.
 */
#include <string.h>

#include "fat32.h"
#include "fat32_ops.h"

static char volume_label[12];

void ops_attach(struct fat32 *fs)
{
    int n;

    if (fat32_read_at(fs, 0, &bootSector, sizeof(bootSector)) != 0)
        memset(&bootSector, 0, sizeof(bootSector));
    bs = &bootSector;
    filepath = fs->image_path;
    curDirClus = fs->cwd_cluster;
    memcpy(volume_label, bootSector.BS_VolLab, 11);
    volume_label[11] = '\0';
    for (n = 10; n >= 0 && volume_label[n] == ' '; n--)
        volume_label[n] = '\0';
    vol_ID = volume_label;
}

/* Removes the last "/NAME" from a path such as "/A/B". */
static void path_up(char *path)
{
    char *slash = strrchr(path, '/');

    if (slash != NULL)
        *slash = '\0';
}

void cmd_cd(struct fat32 *fs, int argc, char **argv)
{
    uint32_t before = fs->cwd_cluster;

    if (argc != 2) {
        printf("Error: usage: cd [DIRNAME]\n");
        return;
    }
    if (strcmp(argv[1], ".") == 0)
        return;                         /* stay where we are */
    if (strcmp(argv[1], "..") == 0) {
        /* fat32_ops.c rejects names that start with a dot, so go up here. */
        struct dir_entry parent;

        if (fat32_find_entry83(fs, fs->cwd_cluster, "..         ", &parent,
                               NULL) != 0) {
            printf("Error: there is no parent directory\n");
            return;
        }
        fs->cwd_cluster = fat32_entry_cluster(&parent);
        if (fs->cwd_cluster < 2)
            fs->cwd_cluster = fs->root_cluster;
        path_up(fs->cwd_path);
        return;
    }
    ops_attach(fs);
    cd(argv[1]);
    fs->cwd_cluster = (uint32_t)(curDirClus < 2 ? fs->root_cluster : curDirClus);
    if (fs->cwd_cluster == before)
        return;                         /* the cd failed: the path stays */
    if (strlen(fs->cwd_path) + strlen(argv[1]) + 2 < sizeof(fs->cwd_path)) {
        strcat(fs->cwd_path, "/");
        strcat(fs->cwd_path, argv[1]);
    }
}

void cmd_ls(struct fat32 *fs, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        printf("Error: usage: ls\n");
        return;
    }
    ops_attach(fs);
    ls();
}
