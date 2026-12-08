; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

(defun active ()
  (setq entered t)
  (loop
    (when released (return 33))
    (%sleep 1)))

(defun late ()
  (active))

(defun counter (n)
  (lambda (step) (incf n step)))

(defun cleanup ()
  (let ((ran 0))
    (multiple-value-bind (a b)
        (catch :out
          (unwind-protect (throw :out (values 6 7)) (incf ran)))
      (list a b ran))))

(defun lexical-go ()
  (let ((n 0))
    (tagbody again (incf n) (if (< n 3) (go again)))
    n))

(defun read-special ()
  (declare (special local-dynamic))
  local-dynamic)

(defun call-special (local-dynamic)
  (declare (special local-dynamic))
  (let* ((local-dynamic (1+ local-dynamic))
         (read-back (read-special)))
    (declare (special local-dynamic))
    read-back))

(defun qq-test (a)
  `(4 ,a ,@(list 6 7) . 8))


(defun local-fn ()
  (labels ((sum (n)
             (if (= n 0) 0 (+ n (sum (- n 1))))))
    (let ((outer #'sum))
      (flet ((sum () 21))
        (+ (sum) (funcall outer 6))))))

(defun data-ops ()
  (let ((table (make-hash-table :test 'equal)) (scalars "é🙂"))
    (setf (gethash (list 1 "é") table) nil)
    (append (list (length scalars) (char-code (char scalars 1)))
            (multiple-value-list (gethash (list 1 "é") table)))))


(defun installer (a)
  (defvar *published* (/ 1 0))
  (defparameter *published* a "change the global value")
  (defun installed (x)
    (funcall (lambda () (return-from installed (+ a x))))
    0)
  (defmacro published ()
    (return-from published (list 'quote a))))

(defun function-block ()
  (flet ((local () (return-from local 42) 0))
    (return-from function-block (local)))
  0)

(defun escaped-block ()
  (lambda () (return-from escaped-block 1)))


(defun macro-shadow ()
  (flet ((and (x y) (+ x y))) (and 20 22)))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
