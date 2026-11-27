// The tools' shared helpers (ADR 0015): error and usage lines in the shell's wording, options,
// paths, directory listings and whole files. Each tool is one program and one translation unit
// that includes this file, so every helper is static and no tool exports a name.
#ifndef TOOL_HC
#define TOOL_HC

#include <cons32.h>
#include <kernel.h>
#include <stdlib.h>
#include <string.h>

#define TOOL_PATH_MAX 256 // a canonical path's 255 bytes and its NUL (spec/abi/kernel-v1.md)
#define TOOL_LIST_FIRST 1024
#define TOOL_LIST_MOST 1048576

// What a kernel error code means, worded as the shell's ErrorText words it.
static U8 *ToolErrorText(I32 code)
{
    switch (code) {
    case KERR_NOT_FOUND:
        return "not found";
    case KERR_EXISTS:
        return "already exists";
    case KERR_NO_SPACE:
        return "no space left";
    case KERR_INVALID:
        return "not valid here";
    case KERR_IO:
        return "disk error";
    case KERR_BUSY:
        return "busy";
    case KERR_TOO_MANY:
        return "too many tasks";
    case KERR_CORRUPT:
        return "corrupt data";
    case KERR_NOT_PROGRAM:
        return "not a program";
    case KERR_UNRESOLVED:
        return "it needs a symbol nobody exports";
    }
    return "unexpected error";
}

// error: cannot <verb> '<path>': <text>
static U0 ToolFailText(U8 *verb, const U8 *path, U8 *text)
{
    "error: cannot %s '%s': %s\n", verb, path, text;
}

// error: cannot <verb> '<path>': <what the code means>
static U0 ToolFail(U8 *verb, const U8 *path, I32 code)
{
    ToolFailText(verb, path, ToolErrorText(code));
}

// error: cannot <verb> '<path>': same file as '<other>'
static U0 ToolFailSame(U8 *verb, const U8 *path, const U8 *other)
{
    "error: cannot %s '%s': same file as '%s'\n", verb, path, other;
}

// usage: <name and arguments>. Returns 1, the exit code of a usage error.
static I32 ToolUsage(U8 *text)
{
    "usage: %s\n", text;
    return 1;
}

// Reads the options before the operands: each word that starts with - and is not - alone holds
// option letters, and -- ends them. Sets bit i of flags for letters[i]. Returns the index of the
// first operand, or -1 for a letter that letters does not hold.
static I32 ToolOptions(I32 argc, U8 **argv, U8 *letters, U32 *flags)
{
    I32 i;

    *flags = 0;
    for (i = 1; i < argc; i++) {
        U8 *c = argv[i];

        if (c[0] != '-' || c[1] == 0) {
            return i;
        }
        if (strcmp(c, "--") == 0) {
            return i + 1;
        }
        for (c++; *c != 0; c++) {
            U8 *at = strchr(letters, *c);

            if (at == NULL) {
                return -1;
            }
            *flags |= 1u << (at - letters);
        }
    }
    return argc;
}

// Lists a directory into a new buffer, which the caller frees. A listing that does not fit (-3)
// is tried again in a buffer twice the size. Returns the entry count or a negative code.
static I32 ToolList(const U8 *path, U8 **out)
{
    U32 size;

    for (size = TOOL_LIST_FIRST; size <= TOOL_LIST_MOST; size *= 2) {
        U8 *buf = malloc(size);
        I32 result;

        if (buf == NULL) {
            return KERR_NO_SPACE;
        }
        result = DirList(path, buf, size);
        if (result >= 0) {
            *out = buf;
            return result;
        }
        free(buf);
        if (result != KERR_NO_SPACE) {
            return result;
        }
    }
    return KERR_NO_SPACE;
}

// Takes the next entry of a listing that ToolList made, from *cursor on, in place: ends its name
// and drops the / after a directory's. Returns the name, or NULL after the last entry.
static U8 *ToolEntry(U8 **cursor, Bool *is_dir)
{
    U8 *name = *cursor;
    U8 *end = strchr(name, '\n');

    if (end == NULL) {
        return NULL;
    }
    *end = 0;
    *cursor = end + 1;
    *is_dir = end > name && end[-1] == '/';
    if (*is_dir) {
        end[-1] = 0;
    }
    return name;
}

// Reads a whole file into a new buffer with a NUL after its bytes, which the caller frees. A file
// that grows between FileSize and FileRead is read again, at most four times in all. Returns 0
// or a negative code.
static I32 ToolReadAll(const U8 *path, U8 **out, U32 *size)
{
    I32 want = FileSize(path);
    I32 tries;

    for (tries = 0; tries < 4 && want >= 0; tries++) {
        U8 *buf = malloc(want + 1);
        I32 got;

        if (buf == NULL) {
            return KERR_NO_SPACE;
        }
        got = FileRead(path, buf, want);
        if (got >= 0 && got <= want) {
            buf[got] = 0;
            *out = buf;
            *size = got;
            return 0;
        }
        free(buf);
        want = got;
    }
    return want < 0 ? want : KERR_BUSY;
}

static Bool ToolIsDir(const U8 *path)
{
    KFileStat stat;

    return FileStat(path, &stat) == 0 && stat.is_dir;
}

// Joins dir and name with one / between them into out. Returns false when it does not fit cap.
static Bool ToolJoin(const U8 *dir, const U8 *name, U8 *out, U32 cap)
{
    U32 dir_length = strlen(dir);
    U32 length = strlen(name);
    U32 slash = dir_length > 0 && dir[dir_length - 1] != '/';

    if (dir_length + slash + length >= cap) {
        return false;
    }
    memcpy(out, dir, dir_length);
    if (slash) {
        out[dir_length++] = '/';
    }
    memcpy(out + dir_length, name, length + 1);
    return true;
}

// The last name of a path.
static const U8 *ToolBase(const U8 *path)
{
    const U8 *slash = strrchr(path, '/');

    return slash == NULL ? path : slash + 1;
}

// Where cp and mv put src for dst: dst/basename(src) when dst is an existing directory, else dst.
static Bool ToolTarget(const U8 *src, const U8 *dst, U8 *out, U32 cap)
{
    if (ToolIsDir(dst)) {
        return ToolJoin(dst, ToolBase(src), out, cap);
    }
    return ToolJoin("", dst, out, cap);
}

// Appends one name of a path to the canonical path in out, resolving . and .. as the kernel does,
// lexically, with .. at the root staying at the root.
static Bool ToolCanonName(U8 *out, const U8 *name, U32 length)
{
    U32 used = strlen(out);

    if (length == 0 || (length == 1 && name[0] == '.')) {
        return true;
    }
    if (length == 2 && name[0] == '.' && name[1] == '.') {
        U8 *slash = strrchr(out, '/');

        if (slash == out) {
            out[1] = 0;
        } else {
            *slash = 0;
        }
        return true;
    }
    if (used + 1 + length >= TOOL_PATH_MAX) {
        return false;
    }
    if (used > 1) {
        out[used++] = '/';
    }
    memcpy(out + used, name, length);
    out[used + length] = 0;
    return true;
}

// The absolute path that path names from the current directory, with . and .. resolved, into out
// of TOOL_PATH_MAX bytes. Returns false when it does not fit.
static Bool ToolCanon(const U8 *path, U8 *out)
{
    const U8 *names[2];
    I32 part;

    names[0] = path[0] == '/' ? "/" : DirCurrent();
    names[1] = path;
    strcpy(out, "/");
    for (part = 0; part < 2; part++) {
        const U8 *at = names[part];

        while (*at != 0) {
            const U8 *end = strchr(at, '/');
            U32 length = end == NULL ? strlen(at) : end - at;

            if (!ToolCanonName(out, at, length)) {
                return false;
            }
            at += end == NULL ? length : length + 1;
        }
    }
    return true;
}

// Whether a and b are equal, ignoring the case of a-z as the disk does.
static Bool ToolSameText(const U8 *a, const U8 *b)
{
    for (;; a++, b++) {
        U8 x = *a >= 'a' && *a <= 'z' ? *a - 'a' + 'A' : *a;
        U8 y = *b >= 'a' && *b <= 'z' ? *b - 'a' + 'A' : *b;

        if (x != y) {
            return false;
        }
        if (x == 0) {
            return true;
        }
    }
}

// Whether a and b name the same entry: their canonical paths are equal but for case. exact says
// whether they are equal in case too.
static Bool ToolSamePath(const U8 *a, const U8 *b, Bool *exact)
{
    U8 first[TOOL_PATH_MAX];
    U8 second[TOOL_PATH_MAX];

    if (!ToolCanon(a, first) || !ToolCanon(b, second)) {
        return false;
    }
    *exact = strcmp(first, second) == 0;
    return ToolSameText(first, second);
}

#endif
