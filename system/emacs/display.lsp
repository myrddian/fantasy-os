; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

(defun em-install-display ()
  (defun em-invalidate (lo hi insert)
    (if (and (eq *em-screen-buffer* *em-buf*) (not (eq *em-redraw* :all))
             (>= lo *em-screen-line*) (<= hi *em-screen-end*)
             (not (string-search *em-newline* insert 0 (length insert) nil)))
        (setq *em-redraw* :line *em-screen-end* (+ *em-screen-end* (- (+ lo (length insert)) hi)))
        (setq *em-redraw* :all)))

  (defun em-reset-screen ()
    (setq *em-redraw* :all *em-size* (console-size) *em-painted* 0 *em-left* 0)
    (setq *em-rows* (make-array (cdr *em-size*))
          *em-line-lengths* (make-array (cdr *em-size*)))
    (console-clear))

  (defun em-row (y text attr)
    (unless (equal text (aref *em-rows* y))
      (console-row y text attr (aref *em-rows* y))
      (setf (aref *em-rows* y) text)))

  (defun em-echo (text prompt)
    (let* ((y (1- (cdr *em-size*))) (w (car *em-size*))
           (left (if prompt (em-max 0 (- (1+ (length text)) w)) 0)))
      (em-row y (if (= (length text) 0) "" (em-slice text left (em-min (length text) (+ left w)))) 7)
      (when prompt (console-cursor (- (length text) left) y))))

  (defun em-tab-stop (col) (+ col (- 8 (mod col 8))))

  (defun em-column (start end)
    (let ((at start) (col 0))
      (loop
        (let ((tab (string-search *em-tab-char* (em-text) at end nil)))
          (unless tab (return (+ col (- end at))))
          (setq col (em-tab-stop (+ col (- tab at))) at (1+ tab))))))

  (defun em-line-view (start end left width)
    (let ((at start) (col 0) (right (+ left width))
          (tab (string-search *em-tab-char* (em-text) start end nil)))
      (if (not tab)
          (em-slice (em-text) (em-min end (+ start left)) (em-min end (+ start right)))
          (let ((out (make-string width)))
            (fill-string-range out 0 #\Space width)
            (loop
              (let* ((stop (or tab end)) (next (+ col (- stop at)))
                     (lo (em-max left col)) (hi (em-min right next)))
                (when (< lo hi)
                  (copy-string-range out (- lo left) (em-text) (+ at (- lo col)) (- hi lo)))
                (when (or (not tab) (>= next right)) (return out))
                (setq col (em-tab-stop next) at (1+ tab))
                (setq tab (string-search *em-tab-char* (em-text) at end nil))))))))

  (defun em-mode-line (row col)
    (em-row row (format nil "~A EMACS  ~A   Col ~D" (if (em-dirty *em-buf*) "**" "--")
                        (em-buffer-name *em-buf*) col) 112))

  (defun em-draw-full ()
    (let* ((p (em-point)) (n (em-size)) (line (em-bol p))
           (col (em-column line p)) (w (car *em-size*)) (h (- (cdr *em-size*) 2))
           (top (em-bol (em-min (em-buffer-top *em-buf*) n))) (row 0))
      (when (> h 0)
        (when (> top line) (setq top line))
        (let ((at line))
          (loop
            (when (or (<= at top) (= row (1- h))) (return nil))
            (setq at (em-bol (1- at)) row (1+ row)))
          (setq top at))
        (setf (em-buffer-top *em-buf*) top)
        (when (or (< col *em-left*) (>= col (+ *em-left* w)))
          (setq *em-left* (* w (truncate col w))))
        (let ((at top) (y 0))
          (loop
            (let ((end (em-eol at)))
              (setf (aref *em-line-lengths* y) (- end at))
              (em-row y (em-line-view at end *em-left* w) 7)
              (incf y)
              (when (or (= end n) (= y h)) (return nil))
              (setq at (1+ end))))
          (dotimes (i (em-max 0 (- *em-painted* y))) (em-row (+ y i) "" 7))
          (setq *em-painted* y))
        (setq *em-screen-buffer* *em-buf* *em-screen-row* row
              *em-screen-line* line *em-screen-end* (em-eol p) *em-redraw* nil)
        (em-mode-line h col))
      (em-echo *em-message* nil)
      (when (> h 0) (console-cursor (- col *em-left*) row))))

  (defun em-paint-line (width)
    (em-row *em-screen-row* (em-line-view *em-screen-line* *em-screen-end* *em-left* width) 7)
    (setq *em-redraw* nil))

  ; A row's length is independent of edits to earlier rows. Start at the
  ; last cursor row, so next/previous line each cross just one boundary.
  (defun em-follow-point (p width)
    (let ((row *em-screen-row*) (start *em-screen-line*) (end *em-screen-end*))
      (setf (aref *em-line-lengths* row) (- end start))
      (when *em-redraw* (em-paint-line width))
      (loop
        (cond ((< p start)
               (when (= row 0) (return nil))
               (setq row (1- row) end (1- start)
                     start (- end (aref *em-line-lengths* row))))
              ((> p end)
               (when (>= (1+ row) *em-painted*) (return nil))
               (setq row (1+ row) start (1+ end)
                     end (+ start (aref *em-line-lengths* row))))
              (t (setq *em-screen-row* row *em-screen-line* start *em-screen-end* end)
                 (return t))))))

  (defun em-draw ()
    (let ((p (em-point)) (w (car *em-size*)) (h (- (cdr *em-size*) 2)))
      (if (and (> h 0) (not (eq *em-redraw* :all)) (eq *em-screen-buffer* *em-buf*)
               (or (and (>= p *em-screen-line*) (<= p *em-screen-end*))
                   (em-follow-point p w)))
          (let ((col (em-column *em-screen-line* p)))
            (if (or (< col *em-left*) (>= col (+ *em-left* w))) (em-draw-full)
                (progn
                  (when *em-redraw* (em-paint-line w))
                  (em-mode-line h col)
                  (em-echo *em-message* nil)
                  (console-cursor (- col *em-left*) *em-screen-row*))))
          (em-draw-full)))))

(em-install-display)

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
