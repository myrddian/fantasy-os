(defun loop-read ()
  *loop-item*)

(defun list-effects (items)
  (dolist (item items)
    (incf *loop-effects*)))

(defun loop-list ()
  (let ((seen nil))
    (dolist (*loop-item* '(42) (list seen (loop-read)))
      (setq seen (loop-read)))))

(defun loop-count ()
  (let ((seen nil))
    (dotimes (*loop-item* 2 (list seen (loop-read)))
      (setq seen (loop-read)))))

(defun loop-return ()
  (list (dolist (*loop-item* '(42)) (return (loop-read)))
        (dotimes (*loop-item* 2)
          (when (= (loop-read) 1) (return (loop-read))))
        (loop-read)))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
