; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; A sound session belongs to the Lisp process that opens it. Load this file
; before opening a session. Loading only installs function definitions.
; Both the seed and native runtime accept the two-thunk cleanup primitive.

(defun snd-master (left right)
  (device-call :snd-master left right))

(defun snd-open (&optional (left 255) (right left))
  (let ((ready nil))
    (device-call :snd-init)
    (%control-protect
     (lambda () (snd-master left right) (setq ready t))
     (lambda () (unless ready (device-call :snd-shutdown))))))

(defun snd-close ()
  (device-call :snd-shutdown))

(defun snd-with-session (thunk &optional (left 255) (right left))
  (snd-open left right)
  (%control-protect thunk #'snd-close))

(defun snd-load-music (path)
  (device-call :snd-mod-load path))

(defun snd-play-music ()
  (device-call :snd-mod-play))

(defun snd-pause-music ()
  (device-call :snd-mod-pause))

(defun snd-resume-music ()
  (device-call :snd-mod-resume))

(defun snd-stop-music ()
  (device-call :snd-mod-stop))

(defun snd-unload-music ()
  (device-call :snd-mod-unload))

(defun snd-music-position ()
  (device-call :snd-mod-position))

(defun snd-update ()
  (device-call :snd-update))

; Wait for a scheduled event and service one bounded batch. An empty
; schedule sleeps for an ordinary guest tick, leaving peers runnable.
(defun snd-service ()
  (if (device-call :snd-await)
      (progn (snd-update) t)
      (%sleep 10)))

(defun snd-note-rate (note &optional (root-note 69) (root-rate 65536))
  (device-call :snd-sample-rate-note note root-note root-rate))

(defun snd-note-frequency (note)
  (device-call :snd-voice-freq-note note))

(defun snd-play-note (note &key (volume 255) (pan 128) (priority 0))
  (device-call :snd-voice-start
               (vector (snd-note-frequency note) 2048 16 0 240 volume pan 0)
               priority))

(defun snd-release-note (voice)
  (device-call :snd-voice-gate voice 0))

(defun snd-stop-note (voice)
  (device-call :snd-voice-stop voice))

(defun %snd-pcm-format (format)
  (cond ((eq format :s8) 1)
        ((eq format :s16) 2)
        (t (error (make-condition 'type-error :report "PCM format must be :S8 or :S16")))))

(defun %snd-write-pcm (sample pcm offset count)
  (let ((written 0))
    (dotimes (chunk (truncate (+ count 255) 256))
      (let* ((remaining (- count written))
             (bytes (if (> remaining 256) 256 remaining)))
        (device-call :snd-sample-write sample written (vector pcm (+ offset written) bytes))
        (setq written (+ written bytes))
        (when (< written count) (%yield))))))

; Offsets and lengths here count bytes, including for little-endian :S16.
; Leave the selected bytes unchanged until the upload returns.
(defun snd-upload-pcm (pcm &key (format :s8) (offset 0) length)
  (let* ((size (length pcm))
         (count (if length length (- size offset)))
         (code (%snd-pcm-format format)))
    (unless (and (>= offset 0) (<= offset size) (> count 0)
                 (<= count (- size offset)) (<= count 2097152)
                 (or (= code 1) (= (mod count 2) 0)))
      (error (make-condition 'type-error :report "Invalid PCM byte range")))
    (byte-ref pcm offset)
    (let ((sample (device-call :snd-sample-begin count code))
          (committed nil))
      (%control-protect
       (lambda ()
         (%snd-write-pcm sample pcm offset count)
         (device-call :snd-sample-commit sample)
         (setq committed t)
         sample)
       (lambda () (unless committed (device-call :snd-sample-free sample)))))))

(defun snd-free-sample (sample)
  (device-call :snd-sample-free sample))

; Playback offsets, segment length and loop bounds count sample points.
(defun snd-play-sample (sample points &key (offset 0) (loop-start 0) (loop-points 0)
                                      (rate 65536) (volume 255) (pan 128) (priority 0))
  (device-call :snd-sample-play
               (vector sample offset points loop-start loop-points rate volume pan 0)
               priority))

(defun snd-stop-sample (channel)
  (device-call :snd-sample-stop channel))

(defun snd-queue-sample (sample points &key (offset 0) (loop-start 0) (loop-points 0)
                                       (rate 65536) (volume 255) (pan 128) (priority 0) (delay 0))
  (device-call :snd-effect-sample
               (vector sample offset points loop-start loop-points rate volume pan 0)
               priority delay))

(defun snd-cancel-effect (effect)
  (device-call :snd-effect-cancel effect))

(defun snd-sample-event (offset kind &optional (value 0))
  (let ((code (cond ((eq kind :rate) 0)
                    ((eq kind :volume) 1)
                    ((eq kind :pan) 2)
                    ((eq kind :retrigger) 3)
                    ((eq kind :stop) 4)
                    (t (error (make-condition 'type-error :report "Unknown sample clip event"))))))
    (vector offset code value)))

(defun snd-queue-sample-clip (sample points events
                              &key (offset 0) (loop-start 0) (loop-points 0)
                                (rate 65536) (volume 255) (pan 128) (priority 0) origin)
  (device-call :snd-sample-clip-at
               (vector (vector sample offset points loop-start loop-points rate volume pan 0)
                       events)
               priority (if origin origin (device-call :snd-time))))

(defun snd-cancel-sample-clip (clip)
  (device-call :snd-sample-clip-cancel clip))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
