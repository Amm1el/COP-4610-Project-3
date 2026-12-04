#include "fat32_ops.h"
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <unistd.h>

/* Shared state and forward declarations (moved here from the header). */
fat32BS bootSector;
fat32BS* bs;
unsigned char *buf;
unsigned char *bootbuffer;
uint64_t curDirClus;
char *vol_ID;
char *filepath;
int fatmirrored;
FILE* fp;
fatOpenFile openFiles[MAX_OPEN_FILES];

static int makeShortName(const char* name, char shortName[11]);
static uint32_t directoryEntryCluster(const fat32Dir* entry);
static int readNextCluster(uint32_t clusterNumber, fat32BS* bootSector, uint32_t* nextCluster);
char* whiteSpaceRemove(const char* str);
void setCurrentDir(uint64_t newDirClusterNum);
int readSectorNum(uint64_t sectorNum);
uint64_t getSectorNum(uint64_t clusterNum, fat32BS *b_s);
char* getFileName(const char* file);
uint32_t getNextClusterNum(uint32_t clusterNumber, fat32BS *boot_sector);
static void formatFatName(const char name[11], char formattedName[13]);
static int writeSectorNum(uint64_t sectorNum, const unsigned char* data, size_t length);
static int setFatEntry(uint32_t cluster, uint32_t value);
static int findFreeCluster(uint32_t* freeCluster);
static int findDirectoryEntry(uint32_t cluster, const char shortName[11],
                              uint64_t* entrySector, size_t* entryOffset,
                              fat32Dir* entry);
static int findDirectorySlot(uint32_t cluster, uint64_t* entrySector,
                             size_t* entryOffset);
static fatOpenFile* findOpenFile(const char* filename);




//Navigation 
void cd(char* folderPath)
{
    char requestedName[11];
    if (!makeShortName(folderPath, requestedName))
    {
        printf("Error: Directory name must use the FAT 8.3 format.\n");
        return;
    }

    if (bs == NULL || bs->BPB_SecPerClus == 0 || bs->BPB_BytesPerSec == 0)
    {
        printf("Error: Invalid filesystem parameters.\n");
        return;
    }

    uint64_t firstDataSector = bs->BPB_RsvdSecCnt +
        ((uint64_t)bs->BPB_NumFATs * bs->BPB_FATSz32);
    uint64_t totalSectors = bs->BPB_TotSec32;
    uint64_t clusterCount = totalSectors > firstDataSector
        ? (totalSectors - firstDataSector) / bs->BPB_SecPerClus
        : 0;
    uint64_t maxCluster = clusterCount + 1;
    uint32_t cluster = curDirClus < 2
        ? bs->BPB_RootClus
        : (uint32_t)curDirClus;
    uint32_t foundCluster = 0;
    bool found = false;
    bool directoryEnded = false;

    if (cluster < 2 || cluster > maxCluster) //bad cluster condition
    {
        printf("Error: Invalid current directory cluster.\n");
        return;
    }

    for (uint64_t visited = 0; visited < clusterCount; ++visited) //checking the directories
    {
        uint64_t firstSector = getSectorNum(cluster, bs);
        for (uint32_t sector = 0; sector < bs->BPB_SecPerClus; ++sector)
        {
            if (readSectorNum(firstSector + sector) != 0)
            {
                printf("Error: Unable to read current directory.\n");
                return;
            }

            for (size_t offset = 0;
                 offset + sizeof(fat32Dir) <= bs->BPB_BytesPerSec;
                 offset += sizeof(fat32Dir))
            {
                fat32Dir* dir = (fat32Dir*)&buf[offset];
                unsigned char firstNameByte = (unsigned char)dir->DIR_Name[0];
                if (firstNameByte == 0x00)
                {
                    directoryEnded = true;
                    break;
                }
                if (firstNameByte == 0xe5)
                    continue;

                if ((dir->DIR_Attr & (ATTR_DIRECTORY | ATTR_VOLUME_ID)) ==
                        ATTR_DIRECTORY &&
                    memcmp(requestedName, dir->DIR_Name, sizeof(requestedName)) == 0)
                {
                    foundCluster = directoryEntryCluster(dir);
                    found = true;
                    break;
                }
            }

            if (found || directoryEnded)
                break;
        }

        if (found || directoryEnded)
            break;

        uint32_t nextCluster;
        int nextClusterStatus = readNextCluster(cluster, bs, &nextCluster);
        if (nextClusterStatus < 0)
        {
            printf("Error: Unable to read current directory cluster chain.\n");
            return;
        }
        if (nextClusterStatus == 0)
            break;
        if (nextCluster < 2 || nextCluster > maxCluster ||
            visited + 1 == clusterCount)
        {
            printf("Error: Invalid directory cluster chain.\n");
            return;
        }
        cluster = nextCluster;
    }

    if (!found)
    {
        printf("Error: Directory '%s' does not exist or is not a directory.\n",
               folderPath);
        return;
    }

    if (foundCluster < 2)
        foundCluster = bs->BPB_RootClus;
    if (foundCluster < 2 || foundCluster > maxCluster ||
        readSectorNum(getSectorNum(foundCluster, bs)) != 0)
    {
        printf("Error: Unable to read target directory.\n");
        return;
    }

    curDirClus = foundCluster;
} //reworked by copilot

static int makeShortName(const char* name, char shortName[11]) //makes names for files
{
    size_t baseLength = 0;
    size_t extensionLength = 0;
    bool inExtension = false;

    if (name == NULL || name[0] == '\0')
        return 0;

    memset(shortName, ' ', 11);
    while (*name != '\0')
    {
        unsigned char character = (unsigned char)*name++;
        if (character == '.')
        {
            if (inExtension || baseLength == 0)
                return 0;
            inExtension = true;
            continue;
        }

        if (character <= 0x20 || character == 0x7f ||
            strchr("\"*+,/:;<=>?[\\]|", character) != NULL)
            return 0;

        if (inExtension)
        {
            if (extensionLength == 3)
                return 0;
            shortName[8 + extensionLength++] = (char)toupper(character);
        }

        else
        {
            if (baseLength == 8)
                return 0;
            shortName[baseLength++] = (char)toupper(character);
        }
    }

    return baseLength != 0;
} //added by Copilot

static uint32_t directoryEntryCluster(const fat32Dir* entry) //makes a directory from a cluster
{
    return ((((uint32_t)entry->DIR_FirstHighClus << 16) |
             entry->DIR_FirstLowClus) & 0x0fffffff);
} //added by copilot


char* whiteSpaceRemove(const char* str) 
{
    char* formattedName;
    if (str == NULL)
        return NULL;
    formattedName = malloc(13);
    if (formattedName != NULL)
        formatFatName(str, formattedName);
    return formattedName;
} //reworked by copilot

void setCurrentDir(uint64_t newDirClusterNum) 
{
    if (newDirClusterNum < 2)
        newDirClusterNum = bs->BPB_RootClus;
    curDirClus = newDirClusterNum;
    readSectorNum(getSectorNum(curDirClus, bs));
} //adjusted by copilot

int readSectorNum(uint64_t sectorNum) 
{
    size_t n;
    if (bs == NULL || filepath == NULL || bs->BPB_BytesPerSec == 0)
        return 1;
    if (buf == NULL)
        buf = malloc(BUF_SIZE);
    if (buf == NULL)
        return 1;

    FILE *fp = fopen(filepath, "rb");
    if (fp == NULL)
        return 1;
    if (fseek(fp, (long)sectorNum * bs->BPB_BytesPerSec, SEEK_SET) != 0)
    {
        fclose(fp);
        return 1;
    }
    n = fread(buf, 1, BUF_SIZE, fp);
    fclose(fp);
    return n < bs->BPB_BytesPerSec;
} //major revisions by copilot

uint64_t getSectorNum(uint64_t clusterNum, fat32BS *b_s) 
{
    uint64_t firstDataSector = b_s->BPB_RsvdSecCnt +
        ((uint64_t)b_s->BPB_NumFATs * b_s->BPB_FATSz32);
    return ((clusterNum - 2) * b_s->BPB_SecPerClus) + firstDataSector;
} //basically reworked by copilot

uint32_t getNextClusterNum(uint32_t clusterNumber, fat32BS *boot_sector)
{
    uint32_t nextCluster;
    return readNextCluster(clusterNumber, boot_sector, &nextCluster) == 1
        ? nextCluster
        : 0;
} //completely reworked by Copilot

void ls() 
{
    uint64_t firstDataSector;
    uint64_t totalSectors;
    uint64_t clusterCount;
    uint64_t maxCluster;
    uint64_t cluster;
    bool directoryEnded = false;
    bool chainEnded = false;

    if (bs == NULL || bs->BPB_BytesPerSec == 0 ||
        bs->BPB_BytesPerSec > BUF_SIZE || bs->BPB_SecPerClus == 0) //invalid paramters condition
    {
        printf("Error: Invalid filesystem parameters.\n");
        return;
    }

    firstDataSector = bs->BPB_RsvdSecCnt +
        ((uint64_t)bs->BPB_NumFATs * bs->BPB_FATSz32);
    totalSectors = bs->BPB_TotSec32 != 0
        ? bs->BPB_TotSec32
        : bs->BPB_TotSec16;
    if (totalSectors <= firstDataSector)
    {
        printf("Error: Invalid filesystem size.\n");
        return;
    }

    clusterCount = (totalSectors - firstDataSector) / bs->BPB_SecPerClus;
    maxCluster = clusterCount + 1;
    cluster = curDirClus < 2 ? bs->BPB_RootClus : curDirClus;
    if (cluster < 2 || cluster > maxCluster)
    {
        printf("Error: Invalid current directory cluster.\n");
        return;
    }

    printf("\nDIRECTORY LISTING");
    printf("\nVOL_ID: %s\n\n", vol_ID != NULL ? vol_ID : "");
    printf(".\n..\n");

    for (uint64_t visited = 0; visited < clusterCount; ++visited) //making sure that everything in a directory is shown
    {
        uint64_t firstSector = getSectorNum(cluster, bs);

        for (uint32_t sector = 0; sector < bs->BPB_SecPerClus; ++sector)
        {
            if (readSectorNum(firstSector + sector) != 0)
            {
                printf("Error: Unable to read current directory.\n");
                return;
            }

            for (size_t offset = 0;
                 offset + sizeof(fat32Dir) <= bs->BPB_BytesPerSec;
                 offset += sizeof(fat32Dir))
            {
                fat32Dir* dir = (fat32Dir*)&buf[offset];
                unsigned char firstNameByte = (unsigned char)dir->DIR_Name[0];
                char filename[13];

                if (firstNameByte == 0x00)
                {
                    directoryEnded = true;
                    break;
                }
                if (firstNameByte == 0xe5 ||
                    (dir->DIR_Attr & ATTR_VOLUME_ID) != 0)
                    continue;

                if (memcmp(dir->DIR_Name, ".          ", 11) == 0 ||
                    memcmp(dir->DIR_Name, "..         ", 11) == 0)
                    continue;

                formatFatName(dir->DIR_Name, filename);
                printf("%s\n", filename);
            }

            if (directoryEnded)
                break;
        }

        if (directoryEnded)
            break;

        uint32_t nextCluster;
        int nextClusterStatus = readNextCluster((uint32_t)cluster, bs, &nextCluster);
        if (nextClusterStatus < 0)
        {
            printf("Error: Invalid current directory cluster chain.\n");
            return;
        }
        if (nextClusterStatus == 0)
        {
            chainEnded = true;
            break;
        }
        if (nextCluster > maxCluster)
        {
            printf("Error: Invalid current directory cluster chain.\n");
            return;
        }
        if (visited + 1 == clusterCount)
        {
            printf("Error: Invalid current directory cluster chain.\n");
            return;
        }
        cluster = nextCluster;
    }

    if (!directoryEnded && !chainEnded)
    {
        printf("Error: Invalid current directory cluster chain.\n");
        return;
    }
    printf("---DONE\n");
} //Reworked bycopilot

char* getFileName(const char* file) 
{
    char* filename;
    if (file == NULL)
        return NULL;
    filename = malloc(13);
    if (filename != NULL)
        formatFatName(file, filename);
    return filename;
} //reworked by copilot



//update
void fatOpen(char* filename, char* mode)
{
    if (filename == NULL)
    {
        printf("Error: Invalid filename.\n");
        return;
    }
    if (mode == NULL || (strchr(mode, 'w') == NULL &&
                         strchr(mode, 'r') == NULL))
    {
        printf("Error: Invalid file mode.\n");
        return;
    }

    char shortName[11];
    if (!makeShortName(filename, shortName))
    {
        printf("Error: File name must use the FAT 8.3 format.\n");
        return;
    }

    if (bs == NULL || bs->BPB_BytesPerSec == 0)
    {
        printf("Error: Invalid filesystem parameters.\n");
        return;
    }

    uint64_t clusterCount = bs->BPB_TotSec32 > bs->BPB_RsvdSecCnt +
        (uint64_t)bs->BPB_NumFATs * bs->BPB_FATSz32
        ? (bs->BPB_TotSec32 - bs->BPB_RsvdSecCnt -
           (uint64_t)bs->BPB_NumFATs * bs->BPB_FATSz32) / bs->BPB_SecPerClus
        : 0;
    uint64_t maxCluster = clusterCount + 1;
    uint32_t cluster = curDirClus < 2 ? bs->BPB_RootClus : curDirClus;
    uint64_t foundSector = 0;
    size_t foundOffset = 0;
    fat32Dir foundEntry;
    bool found = false;

    for (uint64_t visited = 0; visited < clusterCount && cluster >= 2; ++visited) //finding the specified file
    {
        uint64_t firstSector = getSectorNum(cluster, bs);
        for (uint32_t sector = 0; sector < bs->BPB_SecPerClus; ++sector)
        {
            if (readSectorNum(firstSector + sector) != 0)
                break;
            for (size_t offset = 0;
                 offset + sizeof(fat32Dir) <= bs->BPB_BytesPerSec;
                 offset += sizeof(fat32Dir))
            {
                fat32Dir* entry = (fat32Dir*)&buf[offset];
                if ((unsigned char)entry->DIR_Name[0] == 0x00)
                    break;
                if ((unsigned char)entry->DIR_Name[0] == 0xe5)
                    continue;
                if (memcmp(entry->DIR_Name, shortName, sizeof(shortName)) == 0)
                {
                    found = true;
                    foundSector = firstSector + sector;
                    foundOffset = offset;
                    memcpy(&foundEntry, entry, sizeof(foundEntry));
                    break;
                }
            }
            if (found)
                break;
        }
        if (found)
            break;

        uint32_t nextCluster;
        int status = readNextCluster(cluster, bs, &nextCluster);
        if (status != 1 || nextCluster < 2 || nextCluster > maxCluster)
            break;
        cluster = nextCluster;
    }

    if (!found)
    {
        printf("Error: File does not exist.\n");
        return;
    }
    if ((foundEntry.DIR_Attr & ATTR_DIRECTORY) != 0)
    {
        printf("Error: FILENAME is a directory.\n");
        return;
    }

    fatOpenFile* openFile = findOpenFile(filename);
    if (openFile == NULL)
    {
        for (int i = 0; i < MAX_OPEN_FILES; ++i)
        {
            if (!openFiles[i].used)
            {
                openFile = &openFiles[i];
                break;
            }
        }
    }
    if (openFile == NULL)
    {
        printf("Error: Maximum number of open files reached.\n");
        return;
    }

    memset(openFile, 0, sizeof(*openFile));
    strncpy(openFile->name, filename, sizeof(openFile->name) - 1);
    openFile->used = true;
    openFile->writeMode = strchr(mode, 'w') != NULL;
    openFile->entrySector = foundSector;
    openFile->entryOffset = foundOffset;
}

void fatClose(char* filename)
{
    fatOpenFile* openFile = findOpenFile(filename);
    if (openFile == NULL)
    {
        printf("Error: File is not open.\n");
        return;
    }
    memset(openFile, 0, sizeof(*openFile));
}

void fatWrite(char* filename, const char* string)
{
    if (filename == NULL || string == NULL)
    {
        printf("Error: Invalid write arguments.\n");
        return;
    }

    fatOpenFile* openFile = findOpenFile(filename);
    if (openFile == NULL)
    {
        printf("Error: File is not open.\n");
        return;
    }
    if (!openFile->writeMode)
    {
        printf("Error: File is not open for writing.\n");
        return;
    }

    char shortName[11];
    if (!makeShortName(filename, shortName))
    {
        printf("Error: File name must use the FAT 8.3 format.\n");
        return;
    }

    if (readSectorNum(openFile->entrySector) != 0)
    {
        printf("Error: Unable to read file entry.\n");
        return;
    }
    fat32Dir* entry = (fat32Dir*)&buf[openFile->entryOffset];
    if (memcmp(entry->DIR_Name, shortName, sizeof(shortName)) != 0)
    {
        printf("Error: File does not exist.\n");
        return;
    }
    if ((entry->DIR_Attr & ATTR_DIRECTORY) != 0)
    {
        printf("Error: FILENAME is a directory.\n");
        return;
    }
    fat32Dir entryCopy;
    memcpy(&entryCopy, entry, sizeof(entryCopy));

    size_t stringLength = strlen(string);
    if (stringLength == 0)
    {
        printf("\nDone\n");
        return;
    }

    uint64_t endOffset = openFile->offset + stringLength;
    if (endOffset > UINT32_MAX)
    {
        printf("Error: File is too large.\n");
        return;
    }

    uint32_t clusterSize = bs->BPB_BytesPerSec * bs->BPB_SecPerClus;
    if (clusterSize == 0)
    {
        printf("Error: Invalid filesystem parameters.\n");
        return;
    }

    uint32_t requiredClusters =
        (uint32_t)((endOffset / clusterSize) +
                   (endOffset % clusterSize != 0));
    uint32_t cluster = directoryEntryCluster(&entryCopy);
    uint32_t clusterCount = 0;
    uint32_t lastCluster = 0;

    while (cluster >= 2)
    {
        ++clusterCount;
        lastCluster = cluster;
        uint32_t next;
        int status = readNextCluster(cluster, bs, &next);
        if (status != 1)
            break;
        cluster = next;
    }

    if (clusterCount == 0)
    {
        uint32_t first;
        if (findFreeCluster(&first) != 0)
        {
            printf("Error: No free clusters available.\n");
            return;
        }
        cluster = first;
        lastCluster = first;
        clusterCount = 1;
        entryCopy.DIR_FirstHighClus = (uint16_t)(first >> 16);
        entryCopy.DIR_FirstLowClus = (uint16_t)first;
        if (setFatEntry(first, 0x0fffffff) != 0)
        {
            printf("Error: Unable to initialize file cluster.\n");
            return;
        }
        if (readSectorNum(openFile->entrySector) != 0)
        {
            printf("Error: Unable to refresh file entry.\n");
            return;
        }
        memcpy((unsigned char*)buf + openFile->entryOffset,
               &entryCopy, sizeof(entryCopy));
        if (writeSectorNum(openFile->entrySector, buf,
                           bs->BPB_BytesPerSec) != 0)
        {
            printf("Error: Unable to update file cluster.\n");
            return;
        }
    }

    while (clusterCount < requiredClusters)
    {
        uint32_t next;
        if (findFreeCluster(&next) != 0)
        {
            printf("Error: No free clusters available.\n");
            return;
        }
        if (setFatEntry(lastCluster, next) != 0 ||
            setFatEntry(next, 0x0fffffff) != 0)
        {
            printf("Error: Unable to extend file cluster chain.\n");
            return;
        }
        lastCluster = next;
        ++clusterCount;
    }

    uint64_t remaining = stringLength;
    uint64_t position = openFile->offset;
    uint32_t current = directoryEntryCluster(&entryCopy);
    uint32_t clusterIndex = (uint32_t)(position / clusterSize);

    for (uint32_t i = 0; i < clusterIndex && current >= 2; ++i)
    {
        uint32_t next;
        int status = readNextCluster(current, bs, &next);
        if (status != 1)
        {
            printf("Error: Invalid file cluster chain.\n");
            return;
        }
        current = next;
    }

    uint64_t inCluster = position % clusterSize;
    const char* source = string;
    while (remaining > 0)
    {
        unsigned char clusterBuffer[8184];
        if (clusterSize > sizeof(clusterBuffer))
        {
            printf("Error: Cluster size is too large.\n");
            return;
        }
        for (uint32_t sector = 0; sector < bs->BPB_SecPerClus; ++sector)
        {
            if (readSectorNum(getSectorNum(current, bs) + sector) != 0)
            {
                printf("Error: Unable to read file cluster.\n");
                return;
            }
            memcpy(clusterBuffer + (uint64_t)sector * bs->BPB_BytesPerSec,
                   buf, bs->BPB_BytesPerSec);
        }

        size_t bytes = (size_t)(clusterSize - inCluster);
        if (bytes > remaining)
            bytes = (size_t)remaining;

        memcpy(clusterBuffer + inCluster, source, bytes);

        uint64_t firstSector = getSectorNum(current, bs);
        for (uint32_t sector = 0; sector < bs->BPB_SecPerClus; ++sector)
        {
            if (writeSectorNum(firstSector + sector,
                               clusterBuffer + (uint64_t)sector * bs->BPB_BytesPerSec,
                               bs->BPB_BytesPerSec) != 0)
            {
                printf("Error: Unable to write file data.\n");
                return;
            }
        }

        source += bytes;
        remaining -= bytes;
        inCluster = 0;
        if (remaining > 0)
        {
            uint32_t next;
            int status = readNextCluster(current, bs, &next);
            if (status != 1)
            {
                printf("Error: Invalid file cluster chain.\n");
                return;
            }
            current = next;
        }
    }

    if (readSectorNum(openFile->entrySector) != 0)
    {
        printf("Error: Unable to refresh file entry.\n");
        return;
    }
    fat32Dir* updatedEntry = (fat32Dir*)&buf[openFile->entryOffset];
    if (memcmp(updatedEntry->DIR_Name, shortName, sizeof(shortName)) != 0)
    {
        printf("Error: File does not exist.\n");
        return;
    }
    if (endOffset > updatedEntry->DIR_FileSize)
        updatedEntry->DIR_FileSize = (uint32_t)endOffset;

    if (writeSectorNum(openFile->entrySector,
                       (unsigned char*)buf,
                       bs->BPB_BytesPerSec) != 0)
    {
        printf("Error: Unable to update file size.\n");
        return;
    }

    openFile->offset = endOffset;
    printf("\nDone\n");
} //Major revisions by copilot

void mv(uint32_t current_dir_cluster_number, char *source, char *destination)
{
    if (source == NULL || destination == NULL)
    {
        printf("Error: Invalid mv arguments.\n");
        return;
    }

    char sourceName[11];
    char destinationName[11];
    if (!makeShortName(source, sourceName))
    {
        printf("Error: File name must use the FAT 8.3 format.\n");
        return;
    }
    if (!makeShortName(destination, destinationName))
    {
        printf("Error: File name must use the FAT 8.3 format.\n");
        return;
    }

    if (bs == NULL || bs->BPB_BytesPerSec == 0 ||
        bs->BPB_SecPerClus == 0)
    {
        printf("Error: Invalid filesystem parameters.\n");
        return;
    }

    uint64_t firstDataSector = bs->BPB_RsvdSecCnt +
        (uint64_t)bs->BPB_NumFATs * bs->BPB_FATSz32;
    uint64_t totalSectors = bs->BPB_TotSec32 != 0
        ? bs->BPB_TotSec32 : bs->BPB_TotSec16;
    if (totalSectors <= firstDataSector)
    {
        printf("Error: Invalid filesystem size.\n");
        return;
    }
    uint64_t clusterCount =
        (totalSectors - firstDataSector) / bs->BPB_SecPerClus;
    uint32_t maxCluster = (uint32_t)(clusterCount + 1);
    uint32_t sourceDir = current_dir_cluster_number < 2
        ? bs->BPB_RootClus : current_dir_cluster_number;
    if (sourceDir < 2 || sourceDir > maxCluster)
        sourceDir = bs->BPB_RootClus;

    uint64_t sourceSector = 0;
    size_t sourceOffset = 0;
    fat32Dir sourceEntry;
    if (findDirectoryEntry(sourceDir, sourceName, &sourceSector,
                           &sourceOffset, &sourceEntry) != 1)
    {
        printf("Error: FILENAME does not exist.\n");
        return;
    }
    if ((unsigned char)sourceEntry.DIR_Name[0] == 0xe5 ||
        (sourceEntry.DIR_Attr & ATTR_VOLUME_ID) != 0)
    {
        printf("Error: FILENAME does not exist.\n");
        return;
    }

    for (int i = 0; i < MAX_OPEN_FILES; ++i)
    {
        if (openFiles[i].used)
        {
            char openName[11];
            if (makeShortName(openFiles[i].name, openName) &&
                memcmp(openName, sourceName, sizeof(sourceName)) == 0)
            {
                printf("Error: File must be closed.\n");
                return;
            }
        }
    }

    uint64_t destinationSector = 0;
    size_t destinationOffset = 0;
    fat32Dir destinationEntry;
    int destinationStatus = findDirectoryEntry(
        sourceDir, destinationName, &destinationSector,
        &destinationOffset, &destinationEntry);

    if (destinationStatus == 1)
    {
        if ((destinationEntry.DIR_Attr & ATTR_DIRECTORY) == 0)
        {
            printf("Error: DIRNAME is a file entry.\n");
            return;
        }

        uint32_t targetDir = directoryEntryCluster(&destinationEntry);
        if (targetDir < 2)
            targetDir = bs->BPB_RootClus;
        uint32_t sourceCluster = directoryEntryCluster(&sourceEntry);

        if ((sourceEntry.DIR_Attr & ATTR_DIRECTORY) != 0 &&
            (targetDir == sourceCluster || targetDir == 0))
        {
            printf("Error: Cannot move a directory into itself.\n");
            return;
        }

        uint64_t conflictSector;
        size_t conflictOffset;
        fat32Dir conflictEntry;
        if (findDirectoryEntry(targetDir, sourceName, &conflictSector,
                               &conflictOffset, &conflictEntry) == 1)
        {
            printf("Error: An entry with that name already exists.\n");
            return;
        }

        uint64_t slotSector;
        size_t slotOffset;
        if (findDirectorySlot(targetDir, &slotSector, &slotOffset) != 1)
        {
            printf("Error: Unable to add entry to destination directory.\n");
            return;
        }

        if (readSectorNum(slotSector) != 0)
        {
            printf("Error: Unable to read destination directory.\n");
            return;
        }
        memcpy((unsigned char*)buf + slotOffset,
               &sourceEntry, sizeof(sourceEntry));
        if (writeSectorNum(slotSector, buf, bs->BPB_BytesPerSec) != 0)
        {
            printf("Error: Unable to move directory entry.\n");
            return;
        }

        if ((sourceEntry.DIR_Attr & ATTR_DIRECTORY) != 0)
        {
            char dotDotName[11];
            memcpy(dotDotName, "..         ", 11);
            uint64_t parentSector;
            size_t parentOffset;
            fat32Dir parentEntry;
            if (findDirectoryEntry(sourceCluster, dotDotName,
                                   &parentSector, &parentOffset,
                                   &parentEntry) == 1)
            {
                if (readSectorNum(parentSector) != 0)
                {
                    printf("Error: Unable to update directory parent.\n");
                    return;
                }
                fat32Dir* updatedParent =
                    (fat32Dir*)((unsigned char*)buf + parentOffset);
                updatedParent->DIR_FirstHighClus =
                    (uint16_t)(targetDir >> 16);
                updatedParent->DIR_FirstLowClus =
                    (uint16_t)targetDir;
                if (writeSectorNum(parentSector, buf,
                                   bs->BPB_BytesPerSec) != 0)
                {
                    printf("Error: Unable to update directory parent.\n");
                    return;
                }
            }
        }

        if (readSectorNum(sourceSector) != 0)
        {
            printf("Error: Unable to refresh source directory.\n");
            return;
        }
        ((unsigned char*)buf)[sourceOffset] = 0xe5;
        if (writeSectorNum(sourceSector, buf,
                           bs->BPB_BytesPerSec) != 0)
        {
            printf("Error: Unable to remove source directory entry.\n");
            return;
        }
        printf("Done\n");
        return;
    }

    if (readSectorNum(sourceSector) != 0)
    {
        printf("Error: Unable to read source directory entry.\n");
        return;
    }
    fat32Dir* renamedEntry =
        (fat32Dir*)((unsigned char*)buf + sourceOffset);
    memcpy(renamedEntry->DIR_Name, destinationName, sizeof(destinationName));
    if (writeSectorNum(sourceSector, buf, bs->BPB_BytesPerSec) != 0)
    {
        printf("Error: Unable to rename directory entry.\n");
        return;
    }
    printf("Done\n");
}

static int findDirectoryEntry(uint32_t cluster, const char shortName[11],
                              uint64_t* entrySector, size_t* entryOffset,
                              fat32Dir* entry)
{
    if (bs == NULL || entrySector == NULL || entryOffset == NULL ||
        entry == NULL || cluster < 2)
        return -1;

    uint64_t firstDataSector = bs->BPB_RsvdSecCnt +
        (uint64_t)bs->BPB_NumFATs * bs->BPB_FATSz32;
    uint64_t totalSectors = bs->BPB_TotSec32 != 0
        ? bs->BPB_TotSec32 : bs->BPB_TotSec16;
    if (totalSectors <= firstDataSector)
        return -1;
    uint64_t clusterCount =
        (totalSectors - firstDataSector) / bs->BPB_SecPerClus;
    uint32_t maxCluster = (uint32_t)(clusterCount + 1);
    uint32_t current = cluster;

    for (uint64_t visited = 0;
         visited < clusterCount && current >= 2 && current <= maxCluster;
         ++visited)
    {
        uint64_t firstSector = getSectorNum(current, bs);
        for (uint32_t sector = 0; sector < bs->BPB_SecPerClus; ++sector)
        {
            if (readSectorNum(firstSector + sector) != 0)
                return -1;
            for (size_t offset = 0;
                 offset + sizeof(fat32Dir) <= bs->BPB_BytesPerSec;
                 offset += sizeof(fat32Dir))
            {
                fat32Dir* candidate =
                    (fat32Dir*)((unsigned char*)buf + offset);
                unsigned char first =
                    (unsigned char)candidate->DIR_Name[0];
                if (first == 0x00)
                    return 0;
                if (first == 0xe5)
                    continue;
                if (memcmp(candidate->DIR_Name, shortName,
                           sizeof(candidate->DIR_Name)) == 0)
                {
                    *entrySector = firstSector + sector;
                    *entryOffset = offset;
                    memcpy(entry, candidate, sizeof(*entry));
                    return 1;
                }
            }
        }

        uint32_t next;
        int status = readNextCluster(current, bs, &next);
        if (status == 0)
            break;
        if (status != 1 || next < 2 || next > maxCluster)
            return -1;
        current = next;
    }
    return 0;
}

static int findDirectorySlot(uint32_t cluster, uint64_t* entrySector,
                             size_t* entryOffset)
{
    if (bs == NULL || entrySector == NULL || entryOffset == NULL ||
        cluster < 2)
        return -1;

    uint64_t firstDataSector = bs->BPB_RsvdSecCnt +
        (uint64_t)bs->BPB_NumFATs * bs->BPB_FATSz32;
    uint64_t totalSectors = bs->BPB_TotSec32 != 0
        ? bs->BPB_TotSec32 : bs->BPB_TotSec16;
    if (totalSectors <= firstDataSector)
        return -1;
    uint64_t clusterCount =
        (totalSectors - firstDataSector) / bs->BPB_SecPerClus;
    uint32_t maxCluster = (uint32_t)(clusterCount + 1);
    uint32_t current = cluster;
    uint32_t last = 0;

    for (uint64_t visited = 0;
         visited < clusterCount && current >= 2 && current <= maxCluster;
         ++visited)
    {
        last = current;
        uint64_t firstSector = getSectorNum(current, bs);
        for (uint32_t sector = 0; sector < bs->BPB_SecPerClus; ++sector)
        {
            if (readSectorNum(firstSector + sector) != 0)
                return -1;
            for (size_t offset = 0;
                 offset + sizeof(fat32Dir) <= bs->BPB_BytesPerSec;
                 offset += sizeof(fat32Dir))
            {
                unsigned char first =
                    ((unsigned char*)buf)[offset];
                if (first == 0x00 || first == 0xe5)
                {
                    *entrySector = firstSector + sector;
                    *entryOffset = offset;
                    return 1;
                }
            }
        }

        uint32_t next;
        int status = readNextCluster(current, bs, &next);
        if (status == 0)
            break;
        if (status != 1 || next < 2 || next > maxCluster)
            return -1;
        current = next;
    }

    if (last < 2)
        return -1;
    uint32_t newCluster;
    if (findFreeCluster(&newCluster) != 0 ||
        setFatEntry(last, newCluster) != 0 ||
        setFatEntry(newCluster, 0x0fffffff) != 0)
        return -1;

    uint64_t firstSector = getSectorNum(newCluster, bs);
    for (uint32_t sector = 0; sector < bs->BPB_SecPerClus; ++sector)
    {
        memset(buf, 0, bs->BPB_BytesPerSec);
        if (writeSectorNum(firstSector + sector, buf,
                           bs->BPB_BytesPerSec) != 0)
            return -1;
    }
    *entrySector = firstSector;
    *entryOffset = 0;
    return 1;
}

static int readNextCluster(uint32_t clusterNumber, fat32BS* bootSector, uint32_t* nextCluster)
{
    if (bootSector == NULL || nextCluster == NULL ||
        bootSector->BPB_BytesPerSec == 0)
        return -1;
    if (readSectorNum(bootSector->BPB_RsvdSecCnt +
            ((uint64_t)clusterNumber * 4 / bootSector->BPB_BytesPerSec)) != 0)
        return -1;

    size_t offset = (size_t)((uint64_t)clusterNumber * 4 % bootSector->BPB_BytesPerSec);
    if (offset + sizeof(uint32_t) > BUF_SIZE)
        return -1;

    memcpy(nextCluster, &buf[offset], sizeof(*nextCluster));
    *nextCluster &= 0x0fffffff;
    if (*nextCluster >= 0x0ffffff8)
        return 0;
    if (*nextCluster < 2 || *nextCluster >= 0x0ffffff0)
        return -1;
    return 1;
} //added by Copilot

static void formatFatName(const char name[11], char formattedName[13])
{
    size_t pos = 0;
    size_t baseLength = 8;
    size_t extensionLength = 3;

    while (baseLength > 0 && name[baseLength - 1] == ' ')
        --baseLength;
    while (extensionLength > 0 && name[8 + extensionLength - 1] == ' ')
        --extensionLength;

    memcpy(formattedName, name, baseLength);
    pos += baseLength;
    if (extensionLength > 0)
    {
        formattedName[pos++] = '.';
        memcpy(formattedName + pos, name + 8, extensionLength);
        pos += extensionLength;
    }
    formattedName[pos] = '\0';
} //added by copilot

static int writeSectorNum(uint64_t sectorNum, const unsigned char* data, size_t length)
{
    if (filepath == NULL || bs == NULL || bs->BPB_BytesPerSec == 0)
        return -1;

    FILE* image = fopen(filepath, "r+b");
    if (image == NULL)
        return -1;
    if (fseek(image, (long)((sectorNum * bs->BPB_BytesPerSec)), SEEK_SET) != 0)
    {
        fclose(image);
        return -1;
    }

    int result = fwrite(data, 1, length, image) == length ? 0 : -1;
    fclose(image);
    return result;
} //added by copilot

static fatOpenFile* findOpenFile(const char* filename)
{
    for (int i = 0; i < MAX_OPEN_FILES; ++i)
    {
        if (openFiles[i].used && strcmp(openFiles[i].name, filename) == 0)
            return &openFiles[i];
    }
    return NULL;
} //added by copilot

static int setFatEntry(uint32_t cluster, uint32_t value)
{
    if (bs == NULL || bs->BPB_BytesPerSec == 0 || bs->BPB_FATSz32 == 0)
        return -1;

    uint64_t firstFatSector = bs->BPB_RsvdSecCnt;
    uint64_t fatSector = firstFatSector + ((uint64_t)cluster * 4 / bs->BPB_BytesPerSec);
    size_t fatOffset = (size_t)((uint64_t)cluster * 4 % bs->BPB_BytesPerSec);
    if (fatOffset + sizeof(uint32_t) > bs->BPB_BytesPerSec)
        return -1;

    for (uint32_t fat = 0; fat < bs->BPB_NumFATs; ++fat)
    {
        uint64_t sector = fatSector + (uint64_t)fat * bs->BPB_FATSz32;
        if (readSectorNum(sector) != 0)
            return -1;
        memcpy(&buf[fatOffset], &value, sizeof(value));
        if (writeSectorNum(sector, buf, bs->BPB_BytesPerSec) != 0)
            return -1;
    }
    return 0;
} //added by copilot

static int findFreeCluster(uint32_t* freeCluster)
{
    if (bs == NULL || bs->BPB_BytesPerSec == 0 || freeCluster == NULL)
        return -1;

    uint64_t firstDataSector = bs->BPB_RsvdSecCnt +
        (uint64_t)bs->BPB_NumFATs * bs->BPB_FATSz32;
    if (bs->BPB_TotSec32 <= firstDataSector)
        return -1;
    uint64_t clusterCount =
        (bs->BPB_TotSec32 - firstDataSector) / bs->BPB_SecPerClus;
    for (uint32_t cluster = 2; cluster < clusterCount + 2; ++cluster)
    {
        uint64_t fatSector = bs->BPB_RsvdSecCnt +
            ((uint64_t)cluster * 4 / bs->BPB_BytesPerSec);
        size_t fatOffset =
            (size_t)((uint64_t)cluster * 4 % bs->BPB_BytesPerSec);
        if (readSectorNum(fatSector) != 0)
            return -1;
        uint32_t fatEntry;
        memcpy(&fatEntry, &buf[fatOffset], sizeof(fatEntry));
        if ((fatEntry & 0x0fffffff) == 0)
        {
            *freeCluster = cluster;
            return 0;
        }
    }
    return -1;
} //added by copilot

