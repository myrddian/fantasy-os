// vi's buffer: the file's lines in memory, the cursor and the changed flag, and loading and
// saving. A line is its bytes without the 0A that ends it, so a 0D before the 0A stays in the
// line. The buffer always holds at least one line. Lines point into the file as it was read until
// they change, and a changed line owns a copy of its own.
#ifndef VI_BUFFER_HC
#define VI_BUFFER_HC

#include "../tool.HC"

#define BUF_CHUNK 4096 // a save writes the file this many bytes at a time

class ViLine {
    U8 *text; // NULL for an empty line that owns nothing
    U32 length;
};

class ViBuffer {
    class ViLine *lines;
    U32 count;
    U32 cap;
    U8 *loaded; // the file as read, which unchanged lines point into, or NULL
    U32 loaded_size;
    U8 name[TOOL_PATH_MAX]; // the file the buffer saves to, empty for none
    Bool final_newline; // whether a save ends the last line with 0A
    Bool was_empty; // the file was empty or missing, so a save that gains text adds the final 0A
    Bool changed; // set by every change, cleared by a save
    U32 edits; // counts the changes, so the screen knows when to draw the text again
    U32 line; // the cursor, counted from 0
    U32 col;
};

static class ViBuffer Buf;
static U8 BufChunk[BUF_CHUNK];

// Whether line at owns its text, rather than pointing into the file as read.
static Bool BufOwns(U32 at)
{
    U8 *text = Buf.lines[at].text;

    return text != NULL && !(text >= Buf.loaded && text < Buf.loaded + Buf.loaded_size);
}

// Makes room for one more line. Returns false for no memory.
static Bool BufGrow()
{
    class ViLine *lines;
    U32 cap;

    if (Buf.count < Buf.cap) {
        return true;
    }
    cap = Buf.cap * 2;
    lines = realloc(Buf.lines, cap * sizeof(class ViLine));
    if (lines == NULL) {
        return false;
    }
    Buf.lines = lines;
    Buf.cap = cap;
    return true;
}

// A copy of length bytes at text in a new allocation, or NULL for none: an empty line owns nothing.
// Sets *ok false for no memory.
static U8 *BufCopy(const U8 *text, U32 length, Bool *ok)
{
    U8 *copy;

    *ok = true;
    if (length == 0) {
        return NULL;
    }
    copy = malloc(length);
    if (copy == NULL) {
        *ok = false;
        return NULL;
    }
    memcpy(copy, text, length);
    return copy;
}

static U32 BufCount()
{
    return Buf.count;
}

// Line at's bytes, and their count in *length. The bytes have no NUL after them.
static U8 *BufLine(U32 at, U32 *length)
{
    if (at >= Buf.count || Buf.lines[at].text == NULL) {
        *length = 0;
        return "";
    }
    *length = Buf.lines[at].length;
    return Buf.lines[at].text;
}

// Puts a new line of length bytes at text before line at, or after the last line when at is the
// count. Returns false, changing nothing, for no memory or an at past the count.
static Bool BufInsertLine(U32 at, const U8 *text, U32 length)
{
    Bool ok;
    U8 *copy;

    if (at > Buf.count || !BufGrow()) {
        return false;
    }
    copy = BufCopy(text, length, &ok);
    if (!ok) {
        return false;
    }
    memmove(Buf.lines + at + 1, Buf.lines + at, (Buf.count - at) * sizeof(class ViLine));
    Buf.lines[at].text = copy;
    Buf.lines[at].length = length;
    Buf.count++;
    Buf.changed = true;
    Buf.edits++;
    return true;
}

// Replaces line at with length bytes at text, which may be the line's own. Returns false,
// changing nothing, for no memory or no line at.
static Bool BufSetLine(U32 at, const U8 *text, U32 length)
{
    Bool ok;
    U8 *copy;

    if (at >= Buf.count) {
        return false;
    }
    copy = BufCopy(text, length, &ok);
    if (!ok) {
        return false;
    }
    if (BufOwns(at)) {
        free(Buf.lines[at].text);
    }
    Buf.lines[at].text = copy;
    Buf.lines[at].length = length;
    Buf.changed = true;
    Buf.edits++;
    return true;
}

// Removes line at. The only line is emptied instead, as the buffer keeps one. The cursor is the
// caller's to move.
static U0 BufDeleteLine(U32 at)
{
    if (at >= Buf.count) {
        return;
    }
    if (Buf.count == 1) {
        BufSetLine(0, "", 0);
        return;
    }
    if (BufOwns(at)) {
        free(Buf.lines[at].text);
    }
    memmove(Buf.lines + at, Buf.lines + at + 1, (Buf.count - at - 1) * sizeof(class ViLine));
    Buf.count--;
    Buf.changed = true;
    Buf.edits++;
}

// Splits the size bytes of Buf.loaded into lines at each 0A. The file's last 0A starts no line
// after it, and an empty file is one empty line. Returns false for no memory.
static Bool BufIndex(U32 size)
{
    U8 *text = Buf.loaded;
    U32 limit = size > 0 && text[size - 1] == '\n' ? size - 1 : size;
    U32 start = 0;
    U32 n = 0;
    U32 i;

    Buf.count = 1;
    for (i = 0; i < limit; i++) {
        Buf.count += text[i] == '\n';
    }
    Buf.cap = Buf.count + 8;
    Buf.lines = malloc(Buf.cap * sizeof(class ViLine));
    if (Buf.lines == NULL) {
        return false;
    }
    for (i = 0; i <= limit; i++) {
        if (i == limit || text[i] == '\n') {
            Buf.lines[n].text = i > start ? text + start : NULL;
            Buf.lines[n].length = i - start;
            n++;
            start = i + 1;
        }
    }
    return true;
}

// Opens path into the buffer, or an empty unnamed buffer for NULL. A missing file is an empty
// buffer with its name. Returns 0 or a negative code.
static I32 BufLoad(const U8 *path)
{
    I32 result = KERR_NOT_FOUND;
    U32 size = 0;

    memset(&Buf, 0, sizeof(Buf));
    if (path != NULL) {
        if (strlen(path) >= TOOL_PATH_MAX) {
            return KERR_INVALID;
        }
        strcpy(Buf.name, path);
        result = ToolReadAll(path, &Buf.loaded, &size);
    }
    if (result == KERR_NOT_FOUND) {
        Buf.loaded = NULL;
        size = 0;
    } else if (result < 0) {
        return result;
    }
    Buf.loaded_size = size;
    Buf.final_newline = size > 0 && Buf.loaded[size - 1] == '\n';
    Buf.was_empty = size == 0;
    return BufIndex(size) ? 0 : KERR_NO_SPACE;
}

// Adds length bytes to the file at path through BufChunk, which holds *used bytes, writing the
// chunk each time it fills: the first write replaces the file, later ones append. Returns 0 or a
// negative code.
static I32 BufPut(const U8 *path, const U8 *bytes, U32 length, U32 *used, Bool *started)
{
    while (length > 0) {
        U32 n = BUF_CHUNK - *used < length ? BUF_CHUNK - *used : length;
        I32 result;

        memcpy(BufChunk + *used, bytes, n);
        *used += n;
        bytes += n;
        length -= n;
        if (*used < BUF_CHUNK) {
            break;
        }
        result = *started ? FileAppend(path, BufChunk, *used) : FileWrite(path, BufChunk, *used);
        if (result < 0) {
            return result;
        }
        *started = true;
        *used = 0;
    }
    return 0;
}

// Writes the lines to path, joined by 0A and with a final 0A when the file had one, or when it was
// empty and gains text. A buffer of one empty line that ends in none writes no bytes. Sets *written
// to the lines written. On success the buffer is unchanged and its file is path's. Returns 0 or a
// negative code, which leaves the buffer as it was.
static I32 BufSave(const U8 *path, U32 *written)
{
    Bool empty = Buf.count == 1 && Buf.lines[0].length == 0;
    Bool newline = Buf.final_newline || (Buf.was_empty && !empty);
    Bool started = false;
    U32 used = 0;
    I32 result = 0;
    U32 i;

    if (strlen(path) >= TOOL_PATH_MAX) {
        return KERR_INVALID;
    }
    for (i = 0; i < Buf.count && result == 0; i++) {
        U32 length;
        U8 *text = BufLine(i, &length);

        result = BufPut(path, text, length, &used, &started);
        if (result == 0 && (i + 1 < Buf.count || newline)) {
            result = BufPut(path, "\n", 1, &used, &started);
        }
    }
    if (result == 0) {
        result = started ? FileAppend(path, BufChunk, used) : FileWrite(path, BufChunk, used);
    }
    if (result < 0) {
        return result;
    }
    *written = empty && !newline ? 0 : Buf.count;
    if (path != Buf.name) {
        strcpy(Buf.name, path);
    }
    Buf.final_newline = newline;
    Buf.was_empty = empty && !newline;
    Buf.changed = false;
    return 0;
}

#endif
