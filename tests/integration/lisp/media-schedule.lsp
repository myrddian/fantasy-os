; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Use the existing typed operations. The library chooses the timing backend.
(defparameter *media-schedule-effect* nil)

(defun media-schedule-effect (frequency)
  (let ((effect (media-schedule-start-effect frequency)))
    (snd-update)
    effect))

(defun media-schedule-open ()
  (snd-open)
  (setq *media-schedule-effect* (media-schedule-effect 35000))
  :armed)

(defun media-schedule-close ()
  (snd-close)
  (setq *media-schedule-effect* nil)
  :closed)

(defun media-schedule-reject-peer ()
  (handler-case (snd-cancel-effect *media-schedule-effect*)
    (device-error (condition) (aref (condition-fields condition) 1))))

(defun media-schedule-unwind ()
  (%control-catch :leave-schedule
    (lambda ()
      (snd-with-session
        (lambda ()
          (media-schedule-effect 42000)
          (%control-throw :leave-schedule (list :cancelled)))))))

(defun media-schedule-present ()
  (gfx-open :buffered-640 :text-overlay)
  (gfx-palette-set 40 65280)
  (gfx-fill 24 176 64 32 40)
  (media-schedule-flip)
  (gfx-palette-get 40))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
