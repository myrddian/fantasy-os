; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; This small module can be interpreted or compiled by the guest seed compiler.
(defun media-schedule-start-effect (frequency)
  (device-call :snd-effect-synth
    (vector 12000 0 32 0 225 120 100 0)
    (vector (vector 0 12000 120 1)
            (vector 70000000 frequency 120 1)
            (vector 180000000 frequency 120 0))
    0))

(defun media-schedule-flip ()
  (device-call :gfx-present))

(defun media-clip-native-arm (sample)
  (snd-queue-sample-clip sample 8
    (vector (snd-sample-event 75000000 :rate 0)
            (snd-sample-event 75000000 :volume 192)
            (snd-sample-event 75000000 :pan 220)
            (snd-sample-event 75000000 :retrigger)
            (snd-sample-event 220000000 :stop))))

; The native test helper stops this hardware job after the volume prefix.
(defun media-clip-fault-arm (sample)
  (snd-queue-sample-clip sample 8
    (vector (snd-sample-event 45000000 :volume 201)
            (snd-sample-event 90000000 :pan 231)
            (snd-sample-event 220000000 :stop))
    :rate 0))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
