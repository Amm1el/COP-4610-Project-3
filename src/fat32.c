/*
 * fat32.c - Part 1: mounting the image, the "info" command, and the
 * low-level helpers (cluster math, FAT access, directory lookup) that every
 * other part builds on.
 */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "fat32.h"

/* Little-endian field readers for the boot sector. */
static uint32_t le16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t le32(const uint8_t *p)
{
    return le16(p) | (le16(p + 2) << 16);
}

/* Final component of a path, without needing POSIX basename(). */
static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');

    return slash ? slash + 1 : path;
}

int fat32_read_at(struct fat32 *fs, uint64_t offset, void *buf, size_t len)
{
    if (offset + len > fs->image_size)
        return -1;
    if (fseek(fs->img, (long)offset, SEEK_SET) != 0)
        return -1;
    return fread(buf, 1, len, fs->img) == len ? 0 : -1;
}

int fat32_write_at(struct fat32 *fs, uint64_t offset, const void *buf,
                   size_t len)
{
    if (offset + len > fs->image_size)
        return -1;
    if (fseek(fs->img, (long)offset, SEEK_SET) != 0)
        return -1;
    if (fwrite(buf, 1, len, fs->img) != len)
        return -1;
    return fflush(fs->img) == 0 ? 0 : -1;
}

uint64_t fat32_cluster_offset(const struct fat32 *fs, uint32_t cluster)
{
    uint64_t sector = (uint64_t)fs->first_data_sector +
                      (uint64_t)(cluster - 2) * fs->sectors_per_cluster;

    return sector * fs->bytes_per_sector;
}

uint32_t fat32_read_fat(struct fat32 *fs, uint32_t cluster)
{
    uint8_t raw[4];
    uint64_t offset;

    if (cluster >= fs->fat_entries)
        return FAT_BAD;
    offset = (uint64_t)fs->reserved_sectors * fs->bytes_per_sector +
             (uint64_t)cluster * 4;
    if (fat32_read_at(fs, offset, raw, 4) != 0)
        return FAT_BAD;
    return le32(raw) & FAT_MASK;
}

int fat32_write_fat(struct fat32 *fs, uint32_t cluster, uint32_t value)
{
    uint8_t raw[4];
    uint32_t old, copy;
    uint64_t base, offset;

    if (cluster >= fs->fat_entries)
        return -1;
    base = (uint64_t)fs->reserved_sectors * fs->bytes_per_sector;
    offset = base + (uint64_t)cluster * 4;
    if (fat32_read_at(fs, offset, raw, 4) != 0)
        return -1;
    old = le32(raw);
    value = (old & ~FAT_MASK) | (value & FAT_MASK); /* keep the top 4 bits */
    raw[0] = value & 0xFF;
    raw[1] = (value >> 8) & 0xFF;
    raw[2] = (value >> 16) & 0xFF;
    raw[3] = (value >> 24) & 0xFF;
    for (copy = 0; copy < fs->num_fats; copy++) {
        uint64_t at = offset + (uint64_t)copy * fs->fat_size_sectors *
                                   fs->bytes_per_sector;

        if (fat32_write_at(fs, at, raw, 4) != 0)
            return -1;
    }
    return 0;
}

int fat32_is_end(const struct fat32 *fs, uint32_t value)
{
    return value < 2 || value >= FAT_BAD || value >= fs->fat_entries;
}

uint32_t fat32_entry_cluster(const struct dir_entry *e)
{
    return ((uint32_t)e->first_cluster_hi << 16) | e->first_cluster_lo;
}

int fat32_name_to_83(const char *name, char out[11])
{
    size_t name_len, ext_len = 0, i;
    const char *dot = strchr(name, '.');
    const char *ext = NULL;

    if (name[0] == '\0')
        return -1;
    memset(out, ' ', 11);
    if (dot != NULL) {
        name_len = (size_t)(dot - name);
        ext = dot + 1;
        ext_len = strlen(ext);
    } else {
        name_len = strlen(name);
    }
    if (name_len == 0 || name_len > 8 || ext_len > 3)
        return -1;
    for (i = 0; i < name_len; i++)
        out[i] = (char)toupper((unsigned char)name[i]);
    for (i = 0; i < ext_len; i++)
        out[8 + i] = (char)toupper((unsigned char)ext[i]);
    return 0;
}

void fat32_83_to_name(const uint8_t raw[11], char *out)
{
    int n = 0, i;

    for (i = 0; i < 8 && raw[i] != ' '; i++)
        out[n++] = (char)raw[i];
    if (raw[8] != ' ') {
        out[n++] = '.';
        for (i = 8; i < 11 && raw[i] != ' '; i++)
            out[n++] = (char)raw[i];
    }
    out[n] = '\0';
}

int fat32_find_entry83(struct fat32 *fs, uint32_t dir_cluster,
                       const char want[11], struct dir_entry *entry,
                       uint64_t *entry_offset)
{
    uint32_t cluster = dir_cluster < 2 ? fs->root_cluster : dir_cluster;
    uint32_t hops = 0;

    while (!fat32_is_end(fs, cluster) && hops++ <= fs->data_clusters) {
        uint64_t base = fat32_cluster_offset(fs, cluster);
        uint32_t i, per_cluster = fs->cluster_bytes / sizeof(struct dir_entry);

        for (i = 0; i < per_cluster; i++) {
            struct dir_entry e;
            uint64_t at = base + (uint64_t)i * sizeof(e);

            if (fat32_read_at(fs, at, &e, sizeof(e)) != 0)
                return -1;
            if (e.name[0] == 0x00)
                return -1;              /* no more entries in this directory */
            if (e.name[0] == 0xE5 || e.attr == ATTR_LONG_NAME ||
                (e.attr & ATTR_VOLUME_ID))
                continue;
            if (memcmp(e.name, want, 11) == 0) {
                *entry = e;
                if (entry_offset != NULL)
                    *entry_offset = at;
                return 0;
            }
        }
        cluster = fat32_read_fat(fs, cluster);
    }
    return -1;
}

int fat32_find_entry(struct fat32 *fs, uint32_t dir_cluster, const char *name,
                     struct dir_entry *entry, uint64_t *entry_offset)
{
    char want[11];

    if (fat32_name_to_83(name, want) != 0)
        return -1;
    return fat32_find_entry83(fs, dir_cluster, want, entry, entry_offset);
}

void fat32_sync_fsinfo(struct fat32 *fs)
{
    uint8_t boot[512], info[512];
    uint32_t fsinfo_sector, free_count = 0, next_free = 0xFFFFFFFFu, i;
    uint8_t *fat;
    uint64_t fat_bytes = (uint64_t)fs->fat_size_sectors * fs->bytes_per_sector;

    if (fs->bytes_per_sector != 512 || fat32_read_at(fs, 0, boot, 512) != 0)
        return;
    fsinfo_sector = le16(boot + 48);
    if (fsinfo_sector == 0 || fsinfo_sector == 0xFFFF ||
        fat32_read_at(fs, (uint64_t)fsinfo_sector * 512, info, 512) != 0 ||
        le32(info) != 0x41615252u || le32(info + 484) != 0x61417272u)
        return;                         /* no valid FSInfo sector: nothing to do */
    fat = malloc(fat_bytes);
    if (fat == NULL ||
        fat32_read_at(fs, (uint64_t)fs->reserved_sectors * 512, fat, fat_bytes) != 0) {
        free(fat);
        return;
    }
    for (i = 2; i < fs->data_clusters + 2 && i < fs->fat_entries; i++) {
        if ((le32(fat + (uint64_t)i * 4) & FAT_MASK) == 0) {
            free_count++;
            if (next_free == 0xFFFFFFFFu)
                next_free = i;
        }
    }
    free(fat);
    info[488] = free_count & 0xFF;
    info[489] = (free_count >> 8) & 0xFF;
    info[490] = (free_count >> 16) & 0xFF;
    info[491] = (free_count >> 24) & 0xFF;
    info[492] = next_free & 0xFF;
    info[493] = (next_free >> 8) & 0xFF;
    info[494] = (next_free >> 16) & 0xFF;
    info[495] = (next_free >> 24) & 0xFF;
    fat32_write_at(fs, (uint64_t)fsinfo_sector * 512, info, 512);
}

struct fat32 *fat32_mount(const char *path)
{
    struct fat32 *fs;
    uint8_t boot[512];
    long size;

    fs = calloc(1, sizeof(*fs));
    if (fs == NULL) {
        fprintf(stderr, "error: out of memory\n");
        return NULL;
    }
    fs->img = fopen(path, "r+b");
    if (fs->img == NULL) {
        fprintf(stderr, "error: cannot open image '%s'\n", path);
        free(fs);
        return NULL;
    }
    if (fseek(fs->img, 0, SEEK_END) != 0 || (size = ftell(fs->img)) < 512) {
        fprintf(stderr, "error: '%s' is too small to be a FAT32 image\n", path);
        goto fail;
    }
    fs->image_size = (uint64_t)size;
    if (fseek(fs->img, 0, SEEK_SET) != 0 ||
        fread(boot, 1, sizeof(boot), fs->img) != sizeof(boot)) {
        fprintf(stderr, "error: cannot read the boot sector of '%s'\n", path);
        goto fail;
    }

    fs->bytes_per_sector = le16(boot + 11);
    fs->sectors_per_cluster = boot[13];
    fs->reserved_sectors = le16(boot + 14);
    fs->num_fats = boot[16];
    fs->total_sectors = le32(boot + 32);
    fs->fat_size_sectors = le32(boot + 36);
    fs->root_cluster = le32(boot + 44);

    if (fs->bytes_per_sector == 0 || fs->sectors_per_cluster == 0 ||
        fs->num_fats == 0 || fs->fat_size_sectors == 0 ||
        fs->root_cluster < 2 || (boot[510] != 0x55 || boot[511] != 0xAA)) {
        fprintf(stderr, "error: '%s' is not a valid FAT32 image\n", path);
        goto fail;
    }
    if (fs->total_sectors == 0)
        fs->total_sectors = le16(boot + 19);    /* older 16-bit field */

    fs->first_data_sector = fs->reserved_sectors +
                            fs->num_fats * fs->fat_size_sectors;
    if (fs->total_sectors <= fs->first_data_sector) {
        fprintf(stderr, "error: '%s' has an invalid layout\n", path);
        goto fail;
    }
    fs->data_clusters = (fs->total_sectors - fs->first_data_sector) /
                        fs->sectors_per_cluster;
    fs->fat_entries = fs->fat_size_sectors * fs->bytes_per_sector / 4;
    fs->cluster_bytes = fs->bytes_per_sector * fs->sectors_per_cluster;

    fs->cwd_cluster = fs->root_cluster;
    fs->cwd_path[0] = '\0';
    strncpy(fs->image_path, path, sizeof(fs->image_path) - 1);
    /* No stdio buffering, so the sector-level code in fat32_ops.c, which opens
     * the image on its own, and this handle always see the same bytes. */
    setvbuf(fs->img, NULL, _IONBF, 0);
    strncpy(fs->image_name, base_name(path), sizeof(fs->image_name) - 1);
    return fs;

fail:
    fclose(fs->img);
    free(fs);
    return NULL;
}

void fat32_unmount(struct fat32 *fs)
{
    if (fs == NULL)
        return;
    if (fs->img != NULL)
        fclose(fs->img);
    free(fs);
}

void cmd_info(struct fat32 *fs, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        printf("error: usage: info\n");
        return;
    }
    printf("position of root cluster: %u\n", fs->root_cluster);
    printf("bytes per sector: %u\n", fs->bytes_per_sector);
    printf("sectors per cluster: %u\n", fs->sectors_per_cluster);
    printf("total # of clusters in data region: %u\n", fs->data_clusters);
    printf("# of entries in one FAT: %u\n", fs->fat_entries);
    printf("size of image (in bytes): %llu\n",
           (unsigned long long)fs->image_size);
}
