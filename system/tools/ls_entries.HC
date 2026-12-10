/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// ls's entries, included by ls.HC: gathering a directory's listing into an array and sorting it.
// Names point into the listing buffer or the caller's argv, so neither is freed before the entries.
class LsEntry {
    U8 *name;
    Bool is_dir;
    U32 size;
    U32 stamp;
};

// Counts the entries of a listing: one per line.
static I32 LsCount(const U8 *list)
{
    I32 n = 0;

    for (; *list != 0; list++) {
        if (*list == '\n') {
            n++;
        }
    }
    return n;
}

// Takes the size and stamp of the entry named name in directory path. Reports a failure.
static I32 LsStat(const U8 *path, const U8 *name, class LsEntry *entry)
{
    U8 full[TOOL_PATH_MAX];
    KFileStat stat;
    I32 result;

    if (!ToolJoin(path, name, full, sizeof(full))) {
        ToolFail("list", name, KERR_INVALID);
        return KERR_INVALID;
    }
    result = FileStat(full, &stat);
    if (result < 0) {
        ToolFail("list", full, result);
        return result;
    }
    entry->size = stat.size;
    entry->stamp = stat.stamp;
    return 0;
}

// Makes an array of the entries of the listing at list, which ToolList made for path, in a new
// buffer that the caller frees. Stats each entry only when need_stat is set; an entry whose stat
// fails is reported, left out and counted in *failed. Returns the entry count, or a negative code.
static I32 LsGather(const U8 *path, U8 *list, class LsEntry **out, Bool need_stat, Bool *failed)
{
    I32 n = LsCount(list);
    I32 kept = 0;
    class LsEntry *e = malloc((n + 1) * sizeof(class LsEntry));
    U8 *cursor = list;
    I32 i;

    if (e == NULL) {
        return KERR_NO_SPACE;
    }
    for (i = 0; i < n; i++) {
        e[kept].name = ToolEntry(&cursor, &e[kept].is_dir);
        e[kept].size = 0;
        e[kept].stamp = 0;
        if (need_stat && LsStat(path, e[kept].name, &e[kept]) < 0) {
            *failed = true;
        } else {
            kept++;
        }
    }
    *out = e;
    return kept;
}

static U8 LsFold(U8 c)
{
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

// Compares two names without regard to ASCII case, then byte for byte.
static I32 LsNameCompare(const U8 *a, const U8 *b)
{
    I32 i;

    for (i = 0; a[i] != 0 && LsFold(a[i]) == LsFold(b[i]); i++) {
    }
    if (LsFold(a[i]) != LsFold(b[i])) {
        return LsFold(a[i]) < LsFold(b[i]) ? -1 : 1;
    }
    return strcmp(a, b);
}

// True when entry a comes before entry b: directories first, then, with by_stamp, the newer
// stamp, and last the name.
static Bool LsBefore(class LsEntry *a, class LsEntry *b, Bool by_stamp)
{
    if (a->is_dir != b->is_dir) {
        return a->is_dir;
    }
    if (by_stamp && a->stamp != b->stamp) {
        return a->stamp > b->stamp;
    }
    return LsNameCompare(a->name, b->name) < 0;
}

// An insertion sort, the fallback when there is no memory for a merge sort's second array.
static U0 LsInsertionSort(class LsEntry *e, I32 n, Bool by_stamp)
{
    I32 i;

    for (i = 1; i < n; i++) {
        class LsEntry held = e[i];
        I32 j = i;

        while (j > 0 && LsBefore(&held, &e[j - 1], by_stamp)) {
            e[j] = e[j - 1];
            j--;
        }
        e[j] = held;
    }
}

// Merges the sorted runs src[lo, mid) and src[mid, hi) into dst[lo, hi). The left run wins ties.
static U0 LsMerge(class LsEntry *src, class LsEntry *dst, I32 lo, I32 mid, I32 hi, Bool by_stamp)
{
    I32 left = lo;
    I32 right = mid;
    I32 out;

    for (out = lo; out < hi; out++) {
        if (left < mid && (right >= hi || !LsBefore(&src[right], &src[left], by_stamp))) {
            dst[out] = src[left++];
        } else {
            dst[out] = src[right++];
        }
    }
}

// A bottom-up merge sort between e and a second array of the same size: the listings that
// ToolList allows hold tens of thousands of entries, too many for a quadratic sort. Without memory
// for the second array it falls back to the insertion sort.
static U0 LsSort(class LsEntry *e, I32 n, Bool by_stamp)
{
    class LsEntry *src = e;
    class LsEntry *dst = malloc((n + 1) * sizeof(class LsEntry));
    class LsEntry *swap;
    I32 run;
    I32 lo;
    I32 i;

    if (dst == NULL) {
        LsInsertionSort(e, n, by_stamp);
        return;
    }
    for (run = 1; run < n; run *= 2) {
        for (lo = 0; lo < n; lo += 2 * run) {
            I32 mid = lo + run < n ? lo + run : n;
            I32 hi = lo + 2 * run < n ? lo + 2 * run : n;

            LsMerge(src, dst, lo, mid, hi, by_stamp);
        }
        swap = src;
        src = dst;
        dst = swap;
    }
    if (src != e) {
        for (i = 0; i < n; i++) {
            e[i] = src[i];
        }
    }
    free(src == e ? dst : src);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
