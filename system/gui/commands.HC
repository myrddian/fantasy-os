// The command line's commands (GUI plan G2 Task 3, ruling R12). A line is a name and its
// arguments. The built-ins are a table, so Task 4 adds its built-ins as rows and its saved
// commands and program lookup before the not found: NAME message:
//   split        splits the focused pane and opens SHELL in the new half, which gets the focus
//   close        closes the focused pane, ending its program and the tasks it started
//   frame NAME   shows that frame, making it if new

class GuiCommand {
    U8 *name;
    U0 (*run)(class GuiState *g, U8 *args);
};

static U0 CommandSplit(class GuiState *g, U8 *args)
{
    I32 pane = PaneSplit(g, g->focus >= 0 ? &g->panes[g->focus] : NULL, GUI_SHELL, NULL);

    if (pane >= 0) {
        FocusSet(g, pane);
    }
}

static U0 CommandClose(class GuiState *g, U8 *args)
{
    if (g->focus >= 0) {
        PaneClose(g, g->focus);
    }
}

static U0 CommandFrame(class GuiState *g, U8 *args)
{
    if (!*args || strlen(args) > GUI_NAME_MAX || strchr(args, ' ')) {
        CmdlineMessage(g, "usage: frame NAME, a name of up to 40 characters", "");
        return;
    }
    FrameSwitch(g, args);
}

#define GUI_COMMANDS 3

static class GuiCommand gui_commands[GUI_COMMANDS] = {
    {"split", &CommandSplit},
    {"close", &CommandClose},
    {"frame", &CommandFrame},
};

// Runs line: its first word names the command, and the rest, from its first non-blank, without
// trailing blanks, is the arguments. A blank line does nothing.
static U0 CommandRun(class GuiState *g, U8 *line)
{
    U8 *end = line + strlen(line);
    U8 *args;
    I32 i;

    while (end > line && end[-1] == ' ') {
        *--end = 0;
    }
    while (*line == ' ') {
        line++;
    }
    if (!*line) {
        return;
    }
    args = line;
    while (*args && *args != ' ') {
        args++;
    }
    if (*args) {
        *args++ = 0;
    }
    while (*args == ' ') {
        args++;
    }
    for (i = 0; i < GUI_COMMANDS; i++) {
        if (strcmp(gui_commands[i].name, line) == 0) {
            gui_commands[i].run(g, args);
            return;
        }
    }
    CmdlineMessage(g, "not found: ", line);
}
