/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU Lesser General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See COPYING.LESSER and LICENSE for the terms governing use, modification, and redistribution.
 */

#include "internal.h"

#include <string.h>

/* The draw list's walk (spec/abi/libg2-v1.md#the-draw-list). The list is the program's memory
 * and the library keeps no copy of it. A submit walks it once: every command is emitted and
 * checked, the first pass into the part it is committed from, before any device word is written.
 * A list of more than one pass is walked again pass by pass, each bounded by its mark. */

Cons32DeviceStatus g2_list_init(Cons32G2List *list)
{
    if (!g2_word_buffer(list, sizeof(*list))) {
        return CONS32_DEVICE_INVALID;
    }
    memset(list->lib, 0, sizeof(list->lib));
    return CONS32_DEVICE_OK;
}

/* The nodes alone, before any command is emitted, so a cyclic or broken list costs one cheap
 * walk and not 16,384 emits. A node is a whole word-aligned command in RAM: `limit` is RAM_SIZE
 * less a command. */
static bool node_valid(const Cons32G2Cmd *cmd, uint32_t limit)
{
    uint32_t address = (uint32_t)cmd;

    return (address & 3u) == 0 && address <= limit;
}

static bool nodes_valid(const Cons32G2List *list, uint32_t limit)
{
    uint32_t nodes = 0;

    for (const Cons32G2Cmd *cmd = list->first; cmd != NULL; cmd = cmd->next) {
        if (nodes++ == G2_WALK_LIMIT || !node_valid(cmd, limit)) {
            return false;
        }
    }
    return true;
}

static uint32_t node_limit(void)
{
    return *CONS32_RAM_SIZE - sizeof(Cons32G2Cmd);
}

/* A command that is not hidden, checked first in the debug build, as its transfers. */
static Cons32DeviceStatus command(const Cons32G2Cmd *cmd, G2Clip *clip, G2Emit *emit)
{
    if (g2_debug) {
        Cons32DeviceStatus status = g2_cmd_check(cmd);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
    }
    return g2_emit(cmd, clip, emit);
}

/* Every node is checked as it is emitted, so a list changed after the debug build's node walk
 * still ends, and a cyclic list ends at the node bound in the release build, which has no node
 * walk. Hidden nodes are skipped without a call. Once the list does not fit G2_PASS_LIMIT passes
 * the release build only counts the nodes and the debug build only checks the commands, so a
 * list that breaks a rule is INVALID before one that does not fit is NO_SPACE. */
Cons32DeviceStatus g2_list_plan(const Cons32G2List *list, G2Part *store, G2Plan *plan)
{
    uint32_t limit = node_limit();
    uint32_t nodes = 0;
    G2Clip clip;
    G2Emit emit;

    if (!g2_word_buffer(list, sizeof(*list)) || (g2_debug && !nodes_valid(list, limit))) {
        return CONS32_DEVICE_INVALID;
    }
    g2_emit_begin(&clip);
    g2_plan_begin(plan, list, store, &clip);
    for (const Cons32G2Cmd *cmd = list->first; cmd != NULL; cmd = cmd->next) {
        if (nodes++ == G2_WALK_LIMIT || !node_valid(cmd, limit)) {
            return CONS32_DEVICE_INVALID;
        }
        if ((cmd->mode & CONS32_G2_HIDE) == 0 && plan->passes > G2_PASS_LIMIT) {
            if (g2_debug && g2_cmd_check(cmd) != CONS32_DEVICE_OK) {
                return CONS32_DEVICE_INVALID;
            }
        } else if ((cmd->mode & CONS32_G2_HIDE) == 0) {
            Cons32DeviceStatus status = command(cmd, &clip, &emit);
            if (status == CONS32_DEVICE_OK && emit.count != 0) {
                status = g2_plan_take(plan, cmd, nodes - 1u, &clip, &emit);
            }
            if (status != CONS32_DEVICE_OK) {
                return status;
            }
        }
    }
    g2_plan_end(plan, nodes);
    return plan->passes > G2_PASS_LIMIT ? CONS32_DEVICE_NO_SPACE : CONS32_DEVICE_OK;
}

/* Pass `p` again, into g2_part, from its mark: exactly its nodes, ending where the next pass
 * starts (the list's end for the last), with exactly its commands and transfers. */
Cons32DeviceStatus g2_list_pass(const G2Plan *plan, uint32_t p)
{
    const G2PassMark *mark = &plan->mark[p];
    const Cons32G2Cmd *end = p + 1u < plan->passes ? plan->mark[p + 1u].first : NULL;
    const Cons32G2Cmd *cmd = mark->first;
    uint32_t limit = node_limit();
    uint32_t commands = 0;
    G2Clip clip = mark->clip;
    G2Emit emit;

    g2_part_open();
    for (uint32_t n = 0; n < mark->nodes; n++, cmd = cmd->next) {
        if (cmd == NULL || !node_valid(cmd, limit)) {
            return CONS32_DEVICE_INVALID;
        }
        if ((cmd->mode & CONS32_G2_HIDE) != 0) {
            continue;
        }
        Cons32DeviceStatus status = command(cmd, &clip, &emit);
        if (status != CONS32_DEVICE_OK) {
            return status;
        }
        if (emit.count != 0 && !g2_pass_take(&g2_part.head, &g2_part, &emit, mark->index + n)) {
            return CONS32_DEVICE_INVALID;
        }
        commands += emit.count != 0 ? 1u : 0u;
    }
    bool same = cmd == end && commands == mark->commands && g2_part.head.count == mark->transfers;
    return same ? CONS32_DEVICE_OK : CONS32_DEVICE_INVALID;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: LGPL-3.0-or-later
