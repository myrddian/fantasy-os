; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Leave a recognizable buffered frame visible until the caller closes the session.
(defun media-gfx-draw ()
  (gfx-open :buffered-640 :text-overlay)
  (gfx-palette-set 40 16711680)
  (gfx-palette-set 41 65280)
  (gfx-palette-set 42 255)
  (gfx-palette-set 43 16777215)
  (gfx-clip 24 176 48 32)
  (gfx-fill 20 176 44 24 40)
  (gfx-line 26 184 31 184 41)
  (gfx-rect 30 187 4 4 42)
  (gfx-pixel 35 189 43)
  (let ((bitmap (gfx-make-bitmap 2 2)) (bytes (make-byte-vector 8)))
    (%control-protect
      (lambda ()
        (%byte-set bytes 2 41)
        (%byte-set bytes 3 42)
        (%byte-set bytes 5 43)
        (%byte-set bytes 6 0)
        (gfx-upload-bitmap bitmap bytes 3 2 5)
        (gfx-blit bitmap 0 0 40 184 2 2 nil 0))
      (lambda () (gfx-free-bitmap bitmap))))
  (gfx-present)
  (gfx-palette-get 41))

(defun media-gfx-peer-rejected ()
  (handler-case (gfx-pixel 26 184 42)
    (device-error (condition)
      (aref (condition-fields condition) 1))))

(defun media-gfx-cleanup ()
  (handler-case
      (gfx-with-session
        (lambda () (error (make-condition 'control-error :report "Close graphics")))
        :buffered-640 :text-overlay)
    (control-error () 42)))

(defun media-gfx-reopen ()
  (gfx-with-session
    (lambda ()
      (let ((bitmap (gfx-make-bitmap 1 1)) (bytes (make-byte-vector 1)))
        (%control-protect
          (lambda ()
            (%byte-set bytes 0 41)
            (gfx-upload-bitmap bitmap bytes 1)
            (gfx-blit bitmap 0 0 28 180 1 1))
          (lambda () (gfx-free-bitmap bitmap))))
      (gfx-present)
      (gfx-wait-frame)
      42)
    :buffered-640 :text-overlay))

(defun media-gfx-bad-upload ()
  (gfx-with-session
    (lambda ()
      (let ((bitmap (gfx-make-bitmap 2 2)) (bytes (make-byte-vector 4)))
        (%control-protect
          (lambda ()
            (handler-case
                (gfx-upload-bitmap bitmap bytes 2 1 4)
              (type-error () :bad-slice)))
          (lambda () (gfx-free-bitmap bitmap)))))
    :buffered-640 :text-overlay))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
