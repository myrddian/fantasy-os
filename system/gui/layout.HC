/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

// The pane trees of frames (GUI plan G2 Task 3). Each frame tiles the pane area, rows 1 to 44,
// with a binary tree of nodes (gui.h): a pane, or a split of a rectangle into two children side
// by side or one above the other, at a divider. Rectangles are whole cells. A pane is never
// smaller than 8 x 4 cells, a title strip over a console of 8 x 3 (Review Focus 2): a split that
// would make one is refused, and a divider stops where a pane would become one. Every layout
// change moves the panes (PaneMove resizes their consoles) and redraws the whole pane area.

#define PANE_MIN_COLUMNS 8
#define PANE_MIN_ROWS 4 // the title strip and 3 console rows

// A free node, marked as a pane node of no pane, or -1.
static I32 NodeTake(class GuiState *g)
{
    I32 n;

    for (n = 0; n < GUI_NODES_MAX; n++) {
        if (g->nodes[n].kind == NODE_FREE) {
            memset(&g->nodes[n], 0, sizeof(g->nodes[n]));
            g->nodes[n].kind = NODE_PANE;
            g->nodes[n].pane = -1;
            return n;
        }
    }
    return -1;
}

static U0 NodeLeaf(class GuiState *g, I32 n, I32 pane, I32 parent)
{
    g->nodes[n].kind = NODE_PANE;
    g->nodes[n].pane = pane;
    g->nodes[n].parent = parent;
    g->panes[pane].node = n;
}

// The smallest width (kind NODE_COLUMNS) or height (NODE_ROWS) in cells that subtree n fits in.
static I32 NodeMin(class GuiState *g, I32 n, I32 kind)
{
    class GuiNode *node = &g->nodes[n];
    I32 a;
    I32 b;

    if (node->kind == NODE_PANE) {
        return kind == NODE_COLUMNS ? PANE_MIN_COLUMNS : PANE_MIN_ROWS;
    }
    a = NodeMin(g, node->a, kind);
    b = NodeMin(g, node->b, kind);
    if (node->kind == kind) {
        return a + b;
    }
    return a > b ? a : b;
}

// Split n's first child's size, first, kept where both children fit in size cells, and inside
// 1 to size - 1 when they cannot both fit.
static I32 NodeClamp(class GuiState *g, I32 n, I32 first, I32 size)
{
    class GuiNode *node = &g->nodes[n];
    I32 low = NodeMin(g, node->a, node->kind);
    I32 high = size - NodeMin(g, node->b, node->kind);

    first = first > high ? high : first;
    first = first < low ? low : first;
    first = first > size - 1 ? size - 1 : first;
    return first < 1 ? 1 : first;
}

// Lays subtree n out in the rectangle x, y, w, h (cells), moving its panes.
static U0 LayoutNode(class GuiState *g, I32 n, I32 x, I32 y, I32 w, I32 h)
{
    class GuiNode *node = &g->nodes[n];

    node->x = x;
    node->y = y;
    node->w = w;
    node->h = h;
    if (node->kind == NODE_PANE) {
        PaneMove(&g->panes[node->pane], node->pane, x * GUI_CELL_W, y * GUI_CELL_H,
                 w * GUI_CELL_W, h * GUI_CELL_H);
        return;
    }
    if (node->kind == NODE_COLUMNS) {
        node->first = NodeClamp(g, n, node->first, w);
        LayoutNode(g, node->a, x, y, node->first, h);
        LayoutNode(g, node->b, x + node->first, y, w - node->first, h);
    } else {
        node->first = NodeClamp(g, n, node->first, h);
        LayoutNode(g, node->a, x, y, w, node->first);
        LayoutNode(g, node->b, x, y + node->first, w, h - node->first);
    }
    g->dirty |= GUI_DIRTY_DESKTOP;
}

static I32 PaneSlot(class GuiState *g)
{
    I32 i;

    for (i = 0; i < GUI_PANES_MAX; i++) {
        if (!g->panes[i].used) {
            return i;
        }
    }
    return -1;
}

// Opens path with args in slot over node n's rectangle, as a pane of the shown frame, of the kind
// the command being run asks for (g->opening).
static I32 PaneOpenAt(class GuiState *g, I32 slot, I32 n, U8 *path, U8 *args)
{
    class GuiNode *node = &g->nodes[n];

    if (PaneOpen(&g->panes[slot], slot, path, args, node->x * GUI_CELL_W, node->y * GUI_CELL_H,
                 node->w * GUI_CELL_W, node->h * GUI_CELL_H, &g->opening) != 0) {
        return -1;
    }
    g->panes[slot].frame = g->frame;
    g->panes[slot].node = n;
    g->nodes[n].pane = slot;
    g->dirty |= GUI_DIRTY_DESKTOP;
    return slot;
}

// The shown frame's first pane, over the whole pane area, when it has none.
static I32 PaneFill(class GuiState *g, U8 *path, U8 *args)
{
    class GuiFrame *f = &g->frames[g->frame];
    I32 slot = PaneSlot(g);
    I32 n = slot >= 0 && f->root < 0 ? NodeTake(g) : -1;

    if (n < 0) {
        "GUI split refused\n";
        return -1;
    }
    g->nodes[n].parent = -1;
    g->nodes[n].y = GUI_PANE_TOP;
    g->nodes[n].w = g->area_columns;
    g->nodes[n].h = g->area_rows;
    if (PaneOpenAt(g, slot, n, path, args) < 0) {
        g->nodes[n].kind = NODE_FREE;
        return -1;
    }
    f->root = n;
    return slot;
}

static U0 NodeFree(class GuiState *g, I32 n)
{
    if (n >= 0) {
        g->nodes[n].kind = NODE_FREE;
    }
}

// Splits pane p's node into kind's two halves, the first first cells wide or high, and opens path
// with args in the second. Returns the new pane's number, or -1.
static I32 PaneSplitAt(class GuiState *g, class Pane *p, I32 kind, I32 first, U8 *path, U8 *args)
{
    I32 n = p->node;
    class GuiNode *node = &g->nodes[n];
    I32 slot = PaneSlot(g);
    I32 a = NodeTake(g);
    I32 b = NodeTake(g);
    class GuiNode *half;

    if (slot < 0 || b < 0) {
        "GUI split refused\n";
        NodeFree(g, a);
        NodeFree(g, b);
        return -1;
    }
    half = &g->nodes[b];
    half->parent = n;
    half->x = kind == NODE_COLUMNS ? node->x + first : node->x;
    half->y = kind == NODE_COLUMNS ? node->y : node->y + first;
    half->w = kind == NODE_COLUMNS ? node->w - first : node->w;
    half->h = kind == NODE_COLUMNS ? node->h : node->h - first;
    if (PaneOpenAt(g, slot, b, path, args) < 0) {
        NodeFree(g, a);
        NodeFree(g, b);
        return -1;
    }
    NodeLeaf(g, a, node->pane, n);
    node->kind = kind;
    node->a = a;
    node->b = b;
    node->first = first;
    node->pane = -1;
    LayoutNode(g, n, node->x, node->y, node->w, node->h);
    return slot;
}

// Splits pane p along its longer side in pixels, columns on a tie, and opens path with args in
// the new half, the right or lower one; with p NULL, opens it over the shown frame when that has
// no pane. Returns the new pane's number, or -1 with GUI split refused when a half would be under
// 8 x 4 cells or no pane slot or node is free.
static I32 PaneSplit(class GuiState *g, class Pane *p, U8 *path, U8 *args)
{
    I32 kind;
    I32 size;
    I32 least;

    if (p == NULL) {
        return PaneFill(g, path, args);
    }
    kind = p->w >= p->h ? NODE_COLUMNS : NODE_ROWS;
    size = kind == NODE_COLUMNS ? g->nodes[p->node].w : g->nodes[p->node].h;
    least = kind == NODE_COLUMNS ? PANE_MIN_COLUMNS : PANE_MIN_ROWS;
    if (size / 2 < least) {
        "GUI split refused\n";
        return -1;
    }
    return PaneSplitAt(g, p, kind, size / 2, path, args);
}

// The first pane, leftmost and topmost, of subtree n.
static I32 NodeFirstPane(class GuiState *g, I32 n)
{
    while (g->nodes[n].kind != NODE_PANE) {
        n = g->nodes[n].a;
    }
    return g->nodes[n].pane;
}

// Closes pane number pane: ends its tasks and frees its console (PaneEnd), and gives its sibling
// its parent's rectangle. A focused pane's focus goes to the sibling's first pane, or to none when
// the frame is left empty. Logs GUI close P.
static U0 PaneClose(class GuiState *g, I32 pane)
{
    class Pane *p = &g->panes[pane];
    class GuiFrame *f = &g->frames[p->frame];
    I32 n = p->node;
    I32 parent = g->nodes[n].parent;
    I32 sibling;
    I32 grand;
    I32 next = -1;

    PaneEnd(p, pane);
    NodeFree(g, n);
    g->drag = -1;
    "GUI close %d\n", pane;
    if (parent < 0) {
        f->root = -1;
    } else {
        sibling = g->nodes[parent].a == n ? g->nodes[parent].b : g->nodes[parent].a;
        grand = g->nodes[parent].parent;
        g->nodes[sibling].parent = grand;
        if (grand < 0) {
            f->root = sibling;
        } else if (g->nodes[grand].a == parent) {
            g->nodes[grand].a = sibling;
        } else {
            g->nodes[grand].b = sibling;
        }
        LayoutNode(g, sibling, g->nodes[parent].x, g->nodes[parent].y, g->nodes[parent].w,
                   g->nodes[parent].h);
        NodeFree(g, parent);
        next = NodeFirstPane(g, sibling);
    }
    g->dirty |= GUI_DIRTY_DESKTOP;
    if (f->focus == pane && p->frame == g->frame) {
        FocusSet(g, next);
    } else if (f->focus == pane) {
        f->focus = next;
    }
}

// Moves divider, a split node of the shown frame, to pixels along its axis (x for side-by-side
// panes, y for stacked ones), at the nearest cell boundary where both sides still fit. Panes
// whose size changed have their consoles resized.
static U0 PaneResize(class GuiState *g, I32 divider, I32 pixels)
{
    class GuiNode *node;
    I32 first;

    if (divider < 0 || divider >= GUI_NODES_MAX || g->nodes[divider].kind < NODE_COLUMNS) {
        return;
    }
    node = &g->nodes[divider];
    if (node->kind == NODE_COLUMNS) {
        first = (pixels + GUI_CELL_W / 2) / GUI_CELL_W - node->x;
        first = NodeClamp(g, divider, first, node->w);
    } else {
        first = (pixels + GUI_CELL_H / 2) / GUI_CELL_H - node->y;
        first = NodeClamp(g, divider, first, node->h);
    }
    if (first == node->first) {
        return;
    }
    node->first = first;
    LayoutNode(g, divider, node->x, node->y, node->w, node->h);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
