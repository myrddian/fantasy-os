#include "fs.h"

#include <string.h>

/* Names and paths (spec/disk/fat-v1.md#names-and-paths). A name is 1 to 8 characters and an
 * optional dot and 1 to 3 more, folded to uppercase. A path that starts with / is absolute, and
 * any other is relative to a current directory. Its components are separated by single slashes,
 * and . and .. are resolved lexically before any lookup: .. drops the name before it, and at the
 * root it stays at the root. */

#define BASE_BYTES 8u
#define EXTENSION_BYTES 3u

static const char punctuation[] = "!#$%&'()-@^_{}~";
static const uint8_t dot_name[NAME_BYTES] = ".          ";
static const uint8_t dot_dot_name[NAME_BYTES] = "..         ";

/* Folds c to uppercase and checks it may appear in a name. A NUL is never allowed. */
static bool name_char(char c, uint8_t *out)
{
    if (c >= 'a' && c <= 'z') {
        c = (char)(c - 'a' + 'A');
    }
    *out = (uint8_t)c;
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           (c != 0 && strchr(punctuation, c) != NULL);
}

/* Parses the length bytes at text as a name into its 11 bytes. */
static int32_t parse_name(const char *text, uint32_t length, uint8_t *name)
{
    const char *dot = memchr(text, '.', length);
    uint32_t base = dot == NULL ? length : (uint32_t)(dot - text);
    uint32_t extension = dot == NULL ? 0 : length - base - 1;
    uint32_t i;

    if (base < 1 || base > BASE_BYTES || extension > EXTENSION_BYTES ||
        (dot != NULL && extension < 1)) {
        return KERR_INVALID;
    }
    memset(name, ' ', NAME_BYTES);
    for (i = 0; i < base; i++) {
        if (!name_char(text[i], &name[i])) {
            return KERR_INVALID;
        }
    }
    for (i = 0; i < extension; i++) {
        if (!name_char(text[base + 1 + i], &name[BASE_BYTES + i])) {
            return KERR_INVALID;
        }
    }
    return 0;
}

/* Adds one component of length bytes to out. */
static int32_t add_component(const char *text, uint32_t length, KPath *out)
{
    bool dot = length == 1 && text[0] == '.';
    bool dot_dot = length == 2 && memcmp(text, "..", 2) == 0;

    if (length == 0) {
        return KERR_INVALID;
    }
    out->creatable = !dot && !dot_dot;
    if (dot_dot && out->count > 0) {
        out->count--;
    }
    if (dot || dot_dot) {
        return 0;
    }
    if (out->count == PATH_DEPTH) {
        return KERR_INVALID;
    }
    out->count++;
    return parse_name(text, length, out->names[out->count - 1]);
}

/* Adds the components of text, which are separated by single slashes, to out. */
static int32_t add_components(const char *text, KPath *out)
{
    for (;;) {
        const char *slash = strchr(text, '/');
        uint32_t length = slash == NULL ? (uint32_t)strlen(text) : (uint32_t)(slash - text);
        int32_t result = add_component(text, length, out);

        if (result != 0 || slash == NULL) {
            return result;
        }
        text = slash + 1;
    }
}

/* Resolves path against cwd, a canonical absolute path, into out. */
int32_t path_parse(const char *cwd, const char *path, KPath *out)
{
    int32_t result;

    out->count = 0;
    out->creatable = false;
    if (path[0] == '/') {
        return path[1] == 0 ? 0 : add_components(path + 1, out);
    }
    if (cwd[1] != 0) {
        result = add_components(cwd + 1, out);
        if (result != 0) {
            return result;
        }
    }
    return add_components(path, out);
}

/* Writes name as NAME or NAME.EXT and returns its length. */
static uint32_t name_text(const uint8_t *name, char *out)
{
    uint32_t length = 0;
    uint32_t i;

    for (i = 0; i < BASE_BYTES && name[i] != ' '; i++) {
        out[length++] = (char)name[i];
    }
    if (name[BASE_BYTES] != ' ') {
        out[length++] = '.';
    }
    for (i = BASE_BYTES; i < NAME_BYTES && name[i] != ' '; i++) {
        out[length++] = (char)name[i];
    }
    return length;
}

/* Writes the canonical absolute path, at most DIR_PATH_MAX bytes with its NUL. */
void path_format(const KPath *path, char *out)
{
    uint32_t length = 0;
    uint32_t i;

    for (i = 0; i < path->count; i++) {
        out[length++] = '/';
        length += name_text(path->names[i], out + length);
    }
    if (length == 0) {
        out[length++] = '/';
    }
    out[length] = 0;
}

/* Writes an entry's listing text, NAME.EXT or NAME.EXT/ for a directory, with a NUL, and
 * returns its length without the NUL. At most 13 bytes and the NUL. */
uint32_t path_entry_text(const DirEntry *entry, char *out)
{
    uint32_t length = name_text(entry->name, out);

    if (entry->is_dir) {
        out[length++] = '/';
    }
    out[length] = 0;
    return length;
}

bool path_is_dot(const uint8_t *name)
{
    return memcmp(name, dot_name, NAME_BYTES) == 0 || memcmp(name, dot_dot_name, NAME_BYTES) == 0;
}
