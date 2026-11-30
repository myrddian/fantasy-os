#include "editor-view.h"
#include "board-ui.h"
#include "lisp.h"
#include <cons32_gfx.h>
#include <string.h>

enum Layout { LEFT = 5, TOP = 9, WIDTH = 80, HEIGHT = 30, GUTTER = 6, SOURCE_ROWS = 22 };
enum Ink { CANVAS = 32, PANEL, RULE, TEXT, MUTED, MINT, AMBER, CORAL, DEEP };

static int first_row, first_col;
static uint32_t last[HEIGHT][WIDTH], cells[WIDTH];

void rm_editor_view_reset(void)
{
    first_row = 0;
    first_col = 0;
    memset(last, 0, sizeof(last));
}

void rm_editor_hide(void)
{
    rm_panel_hide();
    rm_editor_view_reset();
}

static void clear_row(int ink, int background)
{
    uint32_t fill = gfx_glyph_cell(' ', ink, background, 0);
    for (int i = 0; i < WIDTH; i++) {
        cells[i] = fill;
    }
}

static bool publish(int row)
{
    if (memcmp(last[row], cells, sizeof(cells)) == 0) {
        return true;
    }
    if (gfx_glyph_cells(LEFT, TOP + row, cells, WIDTH) != CONS32_DEVICE_OK) {
        return false;
    }
    memcpy(last[row], cells, sizeof(cells));
    return true;
}

static void label(int col, const char *text, int ink, int background)
{
    while (*text != 0 && col < WIDTH - 1) {
        cells[col++] = gfx_glyph_cell((uint8_t)*text++, ink, background, 0);
    }
}

static bool bar(int row, const char *text, int ink, int background)
{
    clear_row(ink, background);
    label(2, text, ink, background);
    return publish(row);
}

typedef struct Syntax {
    char quote;
    bool escaped, comment, keyword, word;
} Syntax;

static int syntax_ink(Syntax *state, char c)
{
    if (state->comment && c != '\n') {
        return MUTED;
    }
    state->comment = false;
    if (state->escaped) {
        state->escaped = false;
    } else if (c == '\\') {
        state->escaped = true;
    } else if (state->quote != 0) {
        if (c == state->quote) {
            state->quote = 0;
        }
    } else if (c == '"' || c == '|') {
        state->quote = c;
        state->keyword = false;
    } else if (c == ';') {
        state->comment = true;
        return MUTED;
    } else if (c == '(' || c == ')' || c == ' ' || c == '\t' || c == '\n' || c == '\'') {
        state->word = false;
        state->keyword = false;
        return c == '(' || c == ')' ? MINT : TEXT;
    } else if (!state->word) {
        state->word = true;
        state->keyword = c == ':';
    }
    return state->keyword ? AMBER : TEXT;
}

static void gutter(int number)
{
    for (int i = 0; i < GUTTER - 1; i++) {
        cells[i] = gfx_glyph_cell(' ', MUTED, PANEL, 0);
    }
    for (int i = GUTTER - 2; number > 0 && i > 0; i--) {
        cells[i] = gfx_glyph_cell('0' + number % 10, MUTED, PANEL, 0);
        number /= 10;
    }
}

static int source_row(const EditorBuffer *edit, Syntax *state, int pos, int line)
{
    clear_row(TEXT, DEEP);
    if (pos > edit->length) {
        return pos;
    }
    gutter(line + 1);
    for (int col = 0;; col++) {
        char c = edit->text[pos];
        bool end = c == 0 || c == '\n';
        int ink = syntax_ink(state, c);
        uint32_t scalar = ' ', bytes = 1;
        if (!end) {
            bytes = lisp_utf8_decode(edit->text + pos, (uint32_t)(edit->length - pos), &scalar);
            if (bytes == 0) {
                scalar = '?';
                bytes = 1;
            }
        }
        int x = GUTTER + col - first_col;
        if (x >= GUTTER && x < WIDTH - 1) {
            int glyph = scalar == '\t' ? ' ' : lisp_console_cell(scalar);
            int fg = pos == edit->cursor ? CANVAS : ink;
            int bg = pos == edit->cursor ? MINT : edit->selected ? RULE : DEEP;
            cells[x] = gfx_glyph_cell(glyph < 0 ? '?' : glyph, fg, bg, 0);
        }
        if (end) {
            return pos + 1;
        }
        pos += (int)bytes;
    }
}

static int visible_start(const EditorBuffer *edit)
{
    int row = 0, col = 0;
    for (int i = 0; i < edit->cursor; i++) {
        if (edit->text[i] == '\n') {
            row++;
            col = 0;
        } else if (((uint8_t)edit->text[i] & 0xc0u) != 0x80u) {
            col++;
        }
    }
    if (row < first_row || row >= first_row + SOURCE_ROWS) {
        first_row = row < first_row ? row : row - SOURCE_ROWS + 1;
    }
    if (col < first_col || col >= first_col + WIDTH - GUTTER - 1) {
        first_col = col < first_col ? col : col - (WIDTH - GUTTER - 2);
    }
    int start = 0;
    for (int i = 0; i < first_row; i++) {
        while (edit->text[start] != '\n') {
            start++;
        }
        start++;
    }
    return start;
}

bool rm_editor_draw(const EditorBuffer *edit, const char *message)
{
    if (!bar(0, "LISP SOURCE EDITOR", MINT, PANEL) ||
        !bar(1, "Define (bot) to return :forward, :back, :left, :right or :wait.", MUTED, PANEL)) {
        return false;
    }
    int start = visible_start(edit);
    Syntax state = {0};
    for (int i = 0; i < start; i++) {
        syntax_ink(&state, edit->text[i]);
    }
    for (int row = 0; row < SOURCE_ROWS; row++) {
        start = source_row(edit, &state, start, first_row + row);
        if (!publish(2 + row)) {
            return false;
        }
    }
    if (!bar(24, "(scan forward right)   offsets -2..2     (heading)     (target)", MINT, PANEL)) {
        return false;
    }
    if (message && *message) {
        if (!bar(25, "Compile error", CORAL, PANEL) || !bar(26, message, TEXT, PANEL)) {
            return false;
        }
    } else if (!bar(25, edit->full ? "Source buffer full (8191 bytes)." : "", AMBER, PANEL) ||
               !bar(26, "", MUTED, PANEL)) {
        return false;
    }
    return bar(27, "F5   Compile + run       F2   Compile + pause       Esc   Cancel", TEXT,
               CANVAS) &&
           bar(28, "Ctrl-A   Select all      Arrows   Move              Tab   Indent", MUTED,
               CANVAS) &&
           bar(29, "", TEXT, CANVAS);
}
