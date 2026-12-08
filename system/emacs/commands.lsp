; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

(defun em-install-commands ()
  (defun em-forward () (em-goto (1+ (em-point))))
  (defun em-backward () (em-goto (1- (em-point))))
  (defun em-next () (em-vertical 1))
  (defun em-previous () (em-vertical -1))
  (defun em-home () (em-goto (em-bol (em-point))))
  (defun em-end () (em-goto (em-eol (em-point))))
  (defun em-first () (em-goto 0))
  (defun em-last () (em-goto (em-size)))
  (defun em-delete () (em-replace (em-point) (em-min (em-size) (1+ (em-point))) ""))
  (defun em-backspace () (em-replace (em-max 0 (1- (em-point))) (em-point) ""))
  (defun em-insert (s) (em-replace (em-point) (em-point) s))
  (defun em-yank () (em-insert *em-kill*))
  (defun em-cut () (em-region t))
  (defun em-copy () (em-region nil))
  (defun em-return () (em-insert *em-newline*))
  (defun em-tab () (em-insert (format nil "~A" (code-char 9))))
  (defun em-page-up () (dotimes (i (em-max 1 (- (cdr *em-size*) 3))) (em-previous)))
  (defun em-page-down () (dotimes (i (em-max 1 (- (cdr *em-size*) 3))) (em-next)))
  (defun em-help ()
    (setq *em-message* "C-x C-f visit | C-x C-s save | C-x b buffer | C-x u undo | C-x C-c exit"))
  (defun em-quit ()
    (let ((dirty nil))
      (dolist (b *em-buffers*) (when (em-dirty b) (setq dirty t)))
      (if (or (not dirty) (equal (em-prompt "Discard unsaved changes? Type yes: ") "yes"))
          (setq *em-running* nil) (setq *em-message* "Quit cancelled"))))

  ; Each keymap maps normalized input to callable Lisp symbols.
  (defun em-keymap (entries)
    (let ((map (make-hash-table :test 'equal)))
      (dolist (entry entries)
        (setf (gethash (car entry) map) (nth 1 entry)))
      map))

  (defun em-extended ()
    (let ((name (em-prompt "M-x ")))
      (when name
        (let ((cmd (gethash name *em-commands*)))
          (if cmd (funcall cmd) (setq *em-message* "Unknown command"))))))

  (defun em-prefix-key (map label)
    (em-echo label nil)
    (let ((key (em-key)))
      (if (eql key 7) 'em-cancel (gethash key map))))
  (defun em-cancel () (setq *em-message* "Quit"))

  (defun em-character-key (key)
    (and (atom key) (not (numberp key)) (not (symbolp key))))

  ; Typeahead arrives as interleaved key and character events. Apply a contiguous
  ; run as one edit, stopping at a command, a custom binding, or the undo boundary.
  (defun em-self-insert (key)
    (if (not (console-pending-p)) (em-insert (format nil "~A" key))
        (let ((text (make-string 32)) (n 1))
          (setf (char text 0) key)
          (loop
            (when (= n 32) (return nil))
            (let ((next (em-key nil t)))
              (unless next (return nil))
              (unless (and (em-character-key next) (not (gethash next *em-map*)))
                (setq *em-unread* next)
                (return nil))
              (setf (char text n) next)
              (incf n)))
          (em-insert (em-slice text 0 n)))))

  (defun em-dispatch (key)
    (let ((cmd (cond ((eql key 24) (em-prefix-key *em-prefix* "C-x"))
                     ((eql key 27) (em-prefix-key *em-meta* "ESC"))
                     ((and (consp key) (eq (car key) :meta)) (gethash (nth 1 key) *em-meta*))
                     ((eql key 7) 'em-cancel)
                     (t (gethash key *em-map*)))))
      (unless (or (eq cmd 'em-next) (eq cmd 'em-previous)) (setq *em-goal* nil))
      (cond (cmd (funcall cmd))
            ((eq key :redraw) nil)
            ((em-character-key key) (em-self-insert key))
            (t (setq *em-message* "Undefined key")))))

  (defun emacs (&optional file)
    (let ((*em-running* t) (*em-buffers* nil) (*em-buf* nil) (*em-ctrl* 0) (*em-alt* 0) (*em-unread* nil)
          (*em-goal* nil) (*em-message* "C-x C-f visit | C-x C-s save | C-x C-c exit | Esc x help"))
      (em-new-buffer "*scratch*" nil "" "")
      (when file (em-visit file))
      (em-reset-screen)
      (unwind-protect
        (loop
          (let ((key (em-key t)))
            (setq *em-message* "")
            (handler-case (em-dispatch key)
              (error (c) (setq *em-message* (condition-report c)))))
          (unless *em-running* (return nil)))
        (console-clear)))))

(em-install-commands)

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
