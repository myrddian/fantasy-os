; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Each group of definitions shares one native code allocation when loaded in the guest REPL.
; Buffer positions count Unicode characters. Point is the gap before a character.
(defstruct em-buffer name path (text "") (size 0) saved (point 0) mark
                     (history (make-array 16)) (undo-next 0) (undo-chars 0)
                     revision saved-revision (top 0))
(defvar *em-serial* 0)
(defparameter *em-limit* 24576)
(defvar *em-buf* nil)
(defvar *em-buffers* nil)
(defvar *em-kill* "")
(defvar *em-message* "")
(defvar *em-goal* nil)
(defvar *em-newline* (format nil "~%"))
(defvar *em-ctrl* 0)
(defvar *em-alt* 0)
(defvar *em-unread* nil)
(defvar *em-last-search* "")
(defvar *em-tab-char* (format nil "~A" (code-char 9)))
(defvar *em-size* nil)
(defvar *em-rows* nil)
(defvar *em-line-lengths* nil)
(defvar *em-painted* 0)
(defvar *em-left* 0)
(defvar *em-screen-buffer* nil)
(defvar *em-screen-line* 0)
(defvar *em-screen-end* 0)
(defvar *em-screen-row* 0)
(defvar *em-redraw* :all)
(defvar *em-running* nil)

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
