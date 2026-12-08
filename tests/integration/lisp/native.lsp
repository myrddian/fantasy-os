(defun native-probe (x)
  (let ((total 0))
    (dotimes (i x total)
      (if (< i 3) (setq total (+ total i))
          (setq total (+ total 13))))))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
