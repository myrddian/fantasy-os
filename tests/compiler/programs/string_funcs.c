/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// expect: 0x0
// Each failed check returns its own number, so 0 means every one passed.
#include <string.h>

static int checks(void)
{
    char buf[32];
    char word[8] = "abcdefg";
    char *p;

    if (strlen("") != 0 || strlen("hello") != 5) {
        return 1;
    }
    if (strcmp("abc", "abc") != 0 || strcmp("abc", "abd") >= 0 || strcmp("abd", "abc") <= 0) {
        return 2;
    }
    if (strcmp("ab", "abc") >= 0 || strcmp("abc", "ab") <= 0 || strcmp("", "a") >= 0) {
        return 3;
    }
    if (strcmp("\xff", "a") <= 0) { /* bytes compare as unsigned */
        return 4;
    }
    if (strncmp("abcX", "abcY", 3) != 0 || strncmp("abcX", "abcY", 4) >= 0 ||
        strncmp("a", "b", 0) != 0 || strncmp("ab", "ab", 99) != 0) {
        return 5;
    }
    p = word;
    if (strchr(word, 'd') != p + 3 || strchr(word, 'z') != 0 || strchr(word, 0) != p + 7) {
        return 7;
    }
    memset(buf, 'x', sizeof buf);
    buf[31] = 0;
    if (strlen(buf) != 31 || memset(buf + 1, 0, 3) != buf + 1 || buf[1] != 0 || buf[3] != 0 ||
        buf[4] != 'x' || buf[0] != 'x') {
        return 8;
    }
    memcpy(buf, "0123456789abcdef", 17);
    if (memcmp(buf, "0123456789abcdef", 17) != 0 || memcmp("a", "b", 1) >= 0 ||
        memcmp("b", "a", 1) <= 0 || memcmp("a", "b", 0) != 0) {
        return 9;
    }
    memmove(buf + 2, buf, 10); /* overlap, destination above: copies backwards */
    if (memcmp(buf, "010123456789", 12) != 0 || buf[12] != 'c') {
        return 10;
    }
    memmove(buf, buf + 3, 8); /* overlap, destination below: copies forwards */
    if (memcmp(buf, "12345678", 8) != 0 || buf[8] != '6') {
        return 11;
    }
    memcpy(buf + 1, "abc", 3); /* unaligned destination */
    if (memcmp(buf, "1abc5678", 8) != 0) {
        return 12;
    }
    return 0;
}

/* Each check returns its own number from 20 up. */
static int more_checks(void)
{
    char buf[16];
    char word[8] = "abcabc";

    if (strrchr(word, 'b') != word + 4 || strrchr(word, 'z') != 0 || strrchr(word, 0) != word + 6) {
        return 20;
    }
    if (memchr(word, 'c', 6) != word + 2 || memchr(word, 'c', 2) != 0 || memchr(word, 0, 7) != word + 6) {
        return 21;
    }
    if (strcpy(buf, "hey") != buf || strcmp(buf, "hey") != 0 || strcat(buf, "!!") != buf ||
        strcmp(buf, "hey!!") != 0 || strlen(buf) != 5) {
        return 22;
    }
    memset(buf, 'z', sizeof buf);
    strncpy(buf, "ab", 5); /* pads to 5 with NULs and stops there */
    if (buf[0] != 'a' || buf[1] != 'b' || buf[2] != 0 || buf[4] != 0 || buf[5] != 'z') {
        return 23;
    }
    strncpy(buf, "wxyz1234", 4); /* no terminator when src is not shorter */
    if (buf[3] != 'z' || buf[4] != 0 || strncmp(buf, "wxyz", 4) != 0) {
        return 24;
    }
    return 0;
}

int main(void)
{
    int r = checks();

    return r != 0 ? r : more_checks();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
