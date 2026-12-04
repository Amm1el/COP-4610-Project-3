# Project 3 - FAT32 utility. Builds the "filesys" executable into bin/.
CC = gcc
CFLAGS = -std=gnu99 -Wall -Wextra -pedantic -g -Iinclude
SRC = $(wildcard src/*.c)
OBJ = $(patsubst src/%.c,obj/%.o,$(SRC))
TARGET = bin/filesys

all: $(TARGET)

$(TARGET): $(OBJ) | bin
	$(CC) $(CFLAGS) -o $@ $(OBJ)

obj/%.o: src/%.c include/fat32.h | obj
	$(CC) $(CFLAGS) -c -o $@ $<

bin obj:
	mkdir -p $@

clean:
	rm -rf bin obj

.PHONY: all clean
