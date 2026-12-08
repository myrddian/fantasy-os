/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "arena_address.h"
#include "cons32.h"

#include <kernel.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PAGE_BYTES 4096u
#define MAX_PAGES 4096u

/* A run's first page stores its length. The other pages are marked occupied. */
static uint32_t page_layout[MAX_PAGES];

uint32_t PagesTake(uint32_t pages)
{
    uint32_t length = 0, count = lisp_host_ram_size / PAGE_BYTES;
    for (uint32_t page = 1; pages != 0 && page < count; page++) {
        length = page_layout[page] == 0 ? length + 1u : 0;
        if (length == pages) {
            uint32_t first = page + 1u - pages;
            page_layout[first] = pages;
            for (uint32_t occupied = first + 1u; occupied <= page; occupied++) {
                page_layout[occupied] = UINT32_MAX;
            }
            memset(lisp_host_arena + first * PAGE_BYTES, 0, (size_t)pages * PAGE_BYTES);
            return first * PAGE_BYTES;
        }
    }
    return 0;
}

void PagesGive(uint32_t base)
{
    uint32_t page = base / PAGE_BYTES;
    if (page == 0 || page >= lisp_host_ram_size / PAGE_BYTES || base % PAGE_BYTES != 0 ||
        page_layout[page] == 0 || page_layout[page] == UINT32_MAX) {
        abort();
    }
    uint32_t length = page_layout[page];
    for (uint32_t i = 0; i < length; i++) {
        page_layout[page + i] = 0;
    }
}

static FILE *open_source(const char *path)
{
    static const char prefix[] = "/LISP/";
    if (strncmp(path, prefix, sizeof(prefix) - 1) != 0) {
        return fopen(path, "rb");
    }
    const char *name = path + sizeof(prefix) - 1;
    if (strchr(name, '/') != NULL) {
        return NULL;
    }
    char filename[128];
    int length = snprintf(filename, sizeof filename, "system/lisp/compiler/%s", name);
    return length > 0 && (size_t)length < sizeof filename ? fopen(filename, "rb") : NULL;
}

int32_t FileStat(const char *path, KFileStat *out)
{
    FILE *file = open_source(path);
    if (file == NULL) {
        return KERR_NOT_FOUND;
    }
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    fclose(file);
    if (size < 0 || size > INT32_MAX) {
        return KERR_NOT_FOUND;
    }
    *out = (KFileStat){.size = (uint32_t)size};
    return 0;
}

int32_t FileRead(const char *path, uint8_t *buffer, uint32_t size)
{
    FILE *file = open_source(path);
    if (file == NULL) {
        return KERR_NOT_FOUND;
    }
    size_t count = fread(buffer, 1, size, file);
    bool ok = !ferror(file);
    fclose(file);
    return ok ? (int32_t)count : KERR_NOT_FOUND;
}

void cons32_putc(int32_t ch)
{
    fputc(ch, stderr);
}

void cons32_puts(const char *text)
{
    fputs(text, stderr);
}

void Print(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}

uint32_t TimeMs(void)
{
    return 0;
}

bool KeyAvail(void)
{
    return false;
}

int32_t GetChar(void)
{
    abort();
}

void TaskSleep(uint32_t ms)
{
    (void)ms;
    abort();
}

void TaskExit(int32_t code)
{
    exit(code);
}

int32_t TaskId(void)
{
    abort();
}

uint32_t PagesTakeCode(uint32_t pages)
{
    (void)pages;
    abort();
}

int32_t PairArenaConfigure(uint32_t base)
{
    (void)base;
    abort();
}

int32_t FileWrite(const char *path, uint8_t *buf, uint32_t size)
{
    (void)path;
    (void)buf;
    (void)size;
    abort();
}

int32_t TrapGuard(const KTrapGuard *guard)
{
    (void)guard;
    abort();
}

int32_t TrapTake(KTrapResult *result)
{
    (void)result;
    abort();
}

/* Interactive console operations are guest-only. */
bool EventAvail(void)
{
    return false;
}

int32_t GetEvent(void)
{
    abort();
}

void ConClear(void)
{
    abort();
}

void ConSize(int32_t *width, int32_t *height)
{
    (void)width;
    (void)height;
    abort();
}

void ConGoto(int32_t x, int32_t y)
{
    (void)x;
    (void)y;
    abort();
}

void ConPutAt(int32_t x, int32_t y, uint8_t cell, uint8_t attr)
{
    (void)x;
    (void)y;
    (void)cell;
    (void)attr;
    abort();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
