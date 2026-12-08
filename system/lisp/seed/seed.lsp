; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; The seed fixture emits native LIT and ADD words for a restricted constant tree.
; The compiler can replace this exploratory pass once module emission is available.
(defparameter *seed-bias* 0)

(defmacro seed-plus (left right)
  `(+ ,left ,right))

(defun seed-emit-tree (node)
  (if (numberp node)
      (list #x01 node)
      (let ((left (seed-emit-tree (nth 1 node)))
            (right (seed-emit-tree (nth 2 node))))
        (append left right (list #x05)))))

(defun seed-probe (node &optional (offset *seed-bias* offset-p)
                        &rest keys &key (limit 16 limit-p))
  (let* ((words (seed-emit-tree node))
         (out (make-array limit))
         (i 0))
    (dolist (word words)
      (%vector-set out i word)
      (setq i (1+ i)))
    (list (aref out 0) (aref out (- i 1))
          (seed-plus (aref out 1) offset)
          offset-p (length keys) limit-p)))

(defun seed-order (value)
  (let* ((next (1+ value))
         (acc next))
    (dotimes (i 3 acc)
      (setq acc (+ acc i)))))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
