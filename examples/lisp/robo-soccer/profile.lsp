; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Fixed population and deterministic synthetic fitness isolate the trainer's Lisp work.
(defparameter *rs-probe-pop*
  (vector (vector 'chase 6 0 1 'initial)
          (vector '(aligned kick guard) 4 -2 3 'initial)
          (vector '(near-sidewall kick intercept) 14 4 3 'mutation)
          (vector '(ball-up (crowded wait (ball-up chase line-up)) chase) 8 -2 7 'immigrant)
          (vector 'line-up 6 0 1 'initial)
          (vector '(ball-near chase kick) 10 2 3 'initial)
          (vector '(behind-ball wing-up wing-down) 4 -2 3 'initial)
          (vector 'intercept 8 2 1 'initial)))
(defun rs-evaluate (tree) (vector (mz-nodes tree) 0))
(defun rs-cache-probe ()
  (setq *rs-rng* 103)
  ; Keep the driver interpreted when the benchmark enables native compilation.
  (let* ((first (rs-breed *rs-probe-pop*))
         (second (rs-breed *rs-probe-pop*)))
    (list *rs-rng* (list first second))))
(setq *rs-cache* (make-hash-table :test 'equal))
(rs-cache-probe)

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
