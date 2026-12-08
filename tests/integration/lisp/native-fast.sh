# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

# Regression forms for calls from the packaged native compiler. Each fits a console line.
check_form '(defun pred (x y) (if (< x y) (if (eq x y) 0 1) 2))' 'PRED'
check_form '(list (pred -536870912 536870911) (pred 4 4))' '(1 2)'
check_form '(defun signed (x y) (list (if (>= x y) 1 0) (if (<= x y) 1 0)))' 'SIGNED'
check_form '(list (signed -4 -3) (signed 3 3) (signed 4 3))' '((0 1) (1 1) (1 0))'
check_form '(flet ((< (x y) t)) (if (< 3 2) 1 0))' '1'
check_form "(handler-case (pred 'a 2) (type-error (c) 77))" '77'
check_form "(handler-case (nth 0 '(1 . 2)) (type-error (c) 78))" '78'
check_form '(defvar *cycle* (list 1))' '*CYCLE*'
check_form '(progn (rplacd *cycle* *cycle*) 1)' '1'
check_form '(handler-case (length *cycle*) (type-error (c) 79))' '79'
check_form "(list (nth 1 '(a b)) (nth 8 '(a b)) (nth 0 nil))" '(B NIL NIL)'
check_form "(handler-case (nth -1 '(a b)) (error (c) 82))" '82'
check_form '(defun reader (x) (car x))' 'READER'
check_form "(reader '(7))" '7'
check_form '(defun car (x) 81)' 'CAR'
check_form "(reader '(7))" '81'

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
