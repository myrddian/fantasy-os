(defstruct item (a 5) b)
(defmethod score ((x item)) (item-a x))
(defmethod score (x) 17)

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
