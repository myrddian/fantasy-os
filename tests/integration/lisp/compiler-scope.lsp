; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

(defmacro cc-op (x) (list '+ x 1))

; Both macro expansions have to run before either definition can finish.
(defmacro cc-barrier (side)
  (if (eq side :peer)
      (progn
        (setq cc-ready t)
        (loop (when cc-release (return)) (%yield)))
      (progn
        (loop (when cc-ready (return)) (%yield))
        (setq cc-release t)))
  0)

(defun cc-build-peer ()
  (eval '(defun cc-peer (x)
           (flet ((cc-op (v) (+ 5 v)))
             (list (cc-barrier :peer) (cc-op x)
                   (labels ((cc-op (v) (if (= v 0) 10 (cc-op (1- v)))))
                     (funcall #'cc-op x)))))))

(defun cc-build-both ()
  (setq cc-ready nil cc-release nil)
  (let ((peer (%spawn #'cc-build-peer)))
    (eval '(defun cc-front (x) (list (cc-barrier :front) (cc-op x))))
    (%join peer)
    (list (cc-peer 2) (cc-front 2))))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
