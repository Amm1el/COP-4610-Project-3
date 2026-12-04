#ifndef FAT32_OPS_H
#define FAT32_OPS_H

#include <inttypes.h>
#include <stdio.h>
#include <stdbool.h>

//IDK about these
#define BUF_SIZE 8184
#define BUFFER_SIZE 512
#define BS_OEMName_LENGTH 8
#define BS_VolLab_LENGTH 11
#define BS_FilSysType_LENGTH 8
#define ATTR_DIRECTORY 0x10
#define ATTR_VOLUME_ID 0x08
#define ATTR_HIDDEN 0x02

//Use these
#define MAX_FILENAME_SIZE 8
#define MAX_EXTENTION_SIZE 3
#define MAX_OPEN_FILES 10

#pragma pack(push)
#pragma pack(1)
struct fat32BS_struct 
{
    char BS_jmpBoot[3];
    char BS_OEMName[BS_OEMName_LENGTH];
    uint16_t BPB_BytesPerSec;
    uint8_t BPB_SecPerClus;
    uint16_t BPB_RsvdSecCnt;
    uint8_t BPB_NumFATs;
    uint16_t BPB_RootEntCnt;
    uint16_t BPB_TotSec16;
    uint8_t BPB_Media;
    uint16_t BPB_FATSz16;
    uint16_t BPB_SecPerTrk;
    uint16_t BPB_NumHeads;
    uint32_t BPB_HiddSec;
    uint32_t BPB_TotSec32;
    uint32_t BPB_FATSz32;
    uint16_t BPB_ExtFlags;
    uint8_t BPB_FSVerLow;
    uint8_t BPB_FSVerHigh;
    uint32_t BPB_RootClus;
    uint16_t BPB_FSInfo;
    uint16_t BPB_BkBootSec;
    char BPB_reserved[12];
    uint8_t BS_DrvNum;
    uint8_t BS_Reserved1;
    uint8_t BS_BootSig;
    uint32_t BS_VolID;
    char BS_VolLab[BS_VolLab_LENGTH];
    char BS_FilSysType[BS_FilSysType_LENGTH];
    char BS_CodeReserved[420];
    uint8_t BS_SigA;
    uint8_t BS_SigB;
};
#pragma pack(pop)
typedef struct fat32BS_struct fat32BS;

#pragma pack(push)
#pragma pack(1)
struct Fat32Dir 
{
    char DIR_Name[11];
    uint8_t DIR_Attr;
    uint8_t DIR_NTRes;
    uint8_t DIR_CrtTimeTenth;
    uint16_t DIR_CrtTime;
    uint16_t DIR_CrtDate;
    uint16_t DIR_LstAccDate;
    uint16_t DIR_FirstHighClus;
    uint16_t DIR_WrtTime;
    uint16_t DIR_WrtDate;
    uint16_t DIR_FirstLowClus;
    uint32_t DIR_FileSize;

};
#pragma pack(pop)
typedef struct Fat32Dir fat32Dir;

#pragma pack(push)
#pragma pack(1)
struct fatEntry_struct 
{
    unsigned char value[4];
};
#pragma pack(pop)
typedef struct fatEntry_struct fatEntry;

typedef struct fatOpenFile
{
    char name[13];
    bool used;
    bool writeMode;
    uint64_t offset;
    uint64_t entrySector;
    size_t entryOffset;
}fatOpenFile;


struct fat32;
/* Points the globals below at the mounted image (defined in nav.c). */
void ops_attach(struct fat32 *fs);

void cd(char* folderPath);
void ls();
void fatOpen(char* filename, char* mode);
void fatClose(char* filename);
void fatWrite(char* filename, const char* string);
void mv(uint32_t current_dir_cluster_number, char *source, char *destination);

extern fat32BS bootSector;
extern fat32BS* bs;
extern unsigned char *buf;
extern unsigned char *bootbuffer;
extern uint64_t curDirClus;
extern char *vol_ID;
extern char *filepath;
extern int fatmirrored;
extern FILE* fp;
extern fatOpenFile openFiles[MAX_OPEN_FILES];

#endif /* FAT32_OPS_H */