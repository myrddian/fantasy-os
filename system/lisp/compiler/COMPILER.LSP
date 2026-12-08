; Copyright (c) 2026 Enzo Reyes.
; Licensed under the GNU General Public License, version 3 or any later version.
; Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
; See LICENSE for the terms governing use, modification, and redistribution.

; Guest Lisp compiler. Instructions are machine words. An operand of the form
; (kind target) describes a C32M relocation; kind 0 uses a block-local word index.
; Each block uses the CONS-32 C ABI and returns the next logical action.
; State slots: packed blocks, block count, literals, literal count, next frame slot,
; accumulated declarations, and the first entry index of the current definition.
; ENTER 12; save frame, process, and world in the three local words.
(defun %cc-prologue ()
  '(48 12 51 -12 51 -8 51 -4))

(defun %cc-args ()
  '(50 -4 50 -12))

(defun %cc-bridge (id)
  (list 1 (list 2 id) 46))

(defun %cc-lit (word)
  (list 1 word))

; Blocks, literals and templates reserve consecutive slots. Copy a full backing
; vector before publishing its replacement in this compilation's state.
(defun %cc-grow (s field old)
  (let* ((size (length old))
         (new (make-array (+ size size))))
    (copy-vector-range new 0 old 0 size)
    (%vector-set s field new)))

(defun %cc-constant (s value)
  (let ((i (aref s 3)) (literals (aref s 2)))
    (if (= i (length literals)) (setq literals (%cc-grow s 2 literals)))
    (%vector-set literals i value)
    (%vector-set s 3 (+ i 1))
    (list 1 (list 1 i))))

(defun %cc-reserve-block (s)
  (let ((i (aref s 1)) (blocks (aref s 0)))
    (if (= i (length blocks)) (%cc-grow s 0 blocks))
    (%vector-set s 1 (+ i 1))
    (- i (aref s 6))))

(defun %cc-save-block (s block words)
  (%vector-set (aref s 0) (+ (aref s 6) block)
    (%cc-pack-block words))
  block)

(defun %cc-set-block (s block words)
  (%cc-save-block s block (append (%cc-prologue) words '(49 17))))

(defun %cc-block (s words)
  (%cc-set-block s (%cc-reserve-block s) words))

; Forward the incoming world, process, and frame to a bridge. Only the call
; bridge needs process. SWAP/DROP discards it while keeping world and frame.
(defun %cc-tail (id operands)
  (append (if (or (= id 3) (= id 22) (= id 24) (= id 25)) nil '(4 3)) operands (list 14 (list 2 id))))

(defun %cc-tail-block (s id operands)
  (%cc-save-block s (%cc-reserve-block s) (%cc-tail id operands)))

(defun %cc-advance (next)
  (append (%cc-args) (%cc-lit next) (%cc-bridge 2)))

(defun %cc-store (dst value-code next)
  (append (%cc-args) (%cc-lit dst) value-code (%cc-bridge 1) (%cc-advance next)))

(defun %cc-copy (s src dst next)
  (if (= src dst)
      next
      (%cc-block s (%cc-store dst (append (%cc-args) (%cc-lit src) (%cc-bridge 0)) next))))

(defun %cc-slot (s)
  (let ((slot (aref s 4)))
    (%vector-set s 4 (+ slot 1))
    slot))

(defun %cc-slots (s count)
  (let ((slot (aref s 4)))
    (%vector-set s 4 (+ slot count))
    slot))

(defun %cc-local (env name)
  (let ((slot nil))
    (%dolist (entry env)
      (if (eq (car entry) name)
          (if (null slot) (setq slot (cdr entry)))))
    slot))

(defun %cc-value (s value dst next)
  (%cc-tail-block s 20 (append (%cc-lit dst) (%cc-constant s value) (%cc-lit next))))

(defun %cc-lexical-copy (s slot dst next)
  (%cc-tail-block s 21 (append (%cc-lit slot) (%cc-lit dst) (%cc-lit next))))

(defun %cc-write-local (s slot temp dst next)
  (%cc-block s
    (append (%cc-args) (%cc-lit slot) (%cc-lit temp) (%cc-bridge 10)
            (if (= temp dst)
                (%cc-advance next)
                (%cc-store dst (append (%cc-args) (%cc-lit temp) (%cc-bridge 0)) next)))))

(defun %cc-variable (s name env dst next)
  (let ((slot (%cc-local env name)))
    (if (and slot (>= slot 0))
        (%cc-lexical-copy s slot dst next)
        (%cc-block s
          (%cc-store dst
            (append (%cc-args) (%cc-constant s name) (%cc-bridge (if slot 13 5)))
            next)))))

(defun %cc-assignment (s name expr env dst next)
  (let ((slot (%cc-local env name)))
    (if (and slot (>= slot 0))
        (let ((temp (%cc-slot s)))
          (%cc-expr s expr env temp (%cc-write-local s slot temp dst next)))
        (%cc-expr s expr env dst
          (%cc-block s
            (append (%cc-args) (%cc-constant s name) (%cc-lit dst)
                    (%cc-bridge (if slot 14 6)) (%cc-advance (%cc-primary s next))))))))

(defun %cc-assignments (s pairs env dst next)
  (if (null pairs)
      next
      (if (cdr pairs)
          (progn
            (%cc-binding-name (car pairs) pairs)
            (%cc-assignment s (car pairs) (nth 1 pairs) env dst
              (%cc-assignments s (cdr (cdr pairs)) env dst next)))
          (%cc-error 'setq pairs))))

; EQ compares the tagged condition against NIL, then JZ selects the true path.
(defun %cc-branch (s slot yes no)
  (let ((test-code (append (%cc-args) (%cc-lit slot) (%cc-bridge 0) '(1 3 10)))
        (false-code (append (%cc-advance no) '(49 17))))
    (%cc-block s
      (append test-code
        (list 15 (list 0 (+ 8 (length test-code) 2 (length false-code))))
        false-code
        (%cc-advance yes)))))

(defun %cc-primary (s next)
  (%cc-block s (append (%cc-args) (%cc-bridge 12) (%cc-advance next))))

(defun %cc-predicate-name (name)
  (or (eq name 'eq) (eq name '<) (eq name '<=) (eq name '>) (eq name '>=) (eq name '=)))

; Only specialize predicates whose result is consumed solely for its truth.
(defun %cc-test (s form env dst yes no)
  (let ((branch (%cc-branch s dst yes no)))
    (if (and (consp form) (%cc-predicate-name (car form))
             (null (%cc-local-function s env (car form))))
        (let* ((expr (macroexpand form)) (name (car form)) (args (cdr form)))
          (if (and (eq expr form) (= (length args) 2))
              (let* ((first (%cc-slots s 2)) (target (%cc-slot s))
                     (fallback (%cc-tail-block s 22
                       (append (%cc-lit target) (%cc-constant s name) (%cc-lit first) (%cc-lit 2)
                               (%cc-lit dst) (%cc-lit branch))))
                     (test (%cc-tail-block s 26
                       (append (%cc-constant s name) (%cc-lit first) (%cc-lit yes)
                               (%cc-lit no) (%cc-lit fallback)))))
                (%cc-call-arguments s (reverse args) env (+ first 2) test))
              (%cc-core-expr s expr env dst branch)))
        (%cc-expr s form env dst branch))))

(defun %cc-if (s args env dst next)
  (%cc-arity args 2 3 'if)
  (let ((slot (%cc-slot s)))
    (%cc-test s (car args) env slot (%cc-expr s (nth 1 args) env dst next)
                                   (%cc-expr s (nth 2 args) env dst next))))

(defun %cc-body (s forms env dst next)
  (if forms
      (if (cdr forms)
          (%cc-expr s (car forms) env dst (%cc-body s (cdr forms) env dst next))
          (%cc-expr s (car forms) env dst next))
      (%cc-value s nil dst next)))

(defun %cc-let-name (binding site)
  (if (consp binding)
      (progn (%cc-arity binding 1 2 'binding) (%cc-binding-name (car binding) binding))
      (%cc-binding-name binding site)))

(defun %cc-let-bindings (args)
  (%cc-arity args 1 nil 'let)
  (%cc-arity (car args) 0 nil 'let args)
  (car args))

(defun %cc-let (s args env dst next sequential)
  (let* ((bindings (%cc-let-bindings args))
         (body (%cc-body-declarations (cdr args))) (specials (car body))
         (scope env) (inits nil) (names nil) (saved nil))
    (%dolist (binding bindings)
      (let* ((name (%cc-let-name binding bindings))
             (expr (if (consp binding) (nth 1 binding) nil))
             (dynamic (%proclaimed-special-p name specials))
             (slot (%cc-slot s)))
        (if (and (not sequential) (%cc-local names name)) (%cc-error 'duplicate-let bindings))
        (setq bindings (cdr bindings))
        (if (and dynamic (null saved)) (setq saved (%cc-slot s)))
        (setq names (cons (cons name t) names))
        (setq inits (cons (list expr (if sequential scope env) slot (if dynamic name nil)) inits))
        (setq scope (cons (cons name (if dynamic -1 slot)) scope))))
    (if saved (setq next (%cc-special-chain s saved 17 next)))
    (setq next (%cc-body s (cdr body) (%cc-special-scope specials scope) dst next))
    (if (not sequential)
        (%dolist (init inits)
          (if (nth 3 init)
              (setq next (%cc-bind-special s (nth 3 init) (nth 2 init) next)))))
    (%dolist (init inits)
      (if (and sequential (nth 3 init))
          (setq next (%cc-bind-special s (nth 3 init) (nth 2 init) next)))
      (setq next (%cc-expr s (car init) (nth 1 init) (nth 2 init) next)))
    (if saved (%cc-special-chain s saved 16 next) next)))

; Slot 5 holds the last environment with no lexical function bindings until
; %cc-compile publishes the finished definition list there. Scope extension
; conses a new environment, and each compilation owns its state vector.
(defun %cc-local-function (s env name)
  (if (eq env (aref s 5)) nil
      (let ((slot nil) (has-functions nil))
        (%dolist (binding env)
          (let ((key (car binding)))
            (if (and (consp key) (eq (car key) :function))
                (progn
                  (setq has-functions t)
                  (if (and (null slot) (eq (cdr key) name))
                      (setq slot (cdr binding)))))))
        (if (null has-functions) (%vector-set s 5 env))
        slot)))

; A source is a literal (0) or a lexical read (1). Calls, macro forms and
; global/special variable lookup keep their own evaluation entries.
(defun %cc-argument-source (form env)
  (cond ((consp form) nil)
        ((and (symbolp form) (not (eq form nil)) (not (eq form t)))
         (let ((slot (%cc-local env form)))
           (if (and slot (>= slot 0)) (cons 1 slot) nil)))
        (t (cons 0 form))))

(defun %cc-argument-operand (s source)
  (if (= (car source) 0)
      (%cc-constant s (cdr source))
      (%cc-lit (cdr source))))

(defun %cc-argument-pair (s left right dst next)
  (%cc-tail-block s 23
    (append (%cc-lit dst) (%cc-lit (+ (car left) (* 2 (car right))))
            (%cc-argument-operand s left) (%cc-argument-operand s right) (%cc-lit next))))

; Walk the reversed source list while emitting entries that run left to right.
(defun %cc-call-arguments (s remaining env end next)
  (let ((tail remaining) (paired nil))
    (%dolist (arg remaining next)
      (setq tail (cdr tail))
      (if paired
          (setq paired nil)
          (let* ((right (if tail (%cc-argument-source arg env) nil))
                 (left (if right (%cc-argument-source (car tail) env) nil)))
            (setq end (- end 1))
            (if left
                (progn
                  (setq end (- end 1))
                  (setq paired t)
                  (setq next (%cc-argument-pair s left right end next)))
                (setq next (%cc-expr s arg env end next))))))))

(defun %cc-call (s name args env dst next)
  (let* ((local (if (symbolp name) (%cc-local-function s env name) nil))
         (named (and (symbolp name) (null local)))
         (count (%cc-arity args 0 nil)) (target (%cc-slot s)) (start (%cc-slots s count))
         (reader (and named (= count 1) (or (eq name 'car) (eq name 'cdr))))
         (id (if reader (if (eq name 'car) 24 25) (if named 22 3)))
         (operands (append (%cc-lit target) (if named (%cc-constant s name) nil)
                           (%cc-lit start) (%cc-lit count) (%cc-lit dst) (%cc-lit next)))
         (call (if reader
                   (%cc-save-block s (%cc-reserve-block s)
                     (append (%cc-tail id operands) (list (if (eq name 'car) 19 20) 17)))
                   (%cc-tail-block s id operands))))
    (setq call (%cc-call-arguments s (reverse args) env (+ start count) call))
    (cond (named call)
          (local (%cc-lexical-copy s local target call))
          ((and (consp name) (eq (car name) 'lambda))
           (%cc-lambda-expression s (cdr name) env target call))
          (t (%cc-error)))))

(defun %cc-cond (s clauses env dst next)
  (if clauses
      (let* ((clause (car clauses))
             (length (%cc-arity clause 1 nil 'cond clauses))
             (yes (if (> length 1) (%cc-body s (cdr clause) env dst next) (%cc-primary s next)))
             (no (%cc-cond s (cdr clauses) env dst next)))
        (if (cdr clause)
            (%cc-test s (car clause) env dst yes no)
            (%cc-expr s (car clause) env dst (%cc-branch s dst yes no))))
      (%cc-value s nil dst next)))

(defun %cc-and (s args env dst next)
  (if args
      (if (cdr args)
          (%cc-expr s (car args) env dst
            (%cc-branch s dst (%cc-and s (cdr args) env dst next) (%cc-primary s next)))
          (%cc-expr s (car args) env dst next))
      (%cc-value s t dst next)))

(defun %cc-or (s args env dst next)
  (if args
      (if (cdr args)
          (%cc-expr s (car args) env dst
            (%cc-branch s dst (%cc-primary s next) (%cc-or s (cdr args) env dst next)))
          (%cc-expr s (car args) env dst next))
      (%cc-value s nil dst next)))

(defun %cc-lambda-template (s args env dst next name)
  (%cc-arity args 1 nil)
  (let ((names nil) (slots nil) (index (aref s 8)) (templates (aref s 7)))
    (%dolist (binding env)
      (let ((key (car binding)) (slot (cdr binding)))
        (cond ((< slot 0) (setq names (cons (list :dynamic key) names)))
              ((%cc-block-owner-p key)
               (setq names (cons (list :block (nth 1 key)) names)
                     slots (cons (list slot) slots)))
              (t (setq names (cons key names) slots (cons slot slots))))))
    (if (= index (length templates)) (setq templates (%cc-grow s 7 templates)))
    (%vector-set templates index
      (append (list '%template-def index (car args) (reverse names) name) (cdr args)))
    (%vector-set s 8 (1+ index))
    (%cc-block s
      (%cc-store dst
        (append (%cc-args) (%cc-lit index) (%cc-constant s (reverse slots)) (%cc-bridge 11))
        next))))

(defun %cc-lambda-expression (s args env dst next)
  (%cc-lambda-template s args env dst next nil))

(defun %cc-named-function (s name env dst next)
  (let ((local (%cc-local-function s env name)))
    (if local
        (%cc-lexical-copy s local dst next)
        (%cc-block s
          (%cc-store dst (append (%cc-args) (%cc-constant s name) (%cc-bridge 7)) next)))))

(defun %cc-function-read (s args env dst next)
  (if (and args (not (cdr args)))
      (let ((target (car args)))
        (cond ((symbolp target) (%cc-named-function s target env dst next))
              ((and (consp target) (eq (car target) 'lambda))
               (%cc-lambda-expression s (cdr target) env dst next))
              (t (%cc-error))))
      (%cc-error)))

(defun %cc-multiple-list (s args env dst next)
  (if (and args (not (cdr args)))
      (let ((slot (%cc-slot s)))
        (%cc-expr s (car args) env slot
          (%cc-block s
            (%cc-store dst (append (%cc-args) (%cc-lit slot) (%cc-bridge 8)) next))))
      (%cc-error)))

(defun %cc-local-bindings (s args env dst next recursive)
  (%cc-arity args 1 nil)
  (%cc-arity (car args) 0 nil)
  (let ((scope env) (definitions nil) (names nil))
    (%dolist (definition (car args))
      (%cc-arity definition 2 nil)
      (let ((name (%cc-binding-name (car definition))) (slot (%cc-slot s)))
        (if (%cc-local names name) (%cc-error))
        (setq names (cons (cons name t) names))
        (setq scope (cons (cons (cons :function name) slot) scope))
        (setq definitions (cons (list slot name (cdr definition)) definitions))))
    (setq next (%cc-body s (cdr args) scope dst next))
    (%dolist (definition definitions)
      (let ((result (%cc-slot s)))
        (setq next (%cc-lambda-template s (nth 2 definition) (if recursive scope env)
                     result (%cc-write-local s (car definition) result dst next)
                     (nth 1 definition)))))
    next))

; Keep the compiler's own native frame within the descriptor slot limit.
(defun %cc-control-expr (s op args env dst next)
  (cond ((eq op 'setq)
         (%cc-arity args 0 nil)
         (if args (%cc-assignments s args env dst next) (%cc-value s nil dst next)))
        ((eq op '%dotimes-block) (%cc-lexical-block s (list nil (cons '%dotimes args)) env dst next))
        ((eq op '%dolist-block) (%cc-lexical-block s (list nil (cons '%dolist args)) env dst next))
        ((eq op '%dotimes) (%cc-loop s args env dst next t))
        ((eq op '%dolist) (%cc-loop s args env dst next nil))
        ((eq op '%loop-block) (%cc-lexical-block s (list nil (cons '%repeat args)) env dst next))
        ((eq op '%repeat) (%cc-repeat s args env dst next))
        ((eq op 'block) (%cc-lexical-block s args env dst next))
        ((eq op 'return-from)
         (%cc-arity args 1 2) (%cc-return s (car args) (nth 1 args) env dst next))
        ((eq op 'return) (%cc-arity args 0 1) (%cc-return s nil (car args) env dst next))
        ((eq op 'catch) (%cc-catch s args env dst next))
        ((eq op 'throw) (%cc-throw s args env dst next))
        ((eq op 'unwind-protect) (%cc-protect s args env dst next))
        ((eq op 'tagbody) (%cc-tagbody s args env dst next))
        ((eq op 'go) (%cc-go s args env dst next))
        ((eq op '%slot-read) (%cc-lexical-copy s (car args) dst next))
        ((eq op '%implicit-key)
         (%cc-block s
           (%cc-store dst (append (%cc-args) (%cc-lit (car args)) (%cc-bridge 18)) next)))
        ((eq op '%control-scope)
         (%cc-body s (cdr args) (%cc-control-env (car args) env) dst next))
        (t (%cc-call s op args env dst next))))

(defun %cc-core-expr (s form env dst next)
  (if (consp form)
      (let ((op (car form)) (args (cdr form)))
        (cond ((eq op 'quote) (%cc-arity args 1 1 'quote) (%cc-value s (car args) dst next))
              ((eq op 'quasiquote)
               (%cc-expr s (%cc-quasiquote (%cc-qq-operand form) 1) env dst next))
              ((eq op '%primary)
               (%cc-expr s (car args) env dst (%cc-primary s next)))
              ((eq op 'if) (%cc-if s args env dst next))
              ((eq op '%cond) (%cc-arity args 0 nil) (%cc-cond s args env dst next))
              ((eq op '%and) (%cc-arity args 0 nil) (%cc-and s args env dst next))
              ((eq op '%or) (%cc-arity args 0 nil) (%cc-or s args env dst next))
              ((eq op 'function) (%cc-function-read s args env dst next))
              ((eq op 'lambda) (%cc-lambda-expression s args env dst next))
              ((eq op '%named-lambda)
               (%cc-lambda-template s (cdr args) env dst next (car args)))
              ((eq op 'defun) (%cc-native-definition s args env dst next nil))
              ((eq op 'defmacro) (%cc-native-definition s args env dst next t))
              ((eq op 'defvar) (%cc-special-definition s args env dst next nil))
              ((eq op 'defparameter) (%cc-special-definition s args env dst next t))
              ((eq op 'flet) (%cc-local-bindings s args env dst next nil))
              ((eq op 'labels) (%cc-local-bindings s args env dst next t))
              ((eq op 'multiple-value-list) (%cc-multiple-list s args env dst next))
              ((eq op 'progn) (%cc-arity args 0 nil) (%cc-body s args env dst next))
              ((eq op 'let) (%cc-let s args env dst next nil))
              ((eq op 'let*) (%cc-let s args env dst next t))
              (t (%cc-control-expr s op args env dst next))))
      (if (and (symbolp form) (not (eq form nil)) (not (eq form t)))
          (%cc-variable s form env dst next)
          (%cc-value s form dst next))))

(defun %cc-expr (s form env dst next)
  (if (consp form)
      (if (%cc-local-function s env (car form))
          (%cc-call s (car form) (cdr form) env dst next)
          (%cc-core-expr s (macroexpand form) env dst next))
      (%cc-core-expr s form env dst next)))

(defun %cc-parameter-at (s env name site)
  (%cc-binding-name name site)
  (if (null (%cc-local env name))
      (if (and (> (length (symbol-name name)) 0)
               (= (char-code (char (symbol-name name) 0)) 38))
          (%cc-error)
          (cons (cons name (%cc-slot s)) env))
      (%cc-error 'parameter site)))

(defun %cc-lambda-plan (s params captures specials)
  (let ((env captures) (bindings nil) (optional nil) (extended nil) (seen nil))
    (%dolist (param params)
      (cond ((or (eq param '&optional) (eq param '&key))
             (setq optional t extended t))
            ((or (eq param '&rest) (eq param '&body))
             (setq optional nil extended t))
            (t
             (let* ((name (if (consp param) (car param) param))
                    (init (if (consp param) (nth 1 param) nil))
                    (supplied (if (consp param) (nth 2 param) nil))
                    (dynamic (%proclaimed-special-p name specials))
                    (supplied-dynamic (and supplied (%proclaimed-special-p supplied specials)))
                    (previous env) (slot (aref s 4)))
               (if (and (not optional) (consp param)) (%cc-error))
               (setq seen (%cc-parameter-at s seen name params))
               (setq env (cons (cons name (if dynamic -1 slot)) env))
               (if supplied
                   (progn
                     (setq seen (%cc-parameter-at s seen supplied (cdr (cdr param))))
                     (setq env (cons (cons supplied (if supplied-dynamic -1 (1+ slot))) env))))
               (if (or optional dynamic supplied-dynamic)
                   (setq bindings
                     (cons (list slot previous optional init
                                 (if dynamic name nil) (if supplied-dynamic supplied nil))
                           bindings))))))
      (setq params (cdr params)))
    (list (%cc-special-scope specials env) bindings extended)))

(defun %cc-parameter-entries (s reversed next)
  (%dolist (pending reversed next)
    (let ((slot (car pending)))
      (if (nth 5 pending)
          (setq next (%cc-bind-special s (nth 5 pending) (1+ slot) next)))
      (if (nth 4 pending)
          (setq next (%cc-bind-special s (nth 4 pending) slot next)))
      (if (nth 2 pending)
          (let* ((test (%cc-slot s))
                 (init (%cc-expr s (nth 3 pending) (nth 1 pending) slot next))
                 (branch (%cc-branch s test init next)))
            (setq next
              (%cc-expr s (list '%missing-argument-p (list '%slot-read slot))
                (nth 1 pending) test branch)))))))

(defun %cc-capture-env (s names)
  (let ((scope nil))
    (%dolist (name names)
      (setq scope
        (cons (if (and (consp name) (eq (car name) :dynamic))
                  (cons (nth 1 name) -1)
                  (cons name (%cc-slot s)))
              scope)))
    (reverse scope)))

(defun %cc-function (s definition)
  (%cc-arity definition 3 nil)
  (let* ((name (nth 1 definition)) (params (nth 2 definition))
         (source (cdr (cdr (cdr definition)))) (first (aref s 1))
         (kind (cond ((eq (car definition) 'defmacro) 1)
                     ((eq (car definition) '%lambda-def) 2)
                     ((eq (car definition) '%template-def) 3)
                     (t 0)))
         (capture-names (if (= kind 3) (car source) nil))
         (block-name (cond ((= kind 3) (nth 1 source)) ((< kind 2) name) (t nil)))
         (body (%cc-body-declarations (if (= kind 3) (cdr (cdr source)) source)))
         (captures nil) (capture-count 0) (plan nil) (arguments 0))
    (%cc-arity params 0 nil nil (cdr (cdr definition)))
    (if (< kind 2) (%cc-binding-name name))
    (%vector-set s 6 first)
    (%vector-set s 4 0)
    (setq captures (%cc-capture-env s capture-names))
    (setq capture-count (aref s 4))
    (setq plan (%cc-lambda-plan s params captures (car body)))
    (setq arguments (- (aref s 4) capture-count))
    (%cc-reserve-block s)
    (let* ((value (%cc-slot s))
           (end (%cc-tail-block s 4 (%cc-lit value)))
           (scope (if block-name
                      (cons (cons (list :block block-name :owner) (%cc-slot s)) (car plan))
                      (car plan)))
           (body-entry (%cc-body s (cdr body) scope value end))
           (start (%cc-parameter-entries s (nth 1 plan) body-entry)))
      (%cc-save-block s 0 (%cc-tail 2 (%cc-lit start))))
    (let ((signature (list name first (- (aref s 1) first) arguments (aref s 4))))
      (cond ((= kind 3) (append signature (list kind (if (nth 2 plan) params t) capture-count)))
            ((nth 2 plan) (append signature (list kind params)))
            ((not (= kind 0)) (append signature (list kind)))
            (t signature)))))

(defun %cc-template-definitions (s index reversed)
  (if (< index (aref s 8))
      (%cc-template-definitions s (1+ index)
        (cons (%cc-function s (aref (aref s 7) index)) reversed))
      reversed))

(defun %cc-compile (forms)
  (let ((s (vector (make-array 128) 0 (make-array 128) 0 0 nil 0 (make-array 32) 0))
        (definitions nil))
    (%dolist (form forms)
      (if (or (eq (car form) 'defun) (eq (car form) 'defmacro)
              (eq (car form) '%lambda-def))
          (setq definitions (cons (%cc-function s form) definitions))
          (%cc-error)))
    (%vector-set s 5 (reverse (%cc-template-definitions s 0 definitions)))
    s))

; SPDX-FileCopyrightText: 2026 Enzo Reyes
; SPDX-License-Identifier: GPL-3.0-or-later
