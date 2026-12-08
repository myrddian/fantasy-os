; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Select the evolved route in Lisp and play it on the guest scene and synth devices.

(defun mz3-cute (&optional (speed 1))
  (let* ((record (aref *mz3-replays* (1- (length *mz3-replays*))))
         (path (aref record 3))
         (assets (vector *maze-cute-palette* *maze-cute-tiles* *maze-cute-map*)))
    (device-call :gfx-open 2 2)
    (device-call :snd-init)
    (%maze-play path speed *mz-goal* *maze-cute-art* *maze-cute-melody*
                *maze-cute-bass* assets (aref record 0) (aref record 1))
    (device-call :snd-shutdown)
    (device-call :gfx-close)
    :closed))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
