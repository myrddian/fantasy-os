// grep [-i] [-n] [-v] PATTERN FILE...: prints the lines of each FILE that hold PATTERN as a
// literal substring (no regular expressions). -i ignores ASCII case, -n puts N: before a line,
// -v selects the lines that do not hold it. With more than one FILE each line starts FILE:. Exits
// 0 when any line was selected, 1 when none was and 2 on any error, a usage error too. It scans
// every byte (NULs print as nothing); the plain matcher takes about 450M CONS-32 clocks per 2 MiB.
#include "tool.HC"

#define GREP_USAGE "grep [-i] [-n] [-v] PATTERN FILE..."
#define GREP_IGNORE_CASE 1
#define GREP_NUMBER 2
#define GREP_INVERT 4

static U32 GrepFold(U32 c, Bool fold)
{
    return fold && c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

// Whether the length bytes at line hold the pattern.
static Bool GrepHolds(const U8 *line, U32 length, const U8 *pattern, U32 pattern_length, Bool fold)
{
    U32 start;
    U32 i;

    for (start = 0; start + pattern_length <= length; start++) {
        for (i = 0; i < pattern_length; i++) {
            if (GrepFold(line[start + i], fold) != GrepFold(pattern[i], fold)) {
                break;
            }
        }
        if (i == pattern_length) {
            return true;
        }
    }
    return false;
}

// Prints the length bytes at line, which end at a NUL the file may hold: each run between NULs,
// and nothing for the NULs.
static U0 GrepPrint(U8 *line, U32 length)
{
    U8 *end = line + length;

    *end = 0;
    while (line < end) {
        "%s", line;
        line += strlen(line) + 1;
    }
    "\n";
}

// Prints the selected lines of the size bytes of text, which hold a NUL after them and may hold
// NULs inside. Returns how many it printed.
static U32 GrepText(U8 *text, U32 size, const U8 *label, const U8 *pattern, U32 flags)
{
    U32 pattern_length = strlen(pattern);
    U8 *limit = text + size;
    U32 number = 0;
    U32 printed = 0;

    while (text < limit) {
        U8 *end = memchr(text, '\n', limit - text);
        Bool selected;

        if (end == NULL) {
            end = limit;
        }
        number++;
        selected = GrepHolds(text, end - text, pattern, pattern_length, flags & GREP_IGNORE_CASE) !=
                   ((flags & GREP_INVERT) != 0);
        if (selected) {
            if (label != NULL) {
                "%s:", label;
            }
            if (flags & GREP_NUMBER) {
                "%u:", number;
            }
            GrepPrint(text, end - text);
            printed++;
        }
        text = end == limit ? limit : end + 1;
    }
    return printed;
}

// Searches one file. Returns 2 for a file that cannot be read, 0 if it printed a line, else 1.
static I32 GrepFile(const U8 *path, const U8 *label, const U8 *pattern, U32 flags)
{
    U8 *text;
    U32 size;
    I32 result = ToolReadAll(path, &text, &size);
    U32 printed;

    if (result < 0) {
        ToolFail("read", path, result);
        return 2;
    }
    printed = GrepText(text, size, label, pattern, flags);
    free(text);
    return printed > 0 ? 0 : 1;
}

I32 main(I32 argc, U8 **argv)
{
    U32 flags;
    I32 first = ToolOptions(argc, argv, "inv", &flags);
    I32 status = 1;
    I32 i;

    if (first < 0 || argc - first < 2) {
        ToolUsage(GREP_USAGE);
        return 2;
    }
    for (i = first + 1; i < argc; i++) {
        I32 result = GrepFile(argv[i], argc - first > 2 ? argv[i] : NULL, argv[first], flags);

        if (result == 2 || (result == 0 && status != 2)) {
            status = result;
        }
    }
    return status;
}
