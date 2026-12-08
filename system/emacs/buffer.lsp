; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

(defun em-install-buffer ()
  (defun em-min (a b) (if (< a b) a b))
  (defun em-max (a b) (if (> a b) a b))
  (defun em-text () (em-buffer-text *em-buf*))
  (defun em-size () (em-buffer-size *em-buf*))
  (defun em-point () (em-buffer-point *em-buf*))
  (defun em-goto (p)
    (setf (em-buffer-point *em-buf*) (em-max 0 (em-min p (em-size)))))
  (defun em-slice (s lo hi)
    (let ((out (make-string (- hi lo))))
      (copy-string-range out 0 s lo (- hi lo))))
  (defun em-bol (p)
    (let ((n (string-search *em-newline* (em-text) 0 p t)))
      (if n (1+ n) 0)))
  (defun em-eol (p)
    (or (string-search *em-newline* (em-text) p (em-size) nil)
        (em-size)))
  (defun em-vertical (direction)
    (let* ((p (em-point)) (start (em-bol p)) (end (em-eol p)))
      (unless *em-goal* (setq *em-goal* (- p start)))
      (let ((line (if (< direction 0) (em-bol (em-max 0 (1- start)))
                      (em-min (em-size) (1+ end)))))
        (em-goto (em-min (+ line *em-goal*) (em-eol line))))))

  ; After overwriting SLOT the next slot is the oldest possible record.
  ; Only text removed from the buffer counts against the character budget.
  (defun em-budget-history (steps slot removed overwritten)
    (let ((cost (+ (em-buffer-undo-chars *em-buf*)
                   (- (length removed) (length overwritten)))))
      (when (> cost *em-limit*)
        (dotimes (i 15)
          (setq slot (logand (1+ slot) 15))
          (let ((old (aref steps slot)))
            (when old
              (setq cost (- cost (length (aref old 0))))
              (setf (aref steps slot) nil)))
          (when (<= cost *em-limit*) (return nil))))
      (setf (em-buffer-undo-chars *em-buf*) cost)))

  ; One slot per em-replace, including a single step for an entire typeahead run.
  ; NIL in the removed-text field represents an insertion.
  (defun em-remember (lo hi insert)
    (let* ((steps (em-buffer-history *em-buf*)) (slot (em-buffer-undo-next *em-buf*))
           (old (aref steps slot)) (overwritten (and old (aref old 0)))
           (removed (unless (= lo hi) (em-slice (em-text) lo hi)))
           (step (vector removed lo (length insert) (em-point)
                         (em-buffer-mark *em-buf*) (em-buffer-revision *em-buf*))))
      (when (or removed overwritten) (em-budget-history steps slot removed overwritten))
      (setf (aref steps slot) step
            (em-buffer-undo-next *em-buf*) (logand (1+ slot) 15))))

  ; Bulk movement uses the runtime's overlapping Unicode string copy. Reserve space
  ; before changing the buffer and keep its saved disk contents immutable.
  (defun em-reserve (size)
    (let ((old (em-text)))
      (when (or (> size (length old)) (eq old (em-buffer-saved *em-buf*)))
        (let ((out (make-string (em-min *em-limit* (em-max size (+ (em-size) 256))))))
          (copy-string-range out 0 old 0 (em-size))
          (setf (em-buffer-text *em-buf*) out)))))

  (defun em-splice (lo hi insert)
    (let ((next (+ lo (length insert))) (tail (- (em-size) hi)))
      (em-invalidate lo hi insert)
      (copy-string-range (em-text) next (em-text) hi tail)
      (copy-string-range (em-text) lo insert 0 (length insert))
      (setf (em-buffer-size *em-buf*) (+ next tail)
            (em-buffer-point *em-buf*) next)))

  (defun em-replace (lo hi insert)
    (let* ((next (+ lo (length insert))) (size (+ next (- (em-size) hi)))
           (mark (em-buffer-mark *em-buf*)))
      (cond ((> size *em-limit*) (setq *em-message* "Buffer limit is 24576 characters"))
            ((or (/= lo hi) (> (length insert) 0))
             (em-reserve size)
             (em-remember lo hi insert)
             (em-splice lo hi insert)
             (when mark
               (setf (em-buffer-mark *em-buf*)
                     (cond ((<= mark lo) mark) ((<= mark hi) next) (t (+ next (- mark hi))))))
             (setf (em-buffer-revision *em-buf*) (incf *em-serial*))))))

  (defun em-undo ()
    (let* ((steps (em-buffer-history *em-buf*))
           (slot (logand (1- (em-buffer-undo-next *em-buf*)) 15))
           (step (aref steps slot)))
      (if (not step) (setq *em-message* "No further undo")
          (let ((removed (aref step 0)) (lo (aref step 1)))
            (em-splice lo (+ lo (aref step 2)) (or removed ""))
            (when removed
              (setf (em-buffer-undo-chars *em-buf*)
                    (- (em-buffer-undo-chars *em-buf*) (length removed))))
            (setf (aref steps slot) nil
                  (em-buffer-undo-next *em-buf*) slot
                  (em-buffer-revision *em-buf*) (aref step 5)
                  (em-buffer-mark *em-buf*) (aref step 4))
            (em-goto (aref step 3))
            (setq *em-message* "Undo")))))

  (defun em-mark ()
    (setf (em-buffer-mark *em-buf*) (em-point))
    (setq *em-message* "Mark set"))

  (defun em-region (cut)
    (let ((mark (em-buffer-mark *em-buf*)) (p (em-point)))
      (if mark
          (let ((lo (em-min p mark)) (hi (em-max p mark)))
            (setq *em-kill* (em-slice (em-text) lo hi))
            (if cut (em-replace lo hi "") (setq *em-message* "Region copied")))
          (setq *em-message* "Set mark with C-Space first"))))

  (defun em-kill-line ()
    (let* ((lo (em-point)) (eol (em-eol lo))
           (hi (if (= lo eol) (em-min (1+ lo) (em-size)) eol)))
      (when (> hi lo)
        (setq *em-kill* (em-slice (em-text) lo hi))
        (em-replace lo hi "")))))

(em-install-buffer)

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
