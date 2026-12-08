; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; First-person viewer for the maze robot. Load MAZE.LSP and SCENE.LSP first.
; GFX and SND both run through the stock LispAV DEVICE-CALL bridge.

(defparameter *mz3-colors*
  #(#x090f1e #x111d2c #x21364a #x345166
    #x9db6c9 #xe1eef3 #x56e8c6 #xffb783
    #x121b32 #x1a2742 #x263652 #x192638
    #x253a4a #x304963 #x2f536b #x426a83
    #x21384c #x2a4b61 #x315e77 #x3b718d
    #x46859f #x529cb0 #x63aebe #x79c3cf
    #x2c293f #x3a354d #x4c4260 #x5c4d72
    #x705e86 #x836f99 #x9b86ad #xb5a0c3
    #x126a63 #x32ad98 #x9cf6dc #xf0fffa))
(defparameter *mz3-open* nil)
(defparameter *mz3-revealed* nil)
(defparameter *mz3-controls* nil)
(defparameter *mz3-state* :ready)
(defun mz3-handle-key (key)
  (when key
    (cond ((or (= key 81) (= key 113) (= key 27) (< key 0))
           (setq *mz3-state* :quit))
          ((or (= key 82) (= key 114))
           (unless (eq *mz3-state* :quit) (setq *mz3-state* :restart)))
          ((= key 32)
           (cond ((eq *mz3-state* :playing) (setq *mz3-state* :paused))
                 ((eq *mz3-state* :done) (setq *mz3-state* :restart))
                 ((or (eq *mz3-state* :ready) (eq *mz3-state* :paused))
                  (setq *mz3-state* :playing)))))))

(defun mz3-draw-p ()
  (when *mz3-controls* (mz3-handle-key (%maze-key nil)))
  (and (not (eq *mz3-state* :quit)) (not (eq *mz3-state* :restart))))

(defun mz3-wait-for-play ()
  (when *mz3-controls*
    (mz3-handle-key (%maze-key nil))
    (loop
      (unless (or (eq *mz3-state* :ready) (eq *mz3-state* :paused)) (return nil))
      (mz3-handle-key (%maze-key t))))
  (mz3-draw-p))

(defun mz3-fill (x y w h ink)
  (when (mz3-draw-p) (device-call :gfx-fill x y w h ink)))

(defun mz3-label (x y text ink &optional (start 0) (count (length text)))
  (when (mz3-draw-p)
    (let ((bytes (make-byte-vector count)))
      (dotimes (i count)
        (%byte-set bytes i (char-code (char text (+ start i)))))
      (device-call :gfx-text x y (vector bytes 0 count) ink 256))))

(defun mz3-open ()
  (unless *mz3-open*
    (device-call :gfx-open 2 2)
    (setq *mz3-open* t *mz3-revealed* nil)
    (dotimes (i (length *mz3-colors*))
      (device-call :gfx-palette-set (+ 16 i) (aref *mz3-colors* i)))
    (device-call :snd-init)
    (device-call :snd-master 142 142)))

(defun mz3-close ()
  (when *mz3-open*
    (device-call :snd-shutdown)
    (device-call :gfx-close)
    (setq *mz3-open* nil *mz3-revealed* nil))
  :closed)

(defun mz3-present ()
  (when (mz3-draw-p)
    (device-call :gfx-present)
    (unless *mz3-revealed*
      (device-call :gfx-reveal)
      (setq *mz3-revealed* t))))

(defun mz3-note (note ticks pan volume)
  (let* ((freq (device-call :snd-voice-freq-note note))
         (shape (vector freq 2048 16 2 164 volume pan 0))
         (voice (device-call :snd-voice-start shape 2)))
    (%sleep ticks)
    (device-call :snd-voice-stop voice)))

(defun mz3-cue (solved final)
  (cond (solved
         (mz3-note 60 95 76 84)
         (mz3-note 67 95 172 90)
         (when final (mz3-note 76 155 128 106)))
        (t (mz3-note 45 140 128 78))))

(defun mz3-map-cell (cell margin width ink)
  (mz3-fill (+ 451 (* (mod cell *mz-width*) 8) margin)
            (+ 114 (* (truncate cell *mz-width*) 8) margin) width width ink))

(defun mz3-map ()
  (mz3-fill 449 112 140 92 18)
  (dotimes (i (length *mz3-map-runs*))
    (let ((run (aref *mz3-map-runs* i)))
      (mz3-fill (+ 451 (* 8 (aref run 0))) (+ 114 (* 8 (aref run 1)))
                (* 8 (aref run 2)) 8 16)))
  (mz3-map-cell *mz-start* 1 6 35)
  (mz3-map-cell *mz-goal* 1 6 22))

(defun mz3-program (text)
  (let ((start 0) (row 414) (count (length text)))
    (dotimes (i 2)
      (when (< start count)
        (let ((end (mz-min count (+ start 72))))
          (mz3-label 28 row text 21 start (- end start))
          (setq start end row (+ row 19)))))))

(defun mz3-layout (generation solved size program replay)
  (mz3-fill 0 0 640 480 16)
  (mz3-fill 22 59 398 306 18)
  (mz3-fill 432 59 185 306 17)
  (mz3-fill 22 382 595 74 17)
  (mz3-fill 22 382 4 74 22)
  (mz3-label 24 21 "MAZE EVOLUTION" 21)
  (mz3-label 448 21 (if replay "RECORDED RUN" "LIVE EVOLUTION") 22)
  (when *mz3-controls* (mz3-label 24 40 "SPACE PLAY/PAUSE   R RESTART   Q QUIT" 20))
  (mz3-label 451 76 "MAZE MAP" 21)
  (mz3-map)
  (mz3-label 451 219 (format nil "GENERATION ~D" generation) 21)
  (mz3-label 451 244 (format nil "SOLVED ~D/~D" solved size) 22)
  (dotimes (i (mz-min size 12))
    (mz3-fill (+ 451 (* i 12)) 266 9 5 (if (< i solved) 22 18)))
  (mz3-label 28 392 "EVOLVED MOVE PROGRAM" 22)
  (mz3-program program))

(defun mz3-heading (path step)
  (if (= step 0) 1
      (let ((delta (- (aref path step) (aref path (1- step)))))
        (cond ((= delta 1) 1)
              ((= delta *mz-width*) 2)
              ((= delta -1) 3)
              (t 0)))))

(defun mz3-background ()
  (mz3-fill 29 66 384 146 24)
  (mz3-fill 29 178 384 34 25)
  (mz3-fill 29 212 384 145 27)
  (mz3-fill 29 212 384 42 28)
  (mz3-fill 29 254 384 42 29))

(defun mz3-walls (data)
  (dotimes (i 24)
    (let* ((offset (* i 2))
           (extent (* 4 (- (char-code (char data offset)) 65)))
           (shade (- (char-code (char data (1+ offset))) 65))
           (x (+ 29 (* i 16))))
      (when (> extent 0)
        (mz3-fill x (- 212 extent) 16 (* 2 extent) (+ 32 shade))))))

(defun mz3-reticle ()
  (device-call :gfx-hline 211 212 7 22)
  (device-call :gfx-hline 225 212 7 22)
  (device-call :gfx-vline 221 201 7 22)
  (device-call :gfx-vline 221 216 7 22))

(defun mz3-portal ()
  (device-call :gfx-rect 141 144 160 136 22)
  (device-call :gfx-rect 151 154 140 116 50)
  (mz3-label 176 204 "GOAL REACHED" 21))

(defun mz3-camera (cell heading)
  (mz3-background)
  (mz3-walls (aref (aref *mz3-views* cell) heading))
  (when (mz3-draw-p)
    (if (= cell *mz-goal*) (mz3-portal) (mz3-reticle))))

(defun mz3-trail (path old step)
  (dotimes (i (- step old))
    (let ((cell (aref path (+ old i))))
      (mz3-map-cell cell 2 4 (if (= cell *mz-start*) 35 31))))
  (mz3-map-cell (aref path step) 1 6 22))

(defun mz3-frame (path old step moves solved last)
  (mz3-camera (aref path step) (mz3-heading path step))
  (mz3-trail path old step)
  (mz3-fill 449 286 154 58 17)
  (mz3-label 451 288 (format nil "MOVE ~D/~D" step moves) 21)
  (when (= step moves)
    (mz3-label 451 310 (if solved "GOAL REACHED" "TIME LIMIT") 22)
    (when (and last (not *mz3-controls*)) (mz3-label 451 332 "Q + ENTER   EXIT" 21)))
  (when (or (= step 0) (mz3-wait-for-play))
    (mz3-present)))

(defun mz3-stage (generation solved size program path moves stride replay last)
  (let ((success (= (aref path moves) *mz-goal*))
        (step 0) (previous 0) (older 0))
    (unless *mz3-revealed*
      (mz3-fill 0 0 640 480 16)
      (when *mz3-controls* (mz3-label 24 40 "SPACE PLAY/PAUSE   R RESTART   Q QUIT" 20))
      (mz3-camera (aref path 0) 1)
      (mz3-present))
    (dotimes (page 2)
      (when (mz3-draw-p)
        (mz3-layout generation solved size program replay)
        (mz3-frame path 0 0 moves success nil)))
    (dotimes (i (truncate (+ moves (1- stride)) stride))
      (when (mz3-wait-for-play)
        (setq step (mz-min (+ step stride) moves))
        (mz3-frame path older step moves success last)
        (setq older previous previous step)))
    (when (mz3-draw-p)
      (mz3-cue success last)
      (format t "MAZE3D G~D ~A ~D~%" generation
              (if success "GOAL" "TIMEOUT") moves))))

(defun mz3-exit ()
  ; READ polls the console while graphics is in front. Enter commits the datum.
  (read)
  (mz3-close))

(defun mz3-play-records (first stride)
  (let ((count (length *mz3-replays*)))
    (dotimes (i (- count first))
      (when (mz3-draw-p)
        (let* ((record (+ first i)) (entry (aref *mz3-replays* record))
               (path (aref entry 3)))
          (mz3-stage (aref entry 0) (aref entry 1) 8 (aref entry 2) path
                     (1- (length path)) stride t (= record (1- count))))))))

(defun mz3-player (first stride)
  (let ((*mz3-controls* t) (*mz3-state* :ready))
    (mz3-open)
    (loop
      (when (eq *mz3-state* :quit) (return nil))
      (when (eq *mz3-state* :restart) (setq *mz3-state* :playing))
      (mz3-play-records first (if (> stride 0) stride 1))
      (when (mz3-draw-p)
        (setq *mz3-state* :done)
        (loop
          (unless (eq *mz3-state* :done) (return nil))
          (mz3-handle-key (%maze-key t)))))
    (mz3-close)))

(defun mz3-replay (&optional (stride 8))
  (mz3-player 0 stride))

(defun mz3-winner (&optional (stride 8))
  (mz3-player (1- (length *mz3-replays*)) stride))

(defun mz3-evolve (seed size generations &optional (stride 8))
  (setq *mz-rng* seed *mz-cache* (make-hash-table :test 'equal))
  (unless *mz-edges* (mz-prepare))
  (mz3-open)
  (mz3-layout 0 0 size "EVALUATING INITIAL POPULATION" nil)
  (mz3-camera *mz-start* 1)
  (mz3-present)
  (let ((population (mz-population size)) (previous nil))
    (dotimes (g (1+ generations))
      (let* ((summary (mz-generation-result population))
             (best (aref summary 0)) (solved (aref summary 1))
             (tree (aref best 0)) (last (= g generations)))
        (when (or (null previous) (mz-better best previous) last)
          (let* ((path (make-array (1+ *mz-limit*)))
                 (trial (mz-run tree *mz-start* 1 path)))
            (mz3-stage g solved size (format nil "~S" tree) path (aref trial 1)
                       (if (> stride 0) stride 1) nil last)))
        (setq previous best *mz-winner* tree)
        (unless last (setq population (mz-next population best))))))
  (mz3-exit))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
