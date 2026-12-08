// Full-screen programs (GUI plan G2 Task 5, ADR 0028 section 3 and Amendment 1 section A1): the GUI
// lends its screen (GraphicsLend), so a program that opens graphics on a text console, such as a
// LIBGFX DEFAULT or BUFFERED_1024 program run from the command line, borrows it. The kernel tells
// the GUI with event type 9 on console 1: subtype 1 lent, 2 held, 3 returned, the borrower's task
// id in bits 15:8. While lent the GUI makes no LIBGFX or graphics MMIO call. Ctrl+Alt+F12 holds
// the borrower and gives the screen back (held), and the borrower's end gives it back too
// (returned); either way the GUI reopens its LIBGFX session, retrying each turn while that fails,
// and redraws everything. After a hold
// the command line asks End or Keep: e ends the program, k keeps it held, and held lists the kept
// ones, which resume ID gives the screen again. A held program that ends, killed from the rescue
// SHELL say, drops out of held. Log lines: GUI lent T, GUI held T, GUI resume T, GUI returned T.

#define FULL_CHAR 7u
#define FULL_LENT 1u
#define FULL_HELD 2u
#define FULL_RETURNED 3u
#define FULL_UNSAVED 0x10000u // a returned borrower the hold ended, as its save did not fit

// Graphics in buffered 1024 x 768, lent to full-screen programs, with the glyph plane in 8 x 16.
// At boot (boot set) each failure is logged and a failed lend is not fatal. Returns 0, or the
// first failure's status with the session closed again, so a later call starts afresh.
static I32 ScreenOpen(Bool boot)
{
    Cons32GfxGlyphs glyphs;
    I32 status = gfx_open(CONS32_GFX_BUFFERED_1024, 0);

    if (status != CONS32_DEVICE_OK) {
        if (boot) {
            "GUI graphics error %d\n", status;
        }
        return status;
    }
    status = GraphicsLend(1);
    if (status != 0 && boot) {
        "GUI lend error %d\n", status;
    } else if (status != 0) {
        gfx_close();
        return status;
    }
    glyphs.enabled = 1;
    glyphs.cell = CONS32_GFX_GLYPH_8X16;
    glyphs.font = 0;
    glyphs.origin_x = 0;
    glyphs.origin_y = 0;
    status = gfx_glyphs(&glyphs);
    if (status != CONS32_DEVICE_OK) {
        if (boot) {
            "GUI glyphs error %d\n", status;
        }
        gfx_close();
        return status;
    }
    return 0;
}

// Opens graphics again after a full-screen program (ScreenBack). Until it succeeds the GUI stays
// lent, drawing nothing, and the main loop calls this again each turn.
// The first failure is logged, GUI reopen error N, and then the success, GUI reopen done. On
// success everything is redrawn, the palette too, with the icons, font and Copper band set up
// again (look.HC), and lending is armed again.
static U0 ScreenReopen(class GuiState *g)
{
    I32 status = ScreenOpen(false);

    if (status != 0) {
        if (!g->reopen_failed) {
            "GUI reopen error %d\n", status;
        }
        g->reopen_failed = true;
        return;
    }
    if (g->reopen_failed) {
        "GUI reopen done\n";
    }
    g->reopen = false;
    g->reopen_failed = false;
    g->lent = false;
    g->dirty = GUI_DIRTY_ALL;
    g->raster_pages = GUI_RASTER_PAGES;
    LookScreen(g, true);
    SceneRenew(g);
}

// The screen is back: the borrower left the GUI's display registers and nothing else, so the GUI
// closes its stale LIBGFX session and opens it again (ScreenReopen).
static U0 ScreenBack(class GuiState *g)
{
    if (g->reopen) {
        return;
    }
    gfx_close();
    g->reopen = true;
    g->reopen_failed = false;
    ScreenReopen(g);
}

// Whether task is held by the hold key.
static Bool FullHeld(I32 task)
{
    KTaskInfo info;

    return TaskInfo(task, &info) == 0 && info.state == TASK_HELD;
}

// Drops the kept programs that are no longer held: ended, or resumed some other way.
static U0 FullPurge(class GuiState *g)
{
    I32 i = 0;

    while (i < g->held_count) {
        if (FullHeld(g->held[i])) {
            i++;
            continue;
        }
        g->held[i] = g->held[--g->held_count];
    }
}

// The held program's End/Keep answer: e or E ends it, k or K keeps it held. Other characters wait.
static U0 FullAnswer(class GuiState *g, U32 c)
{
    U8 id[12];

    id[0] = 0;
    AppendDecimal(id, g->asking);
    if (c == 'k' || c == 'K') {
        FullPurge(g);
        if (g->held_count < GUI_HELD_MAX) {
            g->held[g->held_count++] = g->asking;
        }
        "GUI held %d\n", g->asking;
        CmdlineMessage(g, "kept: resume ", id);
    } else if (c == 'e' || c == 'E') {
        TaskKill(g->asking);
        CmdlineMessage(g, "ended ", id);
    } else {
        return;
    }
    g->asking = 0;
}

static U0 FullAsk(class GuiState *g, I32 task)
{
    U8 text[GUI_CMDLINE_MAX + 1];

    g->asking = task;
    strcpy(text, "held ");
    AppendDecimal(text, task);
    strcat(text, ": e ends it, k keeps it");
    CmdlineMessage(g, text, "");
}

// An event of console 1 for full-screen programs: a type-9 event, or a character while the
// End/Keep question waits for its answer (route.HC).
static U0 FullscreenEvent(class GuiState *g, U32 event)
{
    U32 subtype = event & 0xFFu;
    I32 task = (event >> 8) & 0xFFu;

    if (event >> 24 == FULL_CHAR) {
        FullAnswer(g, event & 0x1FFFFFu);
    } else if (subtype == FULL_LENT) {
        g->lent = true;
        g->lent_task = task;
        "GUI lent %d\n", task;
    } else if (subtype == FULL_HELD && g->lent) {
        ScreenBack(g);
        FullAsk(g, task);
    } else if (subtype == FULL_RETURNED && g->lent) {
        ScreenBack(g);
        "GUI returned %d\n", task;
        if (event & FULL_UNSAVED) {
            CmdlineMessage(g, "ended: no room to hold it", "");
        }
    }
}

// Once a second: kept programs that ended drop out of held. A type-9 event is never made good from
// the borrower's task entry, which shows it held while the hold still saves the screen.
static U0 FullscreenCheck(class GuiState *g)
{
    FullPurge(g);
}

// held: lists the kept programs, held: T NAME, ..., or held: none.
static I32 CommandHeld(class GuiState *g, U8 *args)
{
    U8 text[GUI_CMDLINE_MAX + 1];
    U8 name[TASK_NAME_SIZE + 1];
    KTaskInfo info;
    I32 i;

    FullPurge(g);
    strcpy(text, g->held_count == 0 ? "held: none" : "held:");
    for (i = 0; i < g->held_count && TaskInfo(g->held[i], &info) == 0; i++) {
        strcat(text, i == 0 ? " " : ", ");
        AppendDecimal(text, g->held[i]);
        strcat(text, " ");
        memcpy(name, info.name, TASK_NAME_SIZE);
        name[TASK_NAME_SIZE] = 0;
        strcat(text, name);
    }
    CmdlineMessage(g, text, "");
    return COMMAND_NO_PANE;
}

// resume ID: gives the kept program ID the screen again (GraphicsResume), logging GUI resume T.
static I32 CommandResume(class GuiState *g, U8 *args)
{
    U8 *at = args;
    I32 task = PixelsNumber(&at);
    I32 i;
    I32 result;

    FullPurge(g);
    for (i = 0; i < g->held_count && g->held[i] != task; i++) {
    }
    if (i == g->held_count || task <= 0 || *at) {
        CmdlineMessage(g, "not held: ", args);
        return COMMAND_FAILED;
    }
    result = GraphicsResume(task);
    if (result != 0) {
        CmdlineMessage(g, result == -6 ? "busy, try again: resume " : "cannot resume ", args);
        return COMMAND_FAILED;
    }
    g->held[i] = g->held[--g->held_count];
    g->lent = true;
    g->lent_task = task;
    "GUI resume %d\n", task;
    return COMMAND_NO_PANE;
}
