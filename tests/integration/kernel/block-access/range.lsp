; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

(defun range-probe ()
  (let ((bytes (make-byte-vector 80))
        (text "0123456789")
        (objects (vector (cons 7 8) nil nil nil)))
    (fill-byte-vector-range bytes 1 19 65)
    (copy-byte-vector-range bytes 3 bytes 1 65)
    (fill-string-range text 1 #\é 2)
    (copy-string-range text 3 text 1 5)
    (copy-vector-range objects 1 objects 0 3)
    (fill-vector-range objects 2 (cons 9 10) 2)
    (list (byte-ref bytes 0) (byte-ref bytes 67) (byte-ref bytes 68)
          (char-code (char text 3)) (char-code (char text 7))
          (car (aref objects 1)) (car (aref objects 3)))))

; A 16 x 8 surface and a 4 x 3 tile, byte vectors read as 2D byte arrays. The keyed copy skips
; the tile's 0, and the last copy overlaps itself in one vector, so it runs backward as memmove.
(defun rect-probe ()
  (let ((surface (make-byte-vector 128))
        (tile (make-byte-vector 12)))
    (fill-byte-vector-range surface 0 1 128)
    (fill-byte-vector-range tile 0 7 12)
    (fill-byte-vector-range tile 5 0 1)
    (fill-byte-rect surface 17 16 9 5 2)
    (copy-byte-rect surface 34 16 tile 0 4 4 3 0)
    (copy-byte-rect surface 40 16 tile 0 4 4 3)
    (copy-byte-rect surface 18 16 surface 17 16 5 2)
    (fill-byte-rect surface 0 16 5 0 8)
    (copy-byte-rect surface 0 16 tile 0 4 4 0)
    (list (byte-ref surface 16) (byte-ref surface 17) (byte-ref surface 22)
          (byte-ref surface 23) (byte-ref surface 34) (byte-ref surface 35)
          (byte-ref surface 51) (byte-ref surface 57) (byte-ref surface 73)
          (byte-ref surface 74))))

(defun rect-stride-error ()
  (copy-byte-rect (make-byte-vector 8) 0 2 (make-byte-vector 8) 0 4 4 2))

(defun rect-bounds-error ()
  (fill-byte-rect (make-byte-vector 8) 0 4 1 4 3))

(defun rect-overlap-error ()
  (let ((v (make-byte-vector 64)))
    (copy-byte-rect v 1 8 v 0 9 4 4)))

; Byte-vector copies and fills against a byte loop, around the libc crossovers (16 bytes for an
; overlapping copy, 24 for a fill, 40 for a copy). The start pairs cover offsets 0-3 on both
; sides, aligned and misaligned. Layout 0 copies between two vectors, 1 within one vector to a
; lower start and 2 to a higher one. The bootstrap interpreter takes some 250,000 clocks a loop
; step, so only each copied window and the bytes either side of it are compared.
(defun pattern-bytes ()
  (let ((v (make-byte-vector 64)))
    (dotimes (j 64 v)
      (%byte-set v j (mod (+ (* j 29) 7) 251)))))

; Whether bytes [d, d + n) of v equal bytes [s, s + n) of want, and the bytes either side of
; them are still before and after.
(defun window-ok (v d n want s before after)
  (let ((ok (and (= (byte-ref v (+ d n)) after)
                 (or (= d 0) (= (byte-ref v (- d 1)) before)))))
    (dotimes (i n ok)
      (unless (= (byte-ref v (+ d i)) (byte-ref want (+ s i)))
        (setq ok nil)))))

(defun copy-case (pattern layout n d s)
  (let ((v (make-byte-vector 64)))
    (if (= layout 0)
        (progn
          (copy-byte-vector-range v d pattern s n)
          (window-ok v d n pattern s 0 0))
        (progn
          (copy-byte-vector-range v 0 pattern 0 64)
          (if (= layout 1)
              (setq s (+ s 4))
              (setq d (+ d 4)))
          (copy-byte-vector-range v d v s n)
          (window-ok v d n pattern s (if (= d 0) 0 (byte-ref pattern (- d 1)))
                     (byte-ref pattern (+ d n)))))))

(defun fill-case (fill n d)
  (let ((v (make-byte-vector 64)))
    (%byte-set v (+ d n) 9)
    (fill-byte-vector-range v d 165 n)
    (window-ok v d n fill 0 0 9)))

(defun fill-bytes ()
  (let ((v (make-byte-vector 64)))
    (dotimes (j 64 v)
      (%byte-set v j 165))))

; A few cases for make test: the word path between two vectors and backward within one, and the
; byte path for misaligned ends.
(defun range-smoke ()
  (let ((pattern (pattern-bytes)) (fill (fill-bytes)))
    (list (copy-case pattern 0 40 0 0) (copy-case pattern 0 41 1 2)
          (copy-case pattern 1 41 3 3) (copy-case pattern 2 16 0 0)
          (fill-case fill 24 1) (fill-case fill 41 3))))

; Every case, for make test-slow: each one takes the interpreter over 10 million clocks.
(defun copy-check ()
  (let ((pattern (pattern-bytes)) (cases 0) (failures nil))
    (dolist (n '(15 16 39 40 41) (list cases failures))
      (dotimes (layout 3)
        (dolist (starts '((0 0) (3 3) (1 2) (2 1)))
          (setq cases (1+ cases))
          (unless (copy-case pattern layout n (car starts) (car (cdr starts)))
            (setq failures (cons (list layout n starts) failures))))))))

(defun fill-check ()
  (let ((fill (fill-bytes)) (cases 0) (failures nil))
    (dolist (n '(15 16 23 24 25 39 40 41) (list cases failures))
      (dotimes (d 4)
        (setq cases (1+ cases))
        (unless (fill-case fill n d)
          (setq failures (cons (list n d) failures)))))))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
