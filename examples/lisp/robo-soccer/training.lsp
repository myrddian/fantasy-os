; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Maze GP supplies the seeded RNG and immutable preorder tree operations.
(defparameter *rs-actions* '(wait chase line-up kick guard intercept wing-up wing-down))
(defparameter *rs-sensors*
  '(ball-near behind-ball danger ball-ahead aligned crowded near-sidewall ball-up racing-home))
(defparameter *rs-opponents* '("Chaser" "Keeper" "Shooter"))
(defparameter *rs-generation* 0)
(defparameter *rs-population* nil)
(defparameter *rs-cache* nil)
(defparameter *rs-history* nil)
(defparameter *rs-seed* 103)
(defparameter *rs-rng* 103)
(defparameter *rs-graphics* nil)

(defun rs-random (limit)
  (let ((*mz-rng* *rs-rng*))
    (let ((value (mz-random limit)))
      (setq *rs-rng* *mz-rng*)
      value)))

(defun rs-grow (depth)
  (if (or (= depth 0) (= (rs-random 5) 0))
      (nth (rs-random (length *rs-actions*)) *rs-actions*)
      (list (nth (rs-random (length *rs-sensors*)) *rs-sensors*)
            (rs-grow (1- depth)) (rs-grow (1- depth)))))

(defun rs-cancelled ()
  (and *rs-graphics* (%soccer-screen 'cancelled)))

(defun rs-evaluate (tree)
  (let ((points 0) (difference 0))
    (dotimes (style 3)
      (unless (rs-cancelled)
        (let ((result (%soccer-eval tree (+ *rs-seed* (* 149 style)) style)))
          (setq points (+ points (* 3 (aref result 0)) (aref result 1))
                difference (+ difference (aref result 3))))))
    (vector points difference)))

(defun rs-candidate (tree origin)
  (let ((fitness (gethash tree *rs-cache*)))
    (unless fitness
      (setq fitness (rs-evaluate tree))
      (unless (rs-cancelled) (%hash-set tree *rs-cache* fitness)))
    (unless (rs-cancelled)
      (vector tree (aref fitness 0) (aref fitness 1) (mz-nodes tree) origin))))

(defun rs-better (a b)
  (or (> (aref a 1) (aref b 1))
      (and (= (aref a 1) (aref b 1))
           (or (> (aref a 2) (aref b 2))
               (and (= (aref a 2) (aref b 2)) (< (aref a 3) (aref b 3)))))))

(defun rs-tournament (population)
  (let* ((size (length population)) (best (aref population (rs-random size))))
    (dotimes (i 2 best)
      (let ((candidate (aref population (rs-random size))))
        (when (rs-better candidate best) (setq best candidate))))))

(defun rs-breed (population)
  (let* ((parent (rs-tournament population))
         (tree (aref parent 0))
         (point (rs-random (aref parent 3)))
         (kind (rs-random 100)))
    (if (< kind 12)
        (rs-candidate (rs-grow (1+ (rs-random 3))) 'immigrant)
        (let* ((donor (if (< kind 70) (rs-tournament population) nil))
               (branch (if donor
                           (mz-subtree (aref donor 0) (rs-random (aref donor 3)))
                           (rs-grow (rs-random 3))))
               (child (mz-graft tree point branch)))
          (if (> (mz-depth child) 4)
              parent
              (rs-candidate child (if donor 'crossover 'mutation)))))))

(defun rs-draw-generation (best)
  (%soccer-screen 'generation *rs-generation* (aref best 1) (aref best 2)
                  (aref best 3) (format nil "~S" (aref best 0))))

(defun rs-preview ()
  (when (and *rs-graphics* *rs-history* (%soccer-screen 'preview))
    (rs-duel)
    (rs-draw-generation (car *rs-history*))))

(defun rs-report ()
  (let ((best (aref *rs-population* 0)) (size (length *rs-population*)))
    (dotimes (i size)
      (let ((candidate (aref *rs-population* i)))
        (when (rs-better candidate best) (setq best candidate))))
    (setq *rs-history* (cons best *rs-history*))
    (format t "RS G~D pts=~D/18 gd=~D nodes=~D ~A~%" *rs-generation*
            (aref best 1) (aref best 2) (aref best 3) (aref best 4))
    (format t "RS PROGRAM ~S~%" (aref best 0))
    (when *rs-graphics*
      (rs-draw-generation best)
      (rs-preview))
    best))

(defun rs-progress (generation done size)
  (when *rs-graphics*
    (rs-preview)
    (unless (rs-cancelled)
      (%soccer-screen 'progress generation done size))))

(defun rs-check-parameters (seed size)
  (unless (and (numberp seed) (<= 0 seed) (<= seed 900000)
               (numberp size) (<= 4 size) (<= size 64))
    (error "Use a seed from 0 to 900000 and a population from 4 to 64")))

(defun rs-start (&optional (seed 103) (size 8))
  (rs-check-parameters seed size)
  (setq *rs-seed* seed *rs-rng* seed *rs-generation* 0 *rs-history* nil
        *rs-cache* (make-hash-table :test 'equal) *rs-population* nil)
  (format t "RS 1v1 seed=~D population=~D six paired training matches per tree~%" seed size)
  (let ((population (make-array size)))
    (rs-progress 0 0 size)
    (dotimes (i size)
      (unless (rs-cancelled)
        (%vector-set population i (rs-candidate (rs-grow (1+ (mod i 3))) 'initial))
        (rs-progress 0 (1+ i) size)))
    (unless (rs-cancelled)
      (setq *rs-population* population)
      (rs-report))))

(defun rs-step (&optional (count 1))
  (unless (and *rs-history* (numberp count) (<= 0 count) (<= (+ count *rs-generation*) 99))
    (error "Start with RS-START and keep the generation under 100"))
  (dotimes (g count)
    (unless (rs-cancelled)
      (let* ((population *rs-population*) (size (length population))
             (next (make-array size)) (generation (1+ *rs-generation*)))
        (%vector-set next 0 (car *rs-history*))
        (rs-progress generation 1 size)
        (dotimes (i (1- size))
          (unless (rs-cancelled)
            (%vector-set next (1+ i) (rs-breed population))
            (rs-progress generation (+ i 2) size)))
        (unless (rs-cancelled)
          (setq *rs-population* next *rs-generation* generation)
          (rs-report)))))
  (aref (car *rs-history*) 0))

(defun rs-demo (&optional (seed 103) (size 8) (generations 2))
  (rs-start seed size)
  (unless (rs-cancelled)
    (rs-step generations)))

(defun rs-initial ()
  (aref (nth *rs-generation* *rs-history*) 0))

(defun rs-test-pairs (tree seed style)
  (let ((wins 0) (draws 0) (losses 0) (difference 0))
    (dotimes (pair 3)
      (let ((result (%soccer-eval tree (+ seed (* 997 pair)) style)))
        (setq wins (+ wins (aref result 0))
              draws (+ draws (aref result 1))
              losses (+ losses (aref result 2))
              difference (+ difference (aref result 3)))))
    (vector wins draws losses difference)))

(defun rs-holdout (&optional (seed (+ *rs-seed* 1009)))
  (unless (and *rs-history* (numberp seed) (<= 0 seed) (<= seed 997000))
    (error "Run RS-DEMO and use a hold-out seed from 0 to 997000"))
  (let ((early (rs-initial)) (best (aref (car *rs-history*) 0)))
    (format t "RS hold-out: win-draw-loss over six matches per opponent~%")
    (dotimes (style 3)
      (let* ((start (+ seed (* 353 style)))
             (a (rs-test-pairs early start style))
             (b (rs-test-pairs best start style)))
        (format t "RS ~A G0 ~D-~D-~D GD ~D | G~D ~D-~D-~D GD ~D~%"
                (nth style *rs-opponents*) (aref a 0) (aref a 1) (aref a 2) (aref a 3)
                *rs-generation* (aref b 0) (aref b 1) (aref b 2) (aref b 3)))))
  :evaluated)

(defun rs-roster ()
  (unless *rs-history* (error "Run RS-DEMO before opening the match viewer"))
  (let ((generation *rs-generation*) (roster (make-array (1+ *rs-generation*))))
    (dolist (champion *rs-history*)
      (let ((tree (aref champion 0)))
        (%vector-set roster generation (vector tree (format nil "~S" tree))))
      (setq generation (1- generation)))
    roster))

(defun rs-replay (&optional (style 0) (seed (+ *rs-seed* 1009 (* 353 style))))
  (%soccer-replay (rs-roster) seed style *rs-generation* 0 nil))

(defun rs-duel (&optional (left *rs-generation*) (right 0) (seed (+ *rs-seed* 1009)))
  (%soccer-replay (rs-roster) seed 0 left right t))

(defun rs-show (&optional (seed 103) (size 8) (generations 2))
  (rs-check-parameters seed size)
  (unless (and (numberp generations) (<= 0 generations) (<= generations 99))
    (error "Use 0 to 99 generations"))
  (let ((*rs-graphics* t))
    (%soccer-screen 'open)
    (rs-demo seed size generations)
    (unless (rs-cancelled)
      (rs-duel))
    (%soccer-screen 'close)
    :closed))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
