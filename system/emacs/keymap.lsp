; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

(defparameter *em-map*
  (em-keymap '((0 em-mark) (1 em-home) (2 em-backward) (4 em-delete) (5 em-end)
    (6 em-forward) (8 em-backspace) (9 em-tab) (10 em-return) (11 em-kill-line)
    (13 em-return) (14 em-next) (16 em-previous) (18 em-search-backward) (19 em-search) (22 em-page-down)
    (23 em-cut) (25 em-yank) (31 em-undo) (:page-down em-page-down) (:page-up em-page-up))))
(defparameter *em-prefix*
  (em-keymap '((3 em-quit) (6 em-find-file) (19 em-save) (23 em-write-file)
    (#\b em-switch) (#\u em-undo))))
(defparameter *em-meta*
  (em-keymap '((#\w em-copy) (#\< em-first) (#\> em-last) (#\v em-page-up)
    (#\x em-extended) (#\: em-expression))))
(defparameter *em-commands*
  (em-keymap '(("find-file" em-find-file) ("save-buffer" em-save) ("write-file" em-write-file)
    ("switch-to-buffer" em-switch) ("undo" em-undo) ("set-mark" em-mark)
    ("kill-region" em-cut) ("copy-region" em-copy) ("yank" em-yank)
    ("search-forward" em-search) ("search-backward" em-search-backward) ("eval-expression" em-expression)
    ("help" em-help) ("exit-emacs" em-quit))))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
