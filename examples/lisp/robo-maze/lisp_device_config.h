/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef ROBO_MAZE_LISP_DEVICE_CONFIG_H
#define ROBO_MAZE_LISP_DEVICE_CONFIG_H

#include <device/lisp_device_config.h>
#include "robo-maze/music.h"

/* Embedded hardware service never evaluates Lisp or changes a Lisp world. */
#define LISP_APPLICATION_POLL() rm_audio_service()
#define LISP_APPLICATION_SOUND_BUSY() rm_audio_active()

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
