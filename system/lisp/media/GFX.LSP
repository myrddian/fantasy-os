; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Lisp drawing sessions use the display lease of the calling logical process.
; Bitmap uploads read indexed bytes with a byte stride, starting at the given offset.
; Bitmaps are session resources. Close the session or free the bitmap after use.

(defun %gfx-mode (mode)
  (cond ((eq mode :default) 0)
        ((eq mode :buffered-1024) 1)
        ((eq mode :buffered-640) 2)
        ((eq mode :direct-1024) 3)
        ((eq mode :direct-640) 4)
        (t mode)))

(defun %gfx-flags (flags)
  (cond ((null flags) 0)
        ((eq flags :text-overlay) 1)
        ((eq flags :hidden) 2)
        (t flags)))

(defun gfx-open (&optional (mode :default) flags)
  (device-call :gfx-open (%gfx-mode mode) (%gfx-flags flags)))

(defun gfx-close ()
  (device-call :gfx-close))

(defun gfx-with-session (thunk &optional (mode :default) flags)
  (gfx-open mode flags)
  ; This unwind operation accepts interpreted closures in the seed REPL as well.
  (%control-protect thunk #'gfx-close))

(defun gfx-reveal ()
  (device-call :gfx-reveal))

(defun gfx-clip (x y width height)
  (device-call :gfx-clip x y width height))

(defun gfx-pixel (x y color)
  (device-call :gfx-pixel x y color))

(defun gfx-line (x0 y0 x1 y1 color)
  (device-call :gfx-line x0 y0 x1 y1 color))

(defun gfx-rect (x y width height color)
  (device-call :gfx-rect x y width height color))

(defun gfx-fill (x y width height color)
  (device-call :gfx-fill x y width height color))

(defun gfx-palette-set (index rgb)
  (device-call :gfx-palette-set index rgb))

(defun gfx-palette-get (index)
  (device-call :gfx-palette-get index))

(defun gfx-present ()
  (device-call :gfx-present))

(defun gfx-wait-frame ()
  (device-call :gfx-wait-frame))

(defun gfx-make-bitmap (width height)
  (device-call :gfx-bitmap-alloc width height))

(defun gfx-free-bitmap (bitmap)
  (device-call :gfx-bitmap-free bitmap))

(defun gfx-upload-bitmap (bitmap bytes stride &optional (offset 0) (length (- (length bytes) offset)))
  (device-call :gfx-bitmap-upload bitmap (vector bytes offset length) stride))

; A NIL surface selects the raster. A NIL key performs an opaque copy.
(defun gfx-blit (source sx sy dx dy width height &optional destination color-key)
  (if (null color-key)
      (device-call :gfx-blit (vector source destination sx sy dx dy width height 0))
      (device-call :gfx-blit-key (vector source destination sx sy dx dy width height color-key))))

; Glyphs are byte-vector indices into the guest font. Background 256 is transparent.
(defun gfx-glyphs (x y glyphs color &optional (background 256) (offset 0)
                    (length (- (length glyphs) offset)))
  (device-call :gfx-text x y (vector glyphs offset length) color background))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
