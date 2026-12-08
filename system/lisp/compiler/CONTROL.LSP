; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Lexical control names describe a slot holding a live scope token. Transfers and
; cleanup dispatch use the runtime, and the protected bodies are native closures.

(defun %cc-control-env (bindings env)
  (let ((scope env))
    (%dolist (binding bindings)
      (setq scope
        (cons (cons (car binding) (%cc-local env (nth 1 binding))) scope)))
    scope))

(defun %cc-control-entry (env kind name)
  (let ((result nil))
    (%dolist (entry env)
      (let ((key (car entry)))
        (if (and (null result) (consp key) (eq (car key) kind)
                 (consp (cdr key)) (eql (nth 1 key) name))
            (setq result entry))))
    result))

(defun %cc-token-body (token declarations body)
  (list 'lambda (list token)
        (cons '%control-scope (cons declarations body))))

(defun %cc-lexical-block (s args env dst next)
  (let* ((name (car args)) (token (gensym))
         (declarations (list (list (list :block name) token)))
         (body (%cc-token-body token declarations (cdr args))))
    (if (and args (symbolp name))
        (%cc-call s '%control-block (list body) env dst next)
        (%cc-error))))

(defun %cc-block-owner-p (key)
  (and (consp key) (eq (car key) :block) (eq (nth 2 key) :owner)))

(defun %cc-return (s name form env dst next)
  (let ((target (%cc-control-entry env :block name)))
    (if target
        (%cc-call s '%control-return
          (list (list (if (%cc-block-owner-p (car target)) '%implicit-key '%slot-read)
                      (cdr target))
                (list 'multiple-value-list form))
          env dst next)
        (%cc-error))))

(defun %cc-catch (s args env dst next)
  (if args
      (%cc-call s '%control-catch
        (list (car args) (cons 'lambda (cons nil (cdr args)))) env dst next)
      (%cc-error)))

(defun %cc-throw (s args env dst next)
  (if (and args (cdr args) (not (cdr (cdr args))))
      (%cc-call s '%control-throw
        (list (car args) (list 'multiple-value-list (nth 1 args))) env dst next)
      (%cc-error)))

(defun %cc-protect (s args env dst next)
  (if args
      (%cc-call s '%control-protect
        (list (list 'lambda nil (car args)) (cons 'lambda (cons nil (cdr args))))
        env dst next)
      (%cc-error)))

(defun %cc-tag-present (name declarations)
  (let ((present nil))
    (%dolist (declaration declarations)
      (if (eql name (nth 1 (car declaration))) (setq present t)))
    present))

(defun %cc-tag-plan (forms token)
  (let ((segments nil) (declarations nil) (body nil) (index 1))
    (%dolist (form forms)
      (if (or (symbolp form) (numberp form))
          (progn
            (if (%cc-tag-present form declarations) (%cc-error))
            (setq declarations (cons (list (list :go form index) token) declarations))
            (setq index (1+ index))
            (setq segments (cons (cons 'lambda (cons nil (reverse body))) segments))
            (setq body nil))
          (if (consp form)
              (setq body (cons form body))
              (%cc-error))))
    (setq segments (cons (cons 'lambda (cons nil (reverse body))) segments))
    (list declarations (cons 'vector (reverse segments)))))

(defun %cc-tagbody (s args env dst next)
  (let* ((token (gensym)) (plan (%cc-tag-plan args token))
         (body (%cc-token-body token (car plan) (cdr plan))))
    (%cc-call s '%control-tagbody (list body) env dst next)))

(defun %cc-go (s args env dst next)
  (let ((target (%cc-control-entry env :go (car args))))
    (if (and target args (not (cdr args)))
        (%cc-call s '%control-go
          (list (list '%slot-read (cdr target)) (nth 2 (car target))) env dst next)
        (%cc-error))))

(defun %cc-repeat (s args env dst next)
  (let* ((head (%cc-reserve-block s)) (body (%cc-body s args env dst head)))
    (%cc-set-block s head (%cc-advance body))))


; Lower quasiquotation to list constructors. APPEND copies a proper splice
; prefix and preserves a final dotted tail.
(defun %cc-qq-operand (form)
  (%cc-arity (cdr form) 1 1)
  (nth 1 form))

(defun %cc-quasiquote (form level)
  (if (consp form)
      (let ((op (car form)) (tail (cdr form)))
        (cond ((eq op 'quasiquote)
               (list 'list (list 'quote op)
                     (%cc-quasiquote (%cc-qq-operand form) (1+ level))))
              ((or (eq op 'unquote) (eq op 'unquote-splicing))
               (if (> level 1)
                   (list 'list (list 'quote op)
                         (%cc-quasiquote (%cc-qq-operand form) (1- level)))
                   (if (eq op 'unquote)
                       (list '%primary (%cc-qq-operand form))
                       (%cc-error))))
              ((and (= level 1) (consp op) (eq (car op) 'unquote-splicing))
               (list 'append (%cc-qq-operand op) (%cc-quasiquote tail level)))
              (t (list 'cons (%cc-quasiquote op level) (%cc-quasiquote tail level)))))
      (list 'quote form)))


(defun %cc-body-declarations (forms)
  (if (and (consp (car forms)) (eq (car (car forms)) 'declare))
      (let ((names nil) (rest nil))
        (%dolist (clause (cdr (car forms)))
          (if (and (consp clause) (eq (car clause) 'special))
              (%dolist (name (cdr clause))
                (setq names (cons (%cc-binding-name name) names)))
              (%cc-error)))
        (setq rest (%cc-body-declarations (cdr forms)))
        (cons (append names (car rest)) (cdr rest)))
      (cons nil forms)))

(defun %cc-special-scope (specials env)
  (%dolist (name specials env)
    (setq env (cons (cons name -1) env))))

(defun %cc-bind-special (s name slot next)
  (%cc-block s
    (append (%cc-args) (%cc-constant s name) (%cc-lit slot)
            (%cc-bridge 15) (%cc-advance next))))

(defun %cc-special-chain (s slot bridge next)
  (%cc-block s (append (%cc-args) (%cc-lit slot) (%cc-bridge bridge) (%cc-advance next))))


(defun %cc-native-definition (s args env dst next macro)
  (%cc-arity args 2 nil)
  (%cc-binding-name (car args))
  (%cc-call s (if macro '%publish-macro '%publish-function)
    (list (list 'quote (car args)) (cons '%named-lambda args)) env dst next))

(defun %cc-special-definition (s args env dst next always)
  (let* ((length (%cc-arity args (if always 2 1) 3))
         (name (%cc-binding-name (car args)))
         (init (if (>= length 2) (list 'lambda nil (nth 1 args)) nil)))
    (if (and (= length 3) (not (stringp (nth 2 args)))) (%cc-error))
    (%cc-call s '%control-special (list (list 'quote name) always init) env dst next)))


(defun %cc-loop-write (s symbol binding source next)
  (if (< binding 0)
      (%cc-block s
        (append (%cc-args) (%cc-constant s symbol) (%cc-lit source)
                (%cc-bridge 14) (%cc-advance next)))
      (%cc-write-local s binding source source next)))

(defun %cc-loop-binding (s symbol slot initial saved next)
  (if saved
      (%cc-special-chain s saved 16
        (%cc-value s initial slot (%cc-bind-special s symbol slot next)))
      (%cc-value s initial slot next)))

(defun %cc-count-loop (s spec forms env scope binding slot saved result)
  (let* ((symbol (car spec)) (index-name (gensym)) (limit-name (gensym))
         (index (%cc-slot s)) (limit (%cc-slot s)) (test (%cc-slot s))
         (internal (cons (cons index-name index) (cons (cons limit-name limit) scope)))
         (head (%cc-reserve-block s))
         (step (%cc-expr s (list '1+ index-name) internal index head))
         (body (%cc-body s forms scope (%cc-slot s) step)))
    (let ((check (%cc-test s (list '< index-name limit-name) internal test body result)))
      (%cc-set-block s head
        (append (%cc-args)
                (if (< binding 0) (%cc-constant s symbol) (%cc-lit binding))
                (%cc-lit index) (%cc-bridge (if (< binding 0) 14 10)) (%cc-advance check)))
      (%cc-expr s (nth 1 spec) env limit
        (%cc-loop-binding s symbol slot 0 saved (%cc-value s 0 index head))))))

(defun %cc-list-loop (s spec forms env scope binding slot saved result)
  (let* ((symbol (car spec)) (cursor-name (gensym))
         (cursor (%cc-slot s)) (count (%cc-slot s)) (item (%cc-slot s)) (test (%cc-slot s))
         (internal (cons (cons cursor-name cursor) scope))
         (head (%cc-reserve-block s))
         (body (%cc-body s forms scope (%cc-slot s) head))
         (branch (%cc-branch s test body result))
         (write (%cc-loop-write s symbol binding item branch)))
    (%cc-set-block s head
      (%cc-store test (append (%cc-args) (%cc-lit cursor) (%cc-lit count) (%cc-lit item)
                             (%cc-bridge 19))
        write))
    (%cc-expr s (nth 1 spec) env cursor
      (%cc-call s '%control-dolist-length (list cursor-name) internal count
        (%cc-loop-binding s symbol slot nil saved head)))))

(defun %cc-loop (s args env dst next count)
  (%cc-arity args 1 nil)
  (%cc-arity (car args) 2 3)
  (let* ((spec (car args)) (symbol (%cc-binding-name (car spec)))
         (slot (%cc-slot s))
         (saved (if (%proclaimed-special-p symbol nil) (%cc-slot s) nil))
         (binding (if saved -1 slot))
         (scope (cons (cons symbol binding) env))
         (finish (if saved (%cc-special-chain s saved 17 next) next))
         (result (%cc-expr s (nth 2 spec) scope dst finish)))
    (if count
        (%cc-count-loop s spec (cdr args) env scope binding slot saved result)
        (%cc-list-loop s spec (cdr args) env scope binding slot saved result))))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
