# Project 3: FAT32 File System Utility

COP4610 Operating Systems, Group 27

A user-space, shell-like utility that mounts a FAT32 image and lets you
navigate and manipulate it.

## Group Members

- Nathan Agosto
- Ammiel Bowen
- Akshat Thapliyal

## Division of Labor (before)

| Part | Assigned to |
|---|---|
| Part 1: Mounting File Image (mount, `info`, `exit`) | Ammiel Bowen |
| Part 2: Navigation (`cd`, `ls`) | Nathan Agosto |
| Part 3: Create (`mkdir`, `creat`) | Akshat Thapliyal |
| Part 4: Read (`open`, `close`, `lsof`, `lseek`, `read`) | Ammiel Bowen |
| Part 5: Update (`write`, `mv`) | Nathan Agosto |
| Part 6: Delete (`rm`, `rmdir`) | Akshat Thapliyal |

## Division of Labor (after)

| Part | Completed by |
|---|---|
| Part 1 | Ammiel Bowen |
| Part 2 | [Nathan Agosto: confirm before submitting] |
| Part 3 | [Akshat Thapliyal: confirm before submitting] |
| Part 4 | Ammiel Bowen |
| Part 5 | [Nathan Agosto: confirm before submitting] |
| Part 6 | [Akshat Thapliyal: confirm before submitting] |

## File Listing

```
.
├── Makefile            builds bin/filesys
├── README.md
├── .gitignore          keeps binaries and object files out of the repo
├── include/
│   └── fat32.h         shared structs, helper prototypes, command prototypes
└── src/
    ├── main.c          Part 1: shell loop, tokenizer, command dispatch
    ├── fat32.c         Part 1: mounting, info, cluster/FAT/directory helpers
    ├── read.c          Part 4: open file table, open/close/lsof/lseek/read
    ├── nav.c           Part 2: cd, ls
    ├── create.c        Part 3: mkdir, creat
    ├── update.c        Part 5: write, mv
    ├── delete.c        Part 6: rm, rmdir
    └── stubs.c         temporary placeholders for unfinished commands
                        (delete this file once every part is merged)
```

`bin/` and `obj/` are created by `make` and are not committed.

## Compile and Run

```
make
./bin/filesys [FAT32 image]
```

Example:

```
$ ./bin/filesys fat32.img
fat32.img/> info
fat32.img/> exit
```

The prompt is `[IMAGE_NAME]/[PATH_IN_IMAGE]/>`. `make clean` removes `bin/`
and `obj/`. The program compiles with `gcc -std=gnu99 -Wall -Wextra -pedantic`
and uses only the standard C library.

## Implemented Commands (Parts 1 and 4)

| Command | Behavior |
|---|---|
| `info` | Prints root cluster, bytes per sector, sectors per cluster, clusters in the data region, entries in one FAT, and image size in bytes |
| `exit` | Closes the image and frees allocated memory |
| `open [FILE] [-r\|-w\|-rw\|-wr]` | Adds the file to the open-file table (maximum 10) with offset 0 |
| `close [FILE]` | Removes the file from the open-file table |
| `lsof` | Lists index, name, mode, offset and path of every opened file |
| `lseek [FILE] [OFFSET]` | Sets the file's offset (error if larger than the file size) |
| `read [FILE] [SIZE]` | Prints up to SIZE bytes from the current offset and advances the offset |

## Design Notes

- Every command has the signature `void cmd_NAME(struct fat32 *fs, int argc,
  char **argv)` and prints its own error messages. Errors never change the
  image.
- File names are converted to the 11-byte upper-case 8.3 form used on disk, so
  `small` and `SMALL` refer to the same file. Long-name entries, deleted
  entries and the volume label are skipped.
- Open files are identified by their directory's first cluster plus the 8.3
  name. The size and first cluster are looked up again on every `read` and
  `lseek`, so changes made by `write`, `mv` or `rm` are seen immediately.
- Shared helpers in `fat32.c` (`fat32_find_entry`, `fat32_read_fat`,
  `fat32_write_fat`, `fat32_cluster_offset`, `fat32_read_at`,
  `fat32_write_at`) are available to every part. `read.c` also exports
  `openfile_find`, `openfile_in_dir` and `openfile_is_open` so that `write`,
  `mv`, `rm` and `rmdir` can check the open-file table.

## Considerations

- `lsof` prints the mode exactly as the user typed it (for example `-rw`).
- Arguments of the wrong count print a usage error.
- Tested on a FAT32 image built with `mkfs.fat` and `mtools` (multi-cluster
  files, empty files, subdirectories, cluster-boundary reads) and with
  AddressSanitizer/UBSan. [Test results on linprog: fill in after testing.]

## AI Assistance

Parts 1 and 4 (`src/main.c`, `src/fat32.c`, `src/read.c`, `include/fat32.h`,
`src/stubs.c`, and the Makefile) were written with help from Claude (Claude
Sonnet 5.5, Anthropic) and then tested by the author. The AI was used to
write the code and to generate the test image and test scripts. The chat
transcript is saved. [Ammiel: add what you reviewed or changed yourself.]
