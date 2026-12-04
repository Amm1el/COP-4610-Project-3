/*
 * main.c - Part 1: the shell loop. Mounts the image given in argv[1], prints
 * the prompt, splits each line into tokens, and hands the tokens to the
 * command functions.
 */
#include <stdlib.h>
#include <string.h>

#include "fat32.h"

#define LINE_MAX_LEN 8192
#define MAX_TOKENS 64

struct command {
    const char *name;
    void (*run)(struct fat32 *fs, int argc, char **argv);
};

static const struct command commands[] = {
    {"info", cmd_info},   {"cd", cmd_cd},       {"ls", cmd_ls},
    {"mkdir", cmd_mkdir}, {"creat", cmd_creat}, {"open", cmd_open},
    {"close", cmd_close}, {"lsof", cmd_lsof},   {"lseek", cmd_lseek},
    {"read", cmd_read},   {"write", cmd_write}, {"mv", cmd_mv},
    {"rm", cmd_rm},       {"rmdir", cmd_rmdir},
};

/*
 * Splits LINE in place into tokens separated by spaces or tabs. A section
 * wrapped in double quotes is kept together as one token (quotes removed),
 * which is how the write command receives its STRING. Returns the number of
 * tokens, or -1 if a quote is never closed or there are too many tokens.
 */
static int tokenize(char *line, char **tokens, int max_tokens)
{
    int count = 0;
    char *p = line;

    while (*p != '\0') {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
            p++;
        if (*p == '\0')
            break;
        if (count >= max_tokens)
            return -1;
        if (*p == '"') {
            tokens[count++] = ++p;
            while (*p != '\0' && *p != '"')
                p++;
            if (*p == '\0')
                return -1;
            *p++ = '\0';
        } else {
            tokens[count++] = p;
            while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n' &&
                   *p != '\r')
                p++;
            if (*p != '\0')
                *p++ = '\0';
        }
    }
    return count;
}

static void print_prompt(const struct fat32 *fs)
{
    printf("%s%s/> ", fs->image_name, fs->cwd_path);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    struct fat32 *fs;
    char line[LINE_MAX_LEN];

    if (argc != 2) {
        fprintf(stderr, "usage: %s [FAT32 ISO]\n", argv[0]);
        return 1;
    }
    fs = fat32_mount(argv[1]);
    if (fs == NULL)
        return 1;

    for (;;) {
        char *tokens[MAX_TOKENS];
        int count;
        size_t i;
        int found = 0;

        print_prompt(fs);
        if (fgets(line, sizeof(line), stdin) == NULL)
            break;                              /* end of input: leave quietly */
        if (strchr(line, '\n') == NULL && !feof(stdin)) {
            int c;

            while ((c = getchar()) != '\n' && c != EOF)
                ;                               /* drop the rest of a long line */
            printf("error: command line too long\n");
            continue;
        }
        count = tokenize(line, tokens, MAX_TOKENS);
        if (count < 0) {
            printf("error: unmatched quote or too many arguments\n");
            continue;
        }
        if (count == 0)
            continue;
        if (strcmp(tokens[0], "exit") == 0) {
            if (count != 1) {
                printf("error: usage: exit\n");
                continue;
            }
            break;
        }
        for (i = 0; i < sizeof(commands) / sizeof(commands[0]); i++) {
            if (strcmp(tokens[0], commands[i].name) == 0) {
                commands[i].run(fs, count, tokens);
                found = 1;
                break;
            }
        }
        if (!found)
            printf("error: unknown command '%s'\n", tokens[0]);
    }
    fat32_unmount(fs);
    return 0;
}
