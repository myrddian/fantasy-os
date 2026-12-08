; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Two parents compete on the same two generated floors. The four genes select
; which side to turn toward, whether to explore openings, avoid pits, and
; follow a visible relay/lift. Loading this file leaves BOT available to edit.
(defvar *rm-champion* 12)
(defvar *rm-breeding-state* 0)

(defun rm-gene (genome bit)
  (/= (logand genome (ash 1 bit)) 0))

(defun rm-steer (genome)
  (let* ((turn (if (rm-gene genome 0) :left :right))
         (other (if (eq turn :left) :right :left))
         (ahead (scan 1 :ahead))
         (flank (scan 1 turn))
         (pit (rm-gene genome 2))
         (seek (rm-gene genome 3)))
    (cond ((and seek (eq ahead (target))) :forward)
          ((and seek (eq flank (target))) turn)
          ((and seek (eq (scan 1 other) (target))) other)
          ((or (eq ahead :wall) (and pit (eq ahead :pit)))
           (if (or (eq flank :wall) (and pit (eq flank :pit))) other turn))
          ((and (rm-gene genome 1) (not (eq *rm-last* :turn))
                (not (eq flank :wall)) (not (and pit (eq flank :pit)))) turn)
          (t :forward))))

(defun evolved-bot () (rm-steer *rm-champion*))

(defun rm-draw-gene (limit)
  (setq *rm-breeding-state* (mod (+ (* 61 *rm-breeding-state*) 13849) 65521))
  (mod (truncate *rm-breeding-state* 16) limit))

(defun rm-genome-score (genome seed turns)
  (let ((policy (lambda () (rm-steer genome))))
    (+ (fitness seed 3 turns policy)
       (fitness (logxor seed 313) 4 turns policy))))

(defun evolve (&optional (seed 81) (rounds 2) (turns 10))
  (unless (and (>= seed 0) (>= rounds 0) (> turns 0))
    (error "Use a nonnegative seed and generation count, and a positive turn limit"))
  (let* ((*rm-breeding-state* (mod seed 65521))
         (best (rm-draw-gene 16))
         (mate (logxor best 15))
         (high (rm-genome-score best seed turns))
         (second (rm-genome-score mate seed turns)))
    (when (> second high)
      (let ((parent best) (score high))
        (setq best mate mate parent high second second score)))
    (dotimes (i rounds)
      (let* ((mask (rm-draw-gene 16))
             (cross (logior (logand best mask) (logand mate (logxor mask 15))))
             (child (logxor cross (ash 1 (rm-draw-gene 4))))
             (score (rm-genome-score child seed turns)))
        (cond ((> score high) (setq mate best second high best child high score))
              ((and (/= child best) (>= score second)) (setq mate child second score)))))
    (setq *rm-champion* best)
    (list :genome best :fitness high)))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
