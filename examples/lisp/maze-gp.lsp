; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Tree genetic programming for a robot in a maze with loops and dead ends.
; Run (mz-demo 81 8 6). Larger priority wins; ties use north, east, south, west.

(defparameter *mz-map*
  '("#################"
    "#S    #     #   #"
    "##### # ### ### #"
    "#     #   #     #"
    "#  ####   ##### #"
    "#   #   #   #   #"
    "### #####   # ###"
    "# # #   # # # # #"
    "# # # # ###   # #"
    "#     #        G#"
    "#################"))
(defparameter *mz-width* 17)
(defparameter *mz-start* 18)
(defparameter *mz-goal* 168)
(defparameter *mz-limit* 64)
(defparameter *mz-rng* 81)
(defparameter *mz-edges* nil)
(defparameter *mz-cache* nil)
(defparameter *mz-winner* nil)

(defun mz-random (limit)
  (setq *mz-rng* (mod (+ (* 61 *mz-rng*) 13849) 8388608))
  (truncate (* limit (truncate *mz-rng* 256)) 32768))

(defun mz-min (a b)
  (if (< a b) a b))

(defun mz-abs (a)
  (if (< a 0) (- 0 a) a))

(defun mz-product (a b)
  (let ((product (* a b)))
    (if (< product -1024) -1024 (mz-min product 1024))))

(defun mz-distance (a b)
  (let ((w *mz-width*))
    (+ (mz-abs (- (mod a w) (mod b w)))
       (mz-abs (- (truncate a w) (truncate b w))))))

(defun mz-open (cell)
  (let ((w *mz-width*))
    (not (eql #\# (char (nth (truncate cell w) *mz-map*) (mod cell w))))))

(defun mz-neighbors (cell)
  (let ((directions (vector (- 0 *mz-width*) 1 *mz-width* -1))
        (edges nil))
    (dotimes (dir 4 (reverse edges))
      (let ((next (+ cell (aref directions dir))))
        (when (mz-open next)
          ; The goal is the southeast interior tile of this board.
          (setq edges (cons (vector dir next (if (or (= dir 1) (= dir 2)) 1 -1)) edges)))))))

(defun mz-prepare ()
  (let ((size (* *mz-width* (length *mz-map*))))
    (setq *mz-edges* (make-array size))
    (dotimes (i size)
      (when (mz-open i)
        (%vector-set *mz-edges* i (mz-neighbors i))))))

; Interpret the evolved program for one legal move using only the robot's sensors.
(defun mz-score (tree visits beacon straight right)
  (if (consp tree)
      (let ((a (mz-score (nth 1 tree) visits beacon straight right))
            (b (mz-score (nth 2 tree) visits beacon straight right))
            (op (car tree)))
        (cond ((eq op '+) (+ a b))
              ((eq op '-) (- a b))
              ((eq op '*) (mz-product a b))
              ((eq op 'min) (if (< a b) a b))
              (t (if (> a b) a b))))
      (cond ((eq tree 'visits) visits)
            ((eq tree 'beacon) beacon)
            ((eq tree 'straight) straight)
            ((eq tree 'right) right)
            (t tree))))

(defun mz-move (tree cell heading trail)
  (let ((best nil) (high 0) (right (mod (1+ heading) 4)))
    (dolist (edge (aref *mz-edges* cell) best)
      (let* ((dir (aref edge 0))
             (value (mz-score tree (or (aref trail (aref edge 1)) 0) (aref edge 2)
                              (if (= dir heading) 1 0) (if (= dir right) 1 0))))
        (when (or (null best) (> value high))
          (setq best edge high value))))))

(defun mz-run (tree start heading &optional path)
  (let* ((trail (make-array (length *mz-edges*)))
         (cell start) (coverage 1) (range (mz-distance start *mz-goal*))
         (closest range) (moves 0))
    (%vector-set trail cell 1)
    (when path (%vector-set path 0 cell))
    (dotimes (i *mz-limit*)
      (unless (= cell *mz-goal*)
        (let ((edge (mz-move tree cell heading trail)))
          (setq heading (aref edge 0) cell (aref edge 1))
          (let ((visits (aref trail cell)))
            (unless visits (setq coverage (1+ coverage)))
            (%vector-set trail cell (1+ (or visits 0))))
          (setq range (- range (aref edge 2)))
          (when (< range closest) (setq closest range))
          (setq moves (1+ i))
          (when path (%vector-set path moves cell)))))
    (vector (if (= cell *mz-goal*) moves
                (+ 100 (* 32 closest) (- *mz-limit* coverage)))
            moves cell trail)))

(defun mz-grow (depth)
  (if (or (= depth 0) (= (mz-random 5) 0))
      (nth (mz-random 9) '(visits beacon straight right -2 -1 0 1 2))
      (list (nth (mz-random 5) '(+ - * min max))
            (mz-grow (1- depth)) (mz-grow (1- depth)))))

(defun mz-nodes (tree)
  (if (atom tree) 1
      (+ 1 (mz-nodes (nth 1 tree)) (mz-nodes (nth 2 tree)))))

(defun mz-depth (tree)
  (if (atom tree) 0
      (let ((a (mz-depth (nth 1 tree))) (b (mz-depth (nth 2 tree))))
        (1+ (if (> a b) a b)))))

; Subtree addresses use preorder, including the root and terminals.
(defun mz-subtree (tree index)
  (if (= index 0) tree
      (let* ((left (nth 1 tree)) (split (1+ (mz-nodes left))))
        (if (< index split)
            (mz-subtree left (1- index))
            (mz-subtree (nth 2 tree) (- index split))))))

(defun mz-graft (tree index branch)
  (if (= index 0) branch
      (let* ((left (nth 1 tree)) (right (nth 2 tree))
             (split (1+ (mz-nodes left))))
        (if (< index split)
            (list (car tree) (mz-graft left (1- index) branch) right)
            (list (car tree) left (mz-graft right (- index split) branch))))))

(defun mz-candidate (tree origin)
  (let ((loss (gethash tree *mz-cache*)))
    (unless loss
      (setq loss (aref (mz-run tree *mz-start* 1) 0))
      (%hash-set tree *mz-cache* loss))
    (vector tree loss (mz-nodes tree) origin)))

(defun mz-better (a b)
  (or (< (aref a 1) (aref b 1))
      (and (= (aref a 1) (aref b 1)) (< (aref a 2) (aref b 2)))))

(defun mz-tournament (population)
  (let* ((size (length population)) (best (aref population (mz-random size))))
    (dotimes (i 2 best)
      (let ((opponent (aref population (mz-random size))))
        (when (mz-better opponent best)
          (setq best opponent))))))

(defun mz-breed (population)
  (let* ((parent (mz-tournament population))
         (tree (aref parent 0))
         (index (mz-random (aref parent 2)))
         (kind (mz-random 100)))
    (if (< kind 12)
        (mz-candidate (mz-grow (1+ (mz-random 3))) 'immigrant)
        (let* ((donor (if (< kind 72) (mz-tournament population) nil))
               (branch (if donor
                           (mz-subtree (aref donor 0) (mz-random (aref donor 2)))
                           (mz-grow (mz-random 3))))
               (child (mz-graft tree index branch)))
          (if (> (mz-depth child) 3) parent
              (mz-candidate child (if donor 'crossover 'mutation)))))))

(defun mz-population (size)
  (let ((population (make-array size)))
    (dotimes (i size population)
      (%vector-set population i (mz-candidate (mz-grow (1+ (mod i 3))) 'initial)))))

(defun mz-next (population elite)
  (let* ((size (length population)) (next (make-array size)))
    (%vector-set next 0 elite)
    (dotimes (i (1- size) next)
      (%vector-set next (1+ i) (mz-breed population)))))

(defun mz-map-row (row y finished trail w)
  (let ((line (format nil "~A" row)))
    (dotimes (x w line)
      (let ((cell (+ (* y w) x)))
        (when (and (eql #\Space (char line x)) (aref trail cell))
          (%char-set line x (if (= cell finished) #\R #\.)))))))

(defun mz-show (tree generation)
  (let* ((result (mz-run tree *mz-start* 1))
         (finished (aref result 2)) (trail (aref result 3)))
    (format t "MZ ROUTE G~D ~A in ~D moves~%" generation
            (if (= finished *mz-goal*) "GOAL" "TIMEOUT") (aref result 1))
    (dotimes (y (length *mz-map*))
      (format t "MZ ROW G~D/~D ~A~%" generation y
              (mz-map-row (nth y *mz-map*) y finished trail *mz-width*)))))

(defun mz-generation-result (population)
  (let ((best (aref population 0)) (solved 0) (size (length population)))
    (dotimes (i size)
      (let ((candidate (aref population i)))
        (when (< (aref candidate 1) 100) (setq solved (1+ solved)))
        (when (mz-better candidate best) (setq best candidate))))
    (vector best solved)))

(defun mz-generation (population generation previous)
  (let* ((result (mz-generation-result population))
         (best (aref result 0)) (solved (aref result 1)) (size (length population)))
    (format t "MZ G~D best=~D solved=~D/~D nodes=~D~%"
            generation (aref best 1) solved size (aref best 2))
    (when (or (null previous) (mz-better best previous))
      (format t "MZ RULE G~D ~A ~S~%" generation (aref best 3) (aref best 0))
      (when (or (null previous)
                (and (< (aref best 1) 100) (< (aref best 1) (aref previous 1))))
        (mz-show (aref best 0) generation)))
    best))

(defun mz-demo (seed size generations)
  (setq *mz-rng* seed *mz-cache* (make-hash-table :test 'equal))
  (format t "MZ robot 17x11, 64 moves, SEED ~D~%" seed)
  (unless *mz-edges* (mz-prepare))
  (format t "MZ board ready~%")
  (format t "MZ baselines beacon=~D straight=~D least-visited=~D~%"
          (aref (mz-run 'beacon *mz-start* 1) 0)
          (aref (mz-run 'straight *mz-start* 1) 0)
          (aref (mz-run '(- 0 visits) *mz-start* 1) 0))
  (let ((population (mz-population size)) (best nil))
    (dotimes (g (1+ generations))
      (setq best (mz-generation population g best))
      (when (< g generations)
        (setq population (mz-next population best))))
    (setq *mz-winner* (aref best 0))
    (format t "MZ FINAL ~S~%" *mz-winner*)
    *mz-winner*))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
