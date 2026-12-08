; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

(defun media-clip-events ()
  (let* ((events (make-array 69))
         (edge 75000000)
         (volume (snd-sample-event edge :volume 12)))
    (dotimes (index 64)
      (%vector-set events index volume))
    (%vector-set events 64 (snd-sample-event edge :rate 0))
    (%vector-set events 65 (snd-sample-event edge :volume 192))
    (%vector-set events 66 (snd-sample-event edge :pan 220))
    (%vector-set events 67 (snd-sample-event edge :retrigger))
    (%vector-set events 68 (snd-sample-event 220000000 :stop))
    events))

(defun media-clip-arm ()
  (let* ((pcm (make-byte-vector 8))
         (events (media-clip-events)))
    (dotimes (index 8)
      (%byte-set pcm index 112))
    (let* ((sample (snd-upload-pcm pcm))
           (origin (device-call :snd-time))
           (clip (snd-queue-sample-clip sample 8 events :origin origin)))
      (snd-update)
      (vector sample clip))))

(defun media-clip-guards ()
  (let* ((sample (snd-upload-pcm (make-byte-vector 8)))
         (shape (handler-case (snd-queue-sample-clip sample 8 (vector (vector 1 2)))
                  (type-error () :shape)))
         (schedule (handler-case
                       (snd-queue-sample-clip sample 8 (vector (snd-sample-event 500000 :pan 128)))
                     (device-error () :schedule)))
         (handle (handler-case (snd-cancel-sample-clip sample)
                   (type-error () :handle)))
         (clip (snd-queue-sample-clip sample 8 (vector (snd-sample-event 500000 :stop)))))
    (snd-cancel-sample-clip clip)
    (let ((retired (handler-case (snd-cancel-sample-clip clip)
                     (type-error () :retired))))
      (snd-free-sample sample)
      (list shape schedule handle retired))))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
