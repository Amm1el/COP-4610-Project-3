/*
 * fat32.h - shared definitions for the Project 3 FAT32 utility.
 *
 * Every command is a function with the same signature:
 *     void cmd_NAME(struct fat32 *fs, int argc, char **argv);
 * argv[0] is the command name, argv[1..] are the arguments, and the command
 * must print its own error message when something is wrong.
 *
 * Part 1 (fat32.c, main.c) provides the helpers below. Part 4 (read.c)
 * provides the open-file table functions at the bottom of this file.
 */
#ifndef FAT32_H
#define FAT32_H

#include <stdint.h>
#include <stdio.h>

#define NAME_83_LEN 11      /* 8 name bytes + 3 extension bytes */
#define PATH_MAX_LEN 256
#define MAX_OPEN_FILES 10

/* Directory entry attribute bits */
#define ATTR_READ_ONLY 0x01
#define ATTR_HIDDEN 0x02
#define ATTR_SYSTEM 0x04
#define ATTR_VOLUME_ID 0x08
#define ATTR_DIRECTORY 0x10
#define ATTR_ARCHIVE 0x20
#define ATTR_LONG_NAME 0x0F

/* FAT entry values (top 4 bits are reserved and must be masked off) */
#define FAT_MASK 0x0FFFFFFFu
#define FAT_BAD 0x0FFFFFF7u
#define FAT_EOC 0x0FFFFFF8u     /* anything >= this is end of chain */

/* One 32-byte short directory entry, exactly as stored on disk. */
struct dir_entry {
    uint8_t name[11];
    uint8_t attr;
    uint8_t nt_reserved;
    uint8_t crt_time_tenth;
    uint16_t crt_time;
    uint16_t crt_date;
    uint16_t last_access_date;
    uint16_t first_cluster_hi;
    uint16_t write_time;
    uint16_t write_date;
    uint16_t first_cluster_lo;
    uint32_t file_size;
} __attribute__((packed));

/* State of the mounted image. Created by fat32_mount(). */
struct fat32 {
    FILE *img;                      /* image opened for reading and writing */
    char image_name[PATH_MAX_LEN];  /* file name of the image, for the prompt */
    char image_path[PATH_MAX_LEN];  /* path the image was opened with */
    uint32_t bytes_per_sector;
    uint32_t sectors_per_cluster;
    uint32_t reserved_sectors;
    uint32_t num_fats;
    uint32_t fat_size_sectors;      /* sectors in ONE fat */
    uint32_t root_cluster;
    uint32_t total_sectors;
    uint32_t first_data_sector;
    uint32_t data_clusters;         /* total # of clusters in the data region */
    uint32_t fat_entries;           /* # of entries in one FAT */
    uint32_t cluster_bytes;         /* bytes per cluster */
    uint64_t image_size;            /* size of the image file in bytes */

    uint32_t cwd_cluster;           /* first cluster of the current directory */
    char cwd_path[PATH_MAX_LEN];    /* "" at the root, "/A/B" below it */
};

/* ---- Part 1: mounting and low-level helpers (fat32.c) ---- */

/* Opens and parses the image. Returns NULL (after printing why) on failure. */
struct fat32 *fat32_mount(const char *path);

/* Closes the image and frees everything allocated by fat32_mount(). */
void fat32_unmount(struct fat32 *fs);

/* Byte offset in the image of the first byte of data cluster N (N >= 2). */
uint64_t fat32_cluster_offset(const struct fat32 *fs, uint32_t cluster);

/* Raw reads and writes at a byte offset. Return 0 on success, -1 on error. */
int fat32_read_at(struct fat32 *fs, uint64_t offset, void *buf, size_t len);
int fat32_write_at(struct fat32 *fs, uint64_t offset, const void *buf,
                   size_t len);

/* FAT access. read returns the next cluster (masked); write updates every
 * copy of the FAT. Return 0 on success for write, -1 on error. */
uint32_t fat32_read_fat(struct fat32 *fs, uint32_t cluster);
int fat32_write_fat(struct fat32 *fs, uint32_t cluster, uint32_t value);

/* 1 if the FAT value ends a chain (end-of-chain, bad, free or out of range). */
int fat32_is_end(const struct fat32 *fs, uint32_t value);

/* First cluster of an entry, combining the high and low 16 bits. */
uint32_t fat32_entry_cluster(const struct dir_entry *e);

/*
 * Converts a user-typed name ("FILE", "FILE.TXT", "docs") into the 11-byte
 * space-padded upper-case form stored on disk. Returns 0 on success, -1 if
 * the name is empty or too long.
 */
int fat32_name_to_83(const char *name, char out[11]);

/* Converts an on-disk 11-byte name into a printable string (no padding). */
void fat32_83_to_name(const uint8_t raw[11], char *out);

/*
 * Searches directory DIR_CLUSTER (a cluster < 2 means the root) for NAME.
 * Skips long-name entries, deleted entries and the volume label.
 * On success returns 0 and fills ENTRY and, when non-NULL, ENTRY_OFFSET with
 * the byte offset of the 32-byte entry in the image. Returns -1 if not found.
 */
int fat32_find_entry(struct fat32 *fs, uint32_t dir_cluster, const char *name,
                     struct dir_entry *entry, uint64_t *entry_offset);

/* Same as fat32_find_entry but takes the exact 11-byte on-disk name, so it can
 * also find "." and "..". */
int fat32_find_entry83(struct fat32 *fs, uint32_t dir_cluster,
                       const char name83[11], struct dir_entry *entry,
                       uint64_t *entry_offset);

/* Recounts the free clusters and rewrites the FSInfo sector so the image stays
 * consistent (fsck.fat complains otherwise). Call it after any command that
 * allocates or frees clusters: write, mkdir, creat, rm, rmdir, mv. */
void fat32_sync_fsinfo(struct fat32 *fs);

/* ---- Part 1: commands (fat32.c) ---- */
void cmd_info(struct fat32 *fs, int argc, char **argv);

/* ---- Commands owned by the other parts (one per file) ---- */
void cmd_cd(struct fat32 *fs, int argc, char **argv);      /* nav.c    */
void cmd_ls(struct fat32 *fs, int argc, char **argv);      /* nav.c    */
void cmd_mkdir(struct fat32 *fs, int argc, char **argv);   /* create.c */
void cmd_creat(struct fat32 *fs, int argc, char **argv);   /* create.c */
void cmd_write(struct fat32 *fs, int argc, char **argv);   /* update.c */
void cmd_mv(struct fat32 *fs, int argc, char **argv);      /* update.c */
void cmd_rm(struct fat32 *fs, int argc, char **argv);      /* delete.c */
void cmd_rmdir(struct fat32 *fs, int argc, char **argv);   /* delete.c */

/* ---- Part 4: reading and the open-file table (read.c) ---- */
void cmd_open(struct fat32 *fs, int argc, char **argv);
void cmd_close(struct fat32 *fs, int argc, char **argv);
void cmd_lsof(struct fat32 *fs, int argc, char **argv);
void cmd_lseek(struct fat32 *fs, int argc, char **argv);
void cmd_read(struct fat32 *fs, int argc, char **argv);

#define OPEN_READ 0x1
#define OPEN_WRITE 0x2

struct open_file {
    int in_use;
    char name[NAME_83_LEN + 2]; /* name as typed by the user */
    char path[PATH_MAX_LEN];        /* full path in the image, e.g. /A/FILE */
    char flags[4];                  /* flag string as typed: "-r", "-rw", ... */
    int mode;                       /* OPEN_READ and/or OPEN_WRITE */
    uint32_t dir_cluster;           /* directory that holds the file */
    char name83[11];                /* on-disk name inside that directory */
    uint32_t offset;                /* current read/write offset in bytes */
};

/* The open file called NAME in the current directory, or NULL. The write
 * command uses this to check the mode and to update the offset. */
struct open_file *openfile_find(const struct fat32 *fs, const char *name);

/* 1 if any file is open whose parent directory is DIR_CLUSTER. rmdir uses it. */
int openfile_in_dir(const struct fat32 *fs, uint32_t dir_cluster);

/* 1 if the file NAME in directory DIR_CLUSTER is open. rm and mv use it. */
int openfile_is_open(uint32_t dir_cluster, const char *name83);

#endif /* FAT32_H */
