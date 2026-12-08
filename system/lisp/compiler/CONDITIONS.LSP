; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Compile scopes through native callable thunks and keep their control in heap frames.
(defmacro handler-bind (bindings &rest body)
  (let ((entries nil))
    (dolist (binding bindings)
      (setq entries (cons (list 'list (list 'quote (car binding)) (nth 1 binding)) entries)))
    (list '%with-handler-bind (cons 'list (reverse entries)) (cons 'lambda (cons nil body)))))

(defun %condition-case-entries (clauses)
  (let ((entries nil))
    (dolist (clause clauses)
      (let ((params (nth 1 clause)) (body (cdr (cdr clause))))
        (if (null params) (setq params (list (gensym))))
        (setq entries (cons (list 'list (list 'quote (car clause))
                                  (cons 'lambda (cons params body))) entries))))
    (reverse entries)))

(defmacro handler-case (expression &rest clauses)
  (list '%with-handler-case (cons 'list (%condition-case-entries clauses))
        (list 'lambda nil expression)))

(defmacro restart-case (expression &rest clauses)
  (let ((entries nil))
    (dolist (clause clauses)
      (setq entries (cons (list 'list (list 'quote (car clause))
                                (cons 'lambda (cdr clause))) entries)))
    (list '%with-restarts (cons 'list (reverse entries)) (list 'lambda nil expression))))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
