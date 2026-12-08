; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

(defun em-install-input ()
  ; Normalized input is a character, a control code, or a navigation keyword.

  (defun em-scan (scan down)
    (cond ((or (= scan 224) (= scan 228))
           (let ((bit (if (= scan 224) 1 2)))
             (setq *em-ctrl* (if down (logior *em-ctrl* bit) (logand *em-ctrl* (lognot bit)))))
           nil)
          ((or (= scan 226) (= scan 230))
           (let ((bit (if (= scan 226) 1 2)))
             (setq *em-alt* (if down (logior *em-alt* bit) (logand *em-alt* (lognot bit)))))
           nil)
          ((not down) nil)
          ((and (> *em-alt* 0) (>= scan 4) (<= scan 29))
           (list :meta (code-char (+ 93 scan))))
          ((and (> *em-ctrl* 0) (>= scan 4) (<= scan 29))
           ; SDL also sends a character event for Ctrl-C.
           (if (= scan 6) nil (- scan 3)))
          ((and (> *em-ctrl* 0) (= scan 44)) 0)
          (t (case scan (80 2) (79 6) (82 16) (81 14) (74 1) (77 5)
                        (76 4) (41 27) (43 9) (75 :page-up) (78 :page-down) (otherwise nil)))))

  (defun em-key (&optional redisplay poll)
    (when *em-unread*
      (let ((key *em-unread*))
        (setq *em-unread* nil)
        (return-from em-key key)))
    (loop
      (unless (console-pending-p)
        (when poll (return nil))
        (when redisplay (em-draw)))
      (let* ((event (console-event)) (kind (ash event -24)) (val (logand event #x1fffff)))
        (cond ((= kind 7)
               (cond ((< val 32) (return val)) ((= val 127) (return 8))
                     ((and (= *em-ctrl* 0) (= *em-alt* 0)) (return (code-char val)))))
              ((= kind 1)
               (let ((key (em-scan (logand val 65535) (/= (logand val 65536) 0))))
                 (when key (return key))))
              ((= kind 8) (em-reset-screen) (return :redraw))))))

  (defun em-prompt (label)
    (let ((answer ""))
      (loop
        (em-echo (format nil "~A~A" label answer) t)
        (let ((k (em-key)))
          (cond ((or (eql k 7) (eql k 27)) (setq *em-message* "Quit") (return nil))
                ((or (eql k 10) (eql k 13)) (return answer))
                ((eql k 8) (setq answer (em-slice answer 0 (em-max 0 (1- (length answer))))))
                ((eq k :redraw) (em-draw))
                ((and (not (numberp k)) (not (symbolp k)) (atom k) (< (length answer) 240))
                 (setq answer (format nil "~A~A" answer k))))))))


  (defun em-isearch (backward)
    (let ((origin (em-point)) (anchor (em-point)) (term "") (found t))
      (loop
        (em-draw)
        (em-echo (format nil "~A~A: ~A" (if found "" "Failing ")
                         (if backward "I-search backward" "I-search") term) t)
        (let ((key (em-key)))
          (cond ((eql key 7) (em-goto origin) (setq *em-message* "Quit") (return nil))
                ((or (eql key 10) (eql key 13) (eql key 27))
                 (when (> (length term) 0) (setq *em-last-search* term))
                 (unless found (setq *em-message* "Search failed"))
                 (return nil))
                ((or (eql key 19) (eql key 18))
                 (let ((direction (eql key 18)))
                   (when (and found (> (length term) 0))
                     (setq anchor (em-point)))
                   (setq backward direction)
                   (when (= (length term) 0) (setq term *em-last-search*))))
                ((eql key 8)
                 (setq term (em-slice term 0 (em-max 0 (1- (length term)))) anchor origin))
                ((and (atom key) (not (symbolp key)) (not (numberp key)) (< (length term) 240))
                 (setq term (format nil "~A~A" term key))))
          (if (= (length term) 0) (progn (em-goto origin) (setq found t))
              (let ((at (string-search term (em-text) (if backward 0 anchor)
                                       (if backward anchor (em-size)) backward)))
                (setq found at)
                (when at (em-goto (if backward at (+ at (length term)))))))))))

  (defun em-search () (em-isearch nil))
  (defun em-search-backward () (em-isearch t))

  (defun em-expression ()
    (let ((form (em-prompt "Eval: ")))
      (when (and form (> (length form) 0))
        (setq *em-message* (format nil "~S" (eval (read form))))))))

(em-install-input)

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
