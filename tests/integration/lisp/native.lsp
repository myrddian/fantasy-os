; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

(defun native-probe (x)
  (let ((total 0))
    (dotimes (i x total)
      (if (< i 3) (setq total (+ total i))
          (setq total (+ total 13))))))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
