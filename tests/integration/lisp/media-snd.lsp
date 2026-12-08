; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Definitions can load through a seed file or the warm REPL.
(defparameter *media-snd-run* nil)
(defparameter *media-snd-process* nil)
(defparameter *media-snd-ready* nil)

(defun media-snd-probe-session ()
  (let* ((pcm (make-byte-vector 260))
         (sample (snd-upload-pcm pcm :format :s16 :offset 1 :length 258))
         (channel (snd-play-sample sample 16 :loop-points 16))
         (voice (snd-play-note 69 :volume 24)))
    (snd-stop-note voice)
    (snd-stop-sample channel)
    (snd-free-sample sample)
    (let ((bad-range (handler-case (snd-upload-pcm pcm :format :s16 :length 257)
                       (type-error (condition) :range-rejected))))
      (snd-load-music "/MUSIC/TEST.MOD")
      (snd-play-music)
      (snd-pause-music)
      (let ((paused (aref (snd-music-position) 5)))
        (snd-resume-music)
        (snd-stop-music)
        (snd-unload-music)
        (list bad-range paused (snd-note-frequency 69) (snd-note-rate 69))))))

(defun media-snd-probe ()
  (let* ((rollback (handler-case (snd-open 256)
                     (device-error (condition) :gain-rejected)))
         (escaped (%control-catch :leave
                    (lambda ()
                      (snd-with-session
                       (lambda () (%control-throw :leave (list :unwound)))))))
         (checked (snd-with-session #'media-snd-probe-session)))
    (cons rollback (cons escaped checked))))

(defun media-snd-busy ()
  (handler-case (snd-open) (device-error (condition) :sound-busy)))

(defun media-snd-worker ()
  (snd-with-session
   (lambda ()
     (let ((pcm (make-byte-vector 8)))
       (dotimes (i 4)
         (%byte-set pcm i 112)
         (%byte-set pcm (+ i 4) 144))
       (let ((sample (snd-upload-pcm pcm)))
         (snd-load-music "/MUSIC/TEST.MOD")
         (snd-play-music)
         (snd-queue-sample sample 8 :loop-points 8 :volume 90 :pan 240 :priority 1)
         (setq *media-snd-ready* t)
         (%control-catch :stop-media-snd
           (lambda ()
             (dotimes (i 8000)
               (unless *media-snd-run* (%control-throw :stop-media-snd (list nil)))
               (snd-service))))
         (snd-stop-music)
         :sound-closed)))
   160))

(defun media-snd-start ()
  (setq *media-snd-run* t)
  (setq *media-snd-ready* nil)
  (setq *media-snd-process* (%spawn #'media-snd-worker)))

(defun media-snd-stop ()
  (setq *media-snd-run* nil)
  (let ((result (%join *media-snd-process*)))
    (setq *media-snd-process* nil)
    (setq *media-snd-ready* nil)
    result))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
