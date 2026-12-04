#include <string.h>
#include <time.h>

#include "fat32.h"

static uint32_t create_alloc_cluster(struct fat32 *fs)
{
    uint32_t c, last = fs->data_clusters + 2;
    uint8_t zero[512];

    memset(zero, 0, sizeof(zero));
    if (last > fs->fat_entries)
        last = fs->fat_entries;
    for (c = 2; c < last; c++) {
        if (fat32_read_fat(fs, c) == 0) {
            uint64_t base = fat32_cluster_offset(fs, c);
            uint32_t done;

            for (done = 0; done < fs->cluster_bytes; done += sizeof(zero)) {
                size_t len = fs->cluster_bytes - done;

                if (len > sizeof(zero))
                    len = sizeof(zero);
                if (fat32_write_at(fs, base + done, zero, len) != 0)
                    return 0;
            }
            if (fat32_write_fat(fs, c, FAT_MASK) != 0)
                return 0;
            return c;
        }
    }
    return 0;
}

static int create_free_slot(struct fat32 *fs, uint32_t dir_cluster,
                            uint64_t *slot)
{
    uint32_t cluster = dir_cluster < 2 ? fs->root_cluster : dir_cluster;
    uint32_t last = cluster, fresh, hops = 0;
    uint32_t per_cluster = fs->cluster_bytes / sizeof(struct dir_entry);

    while (!fat32_is_end(fs, cluster) && hops++ <= fs->data_clusters) {
        uint64_t base = fat32_cluster_offset(fs, cluster);
        uint32_t i;

        for (i = 0; i < per_cluster; i++) {
            uint8_t first;
            uint64_t at = base + (uint64_t)i * sizeof(struct dir_entry);

            if (fat32_read_at(fs, at, &first, 1) != 0)
                return -1;
            if (first == 0x00 || first == 0xE5) {
                *slot = at;
                return 0;
            }
        }
        last = cluster;
        cluster = fat32_read_fat(fs, cluster);
    }
    fresh = create_alloc_cluster(fs);
    if (fresh == 0)
        return -1;
    if (fat32_write_fat(fs, last, fresh) != 0) {
        fat32_write_fat(fs, fresh, 0);
        return -1;
    }
    *slot = fat32_cluster_offset(fs, fresh);
    return 0;
}

static void create_fill_entry(struct dir_entry *e, const char name83[11],
                              uint8_t attr, uint32_t cluster)
{
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    uint16_t date = 0, clock = 0;

    if (t != NULL && t->tm_year >= 80) {
        date = (uint16_t)(((t->tm_year - 80) << 9) | ((t->tm_mon + 1) << 5) |
                          t->tm_mday);
        clock = (uint16_t)((t->tm_hour << 11) | (t->tm_min << 5) |
                           (t->tm_sec / 2));
    }
    memset(e, 0, sizeof(*e));
    memcpy(e->name, name83, 11);
    e->attr = attr;
    e->crt_time = clock;
    e->crt_date = date;
    e->last_access_date = date;
    e->write_time = clock;
    e->write_date = date;
    e->first_cluster_hi = (uint16_t)(cluster >> 16);
    e->first_cluster_lo = (uint16_t)(cluster & 0xFFFF);
    e->file_size = 0;
}

static int create_check_name(struct fat32 *fs, const char *cmd,
                             const char *name, char name83[11])
{
    struct dir_entry existing;

    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0 ||
        strchr(name, '/') != NULL || fat32_name_to_83(name, name83) != 0) {
        printf("Error: %s: '%s' is not a valid name\n", cmd, name);
        return -1;
    }
    if (fat32_find_entry83(fs, fs->cwd_cluster, name83, &existing, NULL) == 0) {
        printf("Error: %s: '%s' already exists\n", cmd, name);
        return -1;
    }
    return 0;
}

static void create_free_chain(struct fat32 *fs, uint32_t cluster)
{
    uint32_t hops = 0;

    while (!fat32_is_end(fs, cluster) && hops++ <= fs->data_clusters) {
        uint32_t next = fat32_read_fat(fs, cluster);

        fat32_write_fat(fs, cluster, 0);
        cluster = next;
    }
}

void cmd_mkdir(struct fat32 *fs, int argc, char **argv)
{
    char name83[11];
    struct dir_entry dot, dotdot, entry;
    uint32_t cluster, parent;
    uint64_t slot, base;

    if (argc != 2) {
        printf("Error: usage: mkdir [DIRNAME]\n");
        return;
    }
    if (create_check_name(fs, "mkdir", argv[1], name83) != 0)
        return;
    cluster = create_alloc_cluster(fs);
    if (cluster == 0) {
        printf("Error: mkdir: no free space in the image\n");
        return;
    }
    if (create_free_slot(fs, fs->cwd_cluster, &slot) != 0) {
        create_free_chain(fs, cluster);
        printf("Error: mkdir: no free space in the image\n");
        return;
    }
    parent = fs->cwd_cluster == fs->root_cluster ? 0 : fs->cwd_cluster;
    create_fill_entry(&dot, ".          ", ATTR_DIRECTORY, cluster);
    create_fill_entry(&dotdot, "..         ", ATTR_DIRECTORY, parent);
    create_fill_entry(&entry, name83, ATTR_DIRECTORY, cluster);
    base = fat32_cluster_offset(fs, cluster);
    if (fat32_write_at(fs, base, &dot, sizeof(dot)) != 0 ||
        fat32_write_at(fs, base + sizeof(dot), &dotdot, sizeof(dotdot)) != 0 ||
        fat32_write_at(fs, slot, &entry, sizeof(entry)) != 0) {
        create_free_chain(fs, cluster);
        printf("Error: mkdir: could not write to the image\n");
        return;
    }
    fat32_sync_fsinfo(fs);
}

void cmd_creat(struct fat32 *fs, int argc, char **argv)
{
    char name83[11];
    struct dir_entry entry;
    uint64_t slot;

    if (argc != 2) {
        printf("Error: usage: creat [FILENAME]\n");
        return;
    }
    if (create_check_name(fs, "creat", argv[1], name83) != 0)
        return;
    if (create_free_slot(fs, fs->cwd_cluster, &slot) != 0) {
        printf("Error: creat: no free space in the image\n");
        return;
    }
    create_fill_entry(&entry, name83, ATTR_ARCHIVE, 0);
    if (fat32_write_at(fs, slot, &entry, sizeof(entry)) != 0) {
        printf("Error: creat: could not write to the image\n");
        return;
    }
    fat32_sync_fsinfo(fs);
}
