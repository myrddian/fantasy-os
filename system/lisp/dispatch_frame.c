/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"
#include "condition.h"
#include "console_read.h"
#include "transfer.h"
#include "device_bridge.h"

void lisp_dispatch_frame(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    switch (frame->kind) {
    case FRAME_EVAL:
        lisp_eval_step(world, process, frame);
        break;
    case FRAME_LET:
    case FRAME_SETQ:
    case FRAME_SPECIAL:
    case FRAME_BODY:
        lisp_binding_step(world, process, frame);
        break;
    case FRAME_LOOP:
        lisp_loop_step(world, process, frame);
        break;
    case FRAME_CALL:
    case FRAME_APPLY:
    case FRAME_MACROEXPAND:
    case FRAME_SPLICE:
        lisp_call_step(world, process, frame);
        break;
    case FRAME_QUOTE:
        lisp_quote_step(world, process, frame);
        break;
    case FRAME_MULTIPLE_LIST:
        lisp_multiple_list_step(world, process, frame);
        break;
    case FRAME_DEFINE:
        lisp_native_define_step(world, process, frame);
        break;
    case FRAME_NATIVE_BIND:
        lisp_native_bind_step(world, process, frame);
        break;
    case FRAME_CONSOLE_READ:
        lisp_read_step(world, process, frame);
        break;
    case FRAME_CONDITION_SCOPE:
        lisp_scope_step(world, process, frame);
        break;
    case FRAME_CONDITION_SIGNAL:
        lisp_condition_step(world, process, frame);
        break;
    case FRAME_TRANSFER_CLEANUP:
        lisp_cleanup_step(world, process, frame);
        break;
#ifdef LISP_DEVICE_BRIDGE
    case FRAME_DEVICE_CALL:
        lisp_device_step(world, process, frame);
        break;
#endif
    case FRAME_NATIVE:
        lisp_native_step(world, process, frame);
        break;
    default:
        lisp_flow_step(world, process, frame);
        break;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
