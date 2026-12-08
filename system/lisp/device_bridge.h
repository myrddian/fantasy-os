/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_DEVICE_BRIDGE_H
#define CONS32_LISP_DEVICE_BRIDGE_H

#include <lisp_device_config.h>

#ifdef LISP_DEVICE_BRIDGE
#include "execution.h"

void lisp_device_enter(LispWorld *, LispProcess *, LispFrame *);
void lisp_device_step(LispWorld *, LispProcess *, LispFrame *);
void lisp_device_frame_drop(LispWorld *, LispFrame *);
void lisp_device_process_done(LispWorld *, const LispProcess *);
void lisp_device_service(LispWorld *);
bool lisp_device_pending(const LispWorld *);
bool lisp_device_saveable(const LispWorld *);
#if __CONS32_PROFILE__
void lisp_device_wait_hardware(LispProcess *);
bool lisp_device_wait_sound(LispProcess *, uint32_t lo, uint32_t hi);
void lisp_device_idle(LispWorld *);
#endif
#endif

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
