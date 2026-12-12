/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// Scene panes (GUI plan G2 Task 5, ADR 0028 Amendment 1 section A4): scene COMMAND runs a game in
// a pane. The GUI leases the scene engine to the program (SceneLease), which draws its scene
// through a LIBGFX scene session, and keeps the presentation registers, which place the scene in
// the pane's body: PRESENT_ORIGIN at the body's top left, the clip to the body, and the key, the
// theme's body colour, which the GUI paints the body's raster with, so the scene shows there and
// the body colour beyond it. The glyph plane is transparent over the body. Only one task holds
// the lease, so there is one scene pane at a time. Closing the pane ends the program, whose end
// gives the lease back, and the GUI then stops placing the scene. A hidden frame's scene pane is
// not placed until its frame is shown again.

#define SCENE_ON 1u

// Writes the presentation registers: the scene in pane p's body, or nothing for p NULL. Returns
// whether they were written; LIBGFX refuses while the presentation is busy, and the next draw
// tries again.
static Bool ScenePlace(class Pane *p, class Theme *t)
{
    Cons32GfxComposition place;

    memset(&place, 0, sizeof(place));
    if (p != NULL) {
        place.control = SCENE_ON;
        place.x = p->x;
        place.y = p->y + GUI_CELL_H;
        place.clip.x = place.x;
        place.clip.y = place.y;
        place.clip.width = p->w;
        place.clip.height = p->h - GUI_CELL_H;
        place.key = t->body;
    }
    return gfx_scene_compose(&place) == CONS32_DEVICE_OK;
}

// Draws the pane's title when it changed, its body's raster in the key colour while a full redraw
// has pages to draw, and places its scene when it moved.
static U0 ScenePaneDraw(class Pane *p, class Theme *t)
{
    p->presented = false;
    if (p->title_dirty) {
        PaneTitle(p, t);
    }
    if (p->pages > 0) {
        gfx_fill(p->x, p->y + GUI_CELL_H, p->w, p->h - GUI_CELL_H, t->body);
        p->presented = true;
        p->pages--;
    }
    if (p->place && ScenePlace(p, t)) {
        p->place = false;
    }
}

// Once a draw: stops placing the scene when the scene pane has closed or its frame is hidden, and
// places it again when its frame is shown.
static U0 SceneFrame(class GuiState *g)
{
    class Pane *p = g->scene_pane >= 0 ? &g->panes[g->scene_pane] : NULL;
    Bool shown = p != NULL && p->used && p->kind == PANE_SCENE && p->frame == g->frame;

    if (p != NULL && (!p->used || p->kind != PANE_SCENE)) {
        g->scene_pane = -1;
    }
    if (shown && !g->scene_on) {
        p->place = true;
        g->scene_on = true;
    } else if (!shown && g->scene_on && ScenePlace(NULL, &g->theme)) {
        g->scene_on = false;
    }
}

// After the screen comes back from a full-screen program, whose borrow ended the lease, the scene
// pane's program, if it still runs, gets the lease again, and the scene is placed again.
static U0 SceneRenew(class GuiState *g)
{
    class Pane *p;
    I32 result;

    if (g->scene_pane < 0 || !g->panes[g->scene_pane].used) {
        return;
    }
    p = &g->panes[g->scene_pane];
    p->place = true;
    if (!p->done) {
        result = SceneLease(p->task);
        if (result != 0) {
            "GUI scene error %d\n", result;
        }
    }
}

// Whether scene panes are unavailable: under LIBGFX's V2 driver (a Graphics V2 machine, V2
// library plan Task 15) the GUI leases no scene, as the V2 design's ruling V14 has it, since the
// compatibility driver does not show a lessee's scene in a pane.
static Bool SceneUnavailable()
{
    Cons32GfxCaps caps;
    return gfx_caps(&caps) == CONS32_DEVICE_OK && caps.driver == CONS32_GFX_DRIVER_V2;
}
// scene COMMAND [ARGS]: runs the program COMMAND names in a new scene pane and leases it the scene
// engine. Logs GUI scene P T, or GUI scene error E when the lease is refused. A scene pane closed
// in the same event drain no longer counts, though SceneFrame has not seen it yet.
static I32 CommandScene(class GuiState *g, U8 *args)
{
    U8 path[GUI_PATH_MAX];
    U8 *rest;
    U8 *name = CommandWords(args, &rest);
    I32 pane;
    I32 result;

    if (name == NULL) {
        CmdlineMessage(g, "usage: scene COMMAND", "");
        return COMMAND_FAILED;
    }
    if (SceneUnavailable()) {
        CmdlineMessage(g, "scene panes are not available on this machine", "");
        "GUI scene not available\n";
        return COMMAND_FAILED;
    }
    if (g->scene_pane >= 0 && g->panes[g->scene_pane].used &&
        g->panes[g->scene_pane].kind == PANE_SCENE) {
        CmdlineMessage(g, "one scene pane at a time: close it first", "");
        return COMMAND_FAILED;
    }
    if (!CommandProgram(g, name, path)) {
        CmdlineMessage(g, "not found: ", name);
        return COMMAND_NOT_FOUND;
    }
    g->opening.kind = PANE_SCENE;
    pane = CommandOpen(g, path, rest);
    g->opening.kind = PANE_TEXT;
    if (pane < 0 || g->panes[pane].task < 0) {
        return pane;
    }
    result = SceneLease(g->panes[pane].task);
    if (result != 0) {
        "GUI scene error %d\n", result;
        return pane;
    }
    "GUI scene %d %d\n", pane, g->panes[pane].task;
    g->scene_pane = pane;
    g->scene_on = false;
    return pane;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
