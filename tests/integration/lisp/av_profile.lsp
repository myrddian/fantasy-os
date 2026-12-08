; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

(defun av-await-probe ()
  (device-call :snd-init)
  (let ((empty (device-call :snd-await))
        (effect (device-call :snd-effect-synth
                             (vector 166000 2048 64 18 240 128 128 0)
                             (vector (vector 10000000 166000 128 1)
                                     (vector 11000000 166000 0 0))
                             0)))
    (let ((deadline (aref (device-call :snd-next-deadline) 0))
          (before (aref (device-call :snd-time) 0))
          (due (device-call :snd-await))
          (after (aref (device-call :snd-time) 0)))
      (device-call :snd-effect-cancel effect)
      (device-call :snd-shutdown)
      (list empty (< before deadline) due (>= after deadline)))))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
