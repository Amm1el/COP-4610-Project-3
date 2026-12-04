/*
 * read.c - Part 4: the open-file table and the open, close, lsof, lseek and
 * read commands.
 *
 * Open files are identified by the directory that holds them plus their
 * on-disk 8.3 name. The file size and first cluster are always looked up in
 * the directory again when needed, so changes made by write, mv or rm are
 * seen here.
 */
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "fat32.h"

static struct open_file open_files[MAX_OPEN_FILES];

/* ---- helpers shared with the other parts ---- */

struct open_file *openfile_find(const struct fat32 *fs, const char *name)
{
    char name83[11];
    int i;

    if (fat32_name_to_83(name, name83) != 0)
        return NULL;
    for (i = 0; i < MAX_OPEN_FILES; i++) {
        if (open_files[i].in_use && open_files[i].dir_cluster == fs->cwd_cluster &&
            memcmp(open_files[i].name83, name83, 11) == 0)
            return &open_files[i];
    }
    return NULL;
}

int openfile_in_dir(const struct fat32 *fs, uint32_t dir_cluster)
{
    int i;
    uint32_t want = dir_cluster < 2 ? fs->root_cluster : dir_cluster;

    for (i = 0; i < MAX_OPEN_FILES; i++) {
        uint32_t have = open_files[i].dir_cluster;

        if (open_files[i].in_use && (have < 2 ? fs->root_cluster : have) == want)
            return 1;
    }
    return 0;
}

int openfile_is_open(uint32_t dir_cluster, const char *name83)
{
    int i;

    for (i = 0; i < MAX_OPEN_FILES; i++) {
        if (open_files[i].in_use && open_files[i].dir_cluster == dir_cluster &&
            memcmp(open_files[i].name83, name83, 11) == 0)
            return 1;
    }
    return 0;
}

/* ---- local helpers ---- */

/* Parses -r, -w, -rw or -wr. Returns the mode bits, or 0 if invalid. */
static int parse_flags(const char *flags)
{
    if (strcmp(flags, "-r") == 0)
        return OPEN_READ;
    if (strcmp(flags, "-w") == 0)
        return OPEN_WRITE;
    if (strcmp(flags, "-rw") == 0 || strcmp(flags, "-wr") == 0)
        return OPEN_READ | OPEN_WRITE;
    return 0;
}

/* Parses a non-negative decimal number. Returns 0 on success, -1 otherwise. */
static int parse_number(const char *text, uint32_t *value)
{
    char *end;
    unsigned long n;

    if (text[0] < '0' || text[0] > '9')
        return -1;
    errno = 0;
    n = strtoul(text, &end, 10);
    if (*end != '\0' || errno != 0 || n > UINT32_MAX)
        return -1;
    *value = (uint32_t)n;
    return 0;
}

/* Full path in the image of NAME inside the current directory. */
static void build_path(const struct fat32 *fs, const char *name, char *out,
                       size_t out_size)
{
    snprintf(out, out_size, "%s/%s", fs->cwd_path, name);
}

/*
 * Looks NAME up in the current directory and reports problems the same way
 * for every command. Returns 0 and fills ENTRY when NAME is a regular file.
 */
static int lookup_file(struct fat32 *fs, const char *name,
                       struct dir_entry *entry)
{
    if (fat32_find_entry(fs, fs->cwd_cluster, name, entry, NULL) != 0) {
        printf("error: '%s' does not exist\n", name);
        return -1;
    }
    if (entry->attr & ATTR_DIRECTORY) {
        printf("error: '%s' is a directory\n", name);
        return -1;
    }
    return 0;
}

/* ---- commands ---- */

void cmd_open(struct fat32 *fs, int argc, char **argv)
{
    struct dir_entry entry;
    struct open_file *slot = NULL;
    int mode, i;

    if (argc != 3) {
        printf("error: usage: open [FILENAME] [FLAGS]\n");
        return;
    }
    mode = parse_flags(argv[2]);
    if (mode == 0) {
        printf("error: invalid mode '%s' (use -r, -w, -rw or -wr)\n", argv[2]);
        return;
    }
    if (lookup_file(fs, argv[1], &entry) != 0)
        return;
    if (openfile_find(fs, argv[1]) != NULL) {
        printf("error: '%s' is already opened\n", argv[1]);
        return;
    }
    for (i = 0; i < MAX_OPEN_FILES; i++) {
        if (!open_files[i].in_use) {
            slot = &open_files[i];
            break;
        }
    }
    if (slot == NULL) {
        printf("error: too many open files (maximum %d)\n", MAX_OPEN_FILES);
        return;
    }
    memset(slot, 0, sizeof(*slot));
    slot->in_use = 1;
    strncpy(slot->name, argv[1], sizeof(slot->name) - 1);
    strncpy(slot->flags, argv[2], sizeof(slot->flags) - 1);
    build_path(fs, argv[1], slot->path, sizeof(slot->path));
    slot->mode = mode;
    slot->dir_cluster = fs->cwd_cluster;
    fat32_name_to_83(argv[1], slot->name83);
    slot->offset = 0;
}

void cmd_close(struct fat32 *fs, int argc, char **argv)
{
    struct dir_entry entry;
    struct open_file *file;

    if (argc != 2) {
        printf("error: usage: close [FILENAME]\n");
        return;
    }
    if (lookup_file(fs, argv[1], &entry) != 0)
        return;
    file = openfile_find(fs, argv[1]);
    if (file == NULL) {
        printf("error: '%s' is not opened\n", argv[1]);
        return;
    }
    memset(file, 0, sizeof(*file));
}

void cmd_lsof(struct fat32 *fs, int argc, char **argv)
{
    int i, any = 0;

    (void)fs;
    (void)argv;
    if (argc != 1) {
        printf("error: usage: lsof\n");
        return;
    }
    for (i = 0; i < MAX_OPEN_FILES; i++) {
        if (!open_files[i].in_use)
            continue;
        if (!any) {
            printf("%-5s %-12s %-5s %-10s %s\n", "INDEX", "NAME", "MODE",
                   "OFFSET", "PATH");
            any = 1;
        }
        printf("%-5d %-12s %-5s %-10u %s\n", i, open_files[i].name,
               open_files[i].flags, open_files[i].offset, open_files[i].path);
    }
    if (!any)
        printf("no files are opened\n");
}

void cmd_lseek(struct fat32 *fs, int argc, char **argv)
{
    struct dir_entry entry;
    struct open_file *file;
    uint32_t offset;

    if (argc != 3) {
        printf("error: usage: lseek [FILENAME] [OFFSET]\n");
        return;
    }
    if (lookup_file(fs, argv[1], &entry) != 0)
        return;
    file = openfile_find(fs, argv[1]);
    if (file == NULL) {
        printf("error: '%s' is not opened\n", argv[1]);
        return;
    }
    if (parse_number(argv[2], &offset) != 0) {
        printf("error: invalid offset '%s'\n", argv[2]);
        return;
    }
    if (offset > entry.file_size) {
        printf("error: offset %u is larger than the file size (%u bytes)\n",
               offset, entry.file_size);
        return;
    }
    file->offset = offset;
}

/*
 * Copies up to LEN bytes of the file that starts at FIRST_CLUSTER, beginning
 * at byte OFFSET, into BUF. Walks the FAT chain. Returns the bytes copied, or
 * -1 if the image is damaged.
 */
static long read_chain(struct fat32 *fs, uint32_t first_cluster,
                       uint32_t offset, uint32_t len, uint8_t *buf)
{
    uint32_t cluster = first_cluster;
    uint32_t skip = offset / fs->cluster_bytes;
    uint32_t within = offset % fs->cluster_bytes;
    uint32_t done = 0;

    while (skip > 0) {
        if (fat32_is_end(fs, cluster))
            return -1;
        cluster = fat32_read_fat(fs, cluster);
        skip--;
    }
    while (done < len) {
        uint32_t chunk = fs->cluster_bytes - within;

        if (fat32_is_end(fs, cluster))
            return -1;
        if (chunk > len - done)
            chunk = len - done;
        if (fat32_read_at(fs, fat32_cluster_offset(fs, cluster) + within,
                          buf + done, chunk) != 0)
            return -1;
        done += chunk;
        within = 0;
        if (done < len)
            cluster = fat32_read_fat(fs, cluster);
    }
    return (long)done;
}

void cmd_read(struct fat32 *fs, int argc, char **argv)
{
    struct dir_entry entry;
    struct open_file *file;
    uint32_t size, available, count;
    uint8_t *buf;
    long got;

    if (argc != 3) {
        printf("error: usage: read [FILENAME] [SIZE]\n");
        return;
    }
    if (lookup_file(fs, argv[1], &entry) != 0)
        return;
    file = openfile_find(fs, argv[1]);
    if (file == NULL) {
        printf("error: '%s' is not opened\n", argv[1]);
        return;
    }
    if (!(file->mode & OPEN_READ)) {
        printf("error: '%s' is not opened for reading\n", argv[1]);
        return;
    }
    if (parse_number(argv[2], &size) != 0) {
        printf("error: invalid size '%s'\n", argv[2]);
        return;
    }
    if (file->offset >= entry.file_size) {
        file->offset = entry.file_size;         /* at end of file: nothing to read */
        printf("\n");
        return;
    }
    available = entry.file_size - file->offset;
    count = size < available ? size : available;
    if (count == 0) {
        printf("\n");
        return;
    }
    buf = malloc(count);
    if (buf == NULL) {
        printf("error: out of memory\n");
        return;
    }
    got = read_chain(fs, fat32_entry_cluster(&entry), file->offset, count, buf);
    if (got < 0) {
        printf("error: could not read '%s' (damaged cluster chain)\n", argv[1]);
        free(buf);
        return;
    }
    fwrite(buf, 1, (size_t)got, stdout);
    printf("\n");
    file->offset += (uint32_t)got;
    free(buf);
}
