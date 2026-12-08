(defun profile-lisp (n)
  (let ((items nil) (sum 0))
    (dotimes (i n)
      (setq items (cons i items)))
    (dolist (item items sum)
      (setq sum (+ sum item)))))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
