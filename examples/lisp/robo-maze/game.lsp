; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; All mutable game state lives in the system Lisp world.
; Run slots: seed, floor, cell, heading (NESW), next flag, ticks, reboots, board.
(defparameter *factory* nil)
(defparameter *terrain* #(:deck :wall :pit :gear :north :east :south :west :relay :lift))
(defparameter *rm-probe* 250)
(defparameter *events* #(:step :turn :bump :belt :gear :reboot :relay :lift :wait))
(defparameter *offsets* #(-20 1 20 -1))
(defparameter *rm-last* :ready)
(defparameter *rm-command* :idle)

(defun rm-floor (seed depth)
  (vector seed depth 42 1 1 0 0 (%rm-map seed depth)))

(defun new-run (seed &optional (depth 1))
  (setq *factory* (rm-floor seed depth) *rm-last* :ready *rm-command* :idle *rm-probe* 250)
  (status))

; Restart the board carried in the world, including a floor from an older save.
(defun rm-restart-floor ()
  (let ((run *factory*))
    (setq *factory* (vector (aref run 0) (aref run 1) 42 1 1 0 0 (aref run 7))
          *rm-last* :ready *rm-command* :idle *rm-probe* 250)))

(defun status ()
  (list :seed (aref *factory* 0) :floor (aref *factory* 1)
        :cell (aref *factory* 2) :heading (aref *factory* 3)
        :target (aref *factory* 4) :ticks (aref *factory* 5)
        :reboots (aref *factory* 6) :event *rm-last* :action *rm-command*))

(defun rm-tile (cell)
  (byte-ref (aref *factory* 7) cell))

(defun rm-scan-offsets (forward right)
  (unless (and (>= forward -2) (<= forward 2) (>= right -2) (<= right 2))
    (error "The scanner reaches two squares in each direction"))
  (let* ((face (aref *factory* 3)) (pos (aref *factory* 2))
         (x (+ (mod pos 20) (cond ((= face 0) right) ((= face 1) forward)
                                  ((= face 2) (- 0 right)) (t (- 0 forward)))))
         (y (+ (truncate pos 20) (cond ((= face 0) (- 0 forward)) ((= face 1) right)
                                       ((= face 2) forward) (t (- 0 right))))))
    (let ((tile (if (or (< x 0) (>= x 20) (< y 0) (>= y 15)) 1
                    (rm-tile (+ x (* 20 y))))))
      (setq *rm-probe* (+ (* (+ forward 2) 50) (* (+ right 2) 10) tile))
      (aref *terrain* tile))))

(defun rm-scan-direction (distance direction)
  (unless (or (eq distance 0) (eq distance 1) (eq distance 2))
    (error "Choose a scan distance of 0, 1 or 2"))
  (cond ((or (eq direction :ahead) (eq direction :forward)) 0)
        ((eq direction :right) 1)
        ((eq direction :back) 2)
        ((eq direction :left) 3)
        ((and (eq direction :centre) (eq distance 0)) 0)
        (t (error "Try :ahead, :back, :left, :right, or (scan 0 :centre)"))))

(defun scan (distance direction &optional (extra nil extra-p) extra-direction)
  (cond ((and (numberp direction) (not extra-p))
         (rm-scan-offsets distance direction))
        (t (let* ((dir (rm-scan-direction distance direction))
                  (forward (* distance (aref #(1 0 -1 0) dir)))
                  (right (* distance (aref #(0 1 0 -1) dir))))
             (when extra-p
               (let ((next (rm-scan-direction extra extra-direction)))
                 (setq forward (+ forward (* extra (aref #(1 0 -1 0) next)))
                       right (+ right (* extra (aref #(0 1 0 -1) next))))))
             (rm-scan-offsets forward right)))))

(defun heading () (aref *factory* 3))
(defun target () (if (= (aref *factory* 4) 1) :relay :lift))

(defun rm-walk (direction)
  (let ((next (+ (aref *factory* 2) (aref *offsets* direction))))
    (unless (= (rm-tile next) 1)
      (%vector-set *factory* 2 next)
      t)))

(defun rm-turn (action)
  (let ((face (heading)))
    (cond ((or (eq action :left) (eq action :right))
           (%vector-set *factory* 3 (mod (+ face (if (eq action :left) 3 1)) 4))
           1)
          ((eq action :wait) 8)
          ((eq action :forward) (if (rm-walk face) 0 2))
          ((eq action :back) (if (rm-walk (mod (+ face 2) 4)) 0 2))
          (t (error "BOT must return :FORWARD, :BACK, :LEFT, :RIGHT or :WAIT")))))

(defun rm-resolve (action)
  (let* ((event (rm-turn action)) (tile (rm-tile (aref *factory* 2))))
    (when (and (>= tile 4) (<= tile 7))
      (rm-walk (- tile 4))
      (setq tile (rm-tile (aref *factory* 2)) event 3))
    (%vector-set *factory* 5 (1+ (aref *factory* 5)))
    (cond ((= tile 2)
           (%vector-set *factory* 2 42)
           (%vector-set *factory* 3 1)
           (%vector-set *factory* 6 (1+ (aref *factory* 6)))
           5)
          ((= tile 3)
           (%vector-set *factory* 3 (mod (1+ (heading)) 4))
           4)
          ((and (= tile 8) (= (aref *factory* 4) 1))
           (%vector-set *factory* 4 2)
           6)
          ((and (= tile 9) (= (aref *factory* 4) 2))
           (let ((next (rm-floor (aref *factory* 0) (1+ (aref *factory* 1)))))
             (%vector-set next 5 (aref *factory* 5))
             (%vector-set next 6 (aref *factory* 6))
             (setq *factory* next))
           7)
          (t event))))

(defun rm-call-bot ()
  (handler-case (cons t (bot))
    (error (fault) (cons nil (condition-report fault)))))

(defun rm-commit (action)
  (let ((event (rm-resolve action)))
    (setq *rm-last* (aref *events* event) *rm-command* action)
    event))

(defun rm-tick (policy)
  (setq *rm-probe* 250)
  (let ((action (funcall policy)))
    (list action (rm-commit action))))

(defun step-bot (&optional (policy 'bot))
  (rm-tick policy)
  (status))

(defun trial (seed depth turns policy)
  (let ((*factory* (rm-floor seed depth)) (*rm-last* :ready) (*rm-command* :idle) (*rm-probe* 250))
    (dotimes (i turns) (rm-tick policy))
    (status)))

(defun fitness (seed depth turns policy)
  (let ((*factory* (rm-floor seed depth)) (*rm-last* :ready) (*rm-command* :idle) (*rm-probe* 250)
        (visited (make-byte-vector 300)) (coverage 0))
    (dotimes (i turns)
      (let ((result (rm-tick policy)))
        (when (= (nth 1 result) 7) (setq visited (make-byte-vector 300)))
        (let ((cell (aref *factory* 2)))
          (when (= (byte-ref visited cell) 0)
            (%byte-set visited cell 1)
            (setq coverage (1+ coverage))))))
    (+ (* 1000 (- (aref *factory* 1) depth)) (* 400 (1- (aref *factory* 4)))
       coverage (- 0 (* 5 (aref *factory* 6))))))

(defvar *rm-start-seed* 81)
(new-run *rm-start-seed*)

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
