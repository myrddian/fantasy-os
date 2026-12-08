; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

(defun em-install-files ()
  (defun em-new-buffer (name path text saved)
    (setq *em-buf* (make-em-buffer :name name :path path :text text :size (length text) :saved saved))
    (push *em-buf* *em-buffers*))

  (defun em-dirty (buffer)
    (not (eql (em-buffer-revision buffer) (em-buffer-saved-revision buffer))))

  (defun em-find-buffer (name)
    (dolist (b *em-buffers*)
      (when (equal name (em-buffer-name b)) (return b))))

  (defun em-visit (name)
    (let ((b (em-find-buffer name)))
      (if b (setq *em-buf* b)
          (let ((text (read-text-file name)))
            (cond ((eql text -1)
                   (em-new-buffer name name "" nil)
                   (setq *em-message* "New file"))
                  ((numberp text) (setq *em-message* (format nil "Cannot visit file (~D)" text)))
                  ((> (length text) *em-limit*) (setq *em-message* "File exceeds 24576 characters"))
                  (t (em-new-buffer name name text text)))))))

  (defun em-find-file ()
    (let ((name (em-prompt "Find file: ")))
      (when (and name (> (length name) 0)) (em-visit name))))

  (defun em-switch ()
    (let* ((other (if (eq *em-buf* (car *em-buffers*)) (nth 1 *em-buffers*)
                      (car *em-buffers*)))
           (name (em-prompt (format nil "Buffer (~A): " (if other (em-buffer-name other) "")))))
      (when name
        (let ((b (if (= (length name) 0) other (em-find-buffer name))))
          (if b (setq *em-buf* b) (setq *em-message* "No such buffer"))))))

  (defun em-save-to (name)
    (let* ((disk (read-text-file name))
           (same (equal name (em-buffer-path *em-buf*)))
           (previous (if same (em-buffer-saved *em-buf*) nil)))
      (if (if previous (not (equal disk previous)) (not (eql disk -1)))
          (setq *em-message* "File exists or changed on disk. Use C-x C-w with a new name.")
          (let* ((text (em-slice (em-text) 0 (em-size))) (status (write-text-file name text)))
            (if (= status 0)
                (progn
                  (setf (em-buffer-name *em-buf*) name (em-buffer-path *em-buf*) name
                        (em-buffer-saved *em-buf*) text
                        (em-buffer-saved-revision *em-buf*) (em-buffer-revision *em-buf*))
                  (setq *em-message* (format nil "Wrote ~A" name)))
                (setq *em-message* (format nil "Save failed (~D)" status)))))))

  (defun em-write-file ()
    (let ((name (em-prompt "Write file: ")))
      (when (and name (> (length name) 0)) (em-save-to name))))
  (defun em-save ()
    (if (em-buffer-path *em-buf*) (em-save-to (em-buffer-path *em-buf*)) (em-write-file))))

(em-install-files)

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
