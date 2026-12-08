; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Source transformations shared by the interpreter and native compiler.
(defmacro when (test &rest body)
  (list 'if test (cons 'progn body) nil))

(defmacro unless (test &rest body)
  (list 'if test nil (cons 'progn body)))

(defun %case-tests (value keys)
  (let ((tests nil))
    (%dolist (key (if (consp keys) keys (if keys (list keys) nil)))
      (setq tests (cons (list 'eql value (list 'quote key)) tests)))
    (cons 'or (reverse tests))))

(defmacro case (key &rest clauses)
  (let ((value (gensym)) (tests nil))
    (%dolist (clause clauses)
      (let ((keys (car clause)))
        (setq tests
          (cons (cons (if (or (eq keys t) (eq keys 'otherwise))
                          t (%case-tests value keys))
                      (cdr clause))
                tests))))
    (list 'let (list (list value key)) (cons 'cond (reverse tests)))))

; A place plan holds a list of ordered temporary bindings, its reader form,
; the setter name and the setter arguments (the value is appended separately).
(defun %place-plan (place)
  (if (symbolp place)
      (list nil place 'setq (list place))
      (let* ((operator (car place)) (bindings nil) (operands nil))
        (%dolist (form (cdr place))
          (let ((name (gensym)))
            (setq bindings (cons (list name form) bindings))
            (setq operands (cons name operands))))
        (setq operands (reverse operands))
        (let ((setter (case operator
                       (car 'rplaca) (cdr 'rplacd) (aref '%vector-set)
                       (char '%char-set) (byte-ref '%byte-set) (gethash '%hash-set)
                       (otherwise '%struct-accessor-set))))
          (list (reverse bindings) (cons operator operands) setter
            (case setter
              (%hash-set (list (car operands) (nth 1 operands)))
              (%struct-accessor-set (cons (list 'quote operator) operands))
              (otherwise operands)))))))

(defun %place-write (plan value)
  (let ((saved (gensym)))
    (list 'let (list (list saved value))
      (append (cons (nth 2 plan) (nth 3 plan)) (list saved))
      saved)))

(defun %setf-one (place value)
  (let ((plan (%place-plan place)))
    (list 'let* (car plan) (%place-write plan value))))

(defun %setf-forms (pairs)
  (if pairs
      (if (cdr pairs)
          (cons (%setf-one (car pairs) (nth 1 pairs))
                (%setf-forms (cdr (cdr pairs))))
          (%cc-error))
      nil))

(defmacro setf (&rest pairs)
  (cons 'progn (%setf-forms pairs)))

(defmacro incf (place &optional (delta 1))
  (let ((plan (%place-plan place)))
    (list 'let* (car plan)
      (%place-write plan (list '+ (nth 1 plan) delta)))))

(defmacro push (item place)
  (let ((plan (%place-plan place)) (element (gensym)))
    (list 'let* (cons (list element item) (car plan))
      (%place-write plan (list 'cons element (nth 1 plan))))))

(defmacro multiple-value-bind (names form &rest body)
  (let ((values (gensym)) (index 0) (bindings nil))
    (%dolist (name names)
      (setq bindings (cons (list name (list 'nth index values)) bindings))
      (setq index (1+ index)))
    (list 'let (list (list values (list 'multiple-value-list form)))
      (cons 'let (cons (reverse bindings) body)))))

(defmacro multiple-value-prog1 (form &rest body)
  (let ((values (gensym)))
    (append (list 'let (list (list values (list 'multiple-value-list form))))
            body (list (list 'values-list values)))))

(defun %quoted (value)
  (list 'quote value))

(defun %struct-slot-form (slot)
  (if (consp slot)
      (if (and (symbolp (car slot)) (cdr slot) (not (cdr (cdr slot))))
          slot
          (%cc-error))
      (list slot nil)))

(defmacro defstruct (name &rest slots)
  (let ((names nil) (defaults nil) (accessors nil) (index 0))
    (%dolist (source slots)
      (let* ((slot (%struct-slot-form source))
             (field (car slot))
             (reader (%join-name name "-" field))
             (object (gensym)))
        (setq names (cons field names))
        (setq defaults (cons (nth 1 slot) defaults))
        (setq accessors
           (cons (list '%struct-accessor (%quoted name) (%quoted reader) index)
             (cons (list 'defun reader (list object)
                    (list '%struct-slot (%quoted name) object index))
                   accessors)))
        (setq index (1+ index))))
    (let* ((fields (reverse names)) (inits (reverse defaults))
           (params nil) (tail inits) (object (gensym)))
      (%dolist (field fields)
        (setq params (cons (list field (car tail)) params))
        (setq tail (cdr tail)))
      (append
        (list 'progn
              (list '%define-struct (%quoted name) (%quoted fields) (%quoted inits))
              (list 'defun (%join-name "MAKE-" name) (cons '&key (reverse params))
                    (append (list '%struct-make (%quoted name)) fields))
              (list 'defun (%join-name name "-P") (list object)
                    (list '%struct-is (%quoted name) object))
              (list 'defun (%join-name "COPY-" name) (list object)
                    (list '%struct-copy (%quoted name) object)))
        (reverse accessors) (list (%quoted name))))))

(defmacro defmethod (name params &rest body)
  (let* ((first (car params))
         (type (if (consp first) (nth 1 first) nil))
         (var (if (consp first) (car first) first)))
    (if (or (null first)
            (and (consp first) (or (null type) (cdr (cdr first)))))
        (%cc-error)
        (list '%method-publish (%quoted name) (%quoted type)
              (list 'function (cons 'lambda (cons (cons var (cdr params)) body)))))))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
