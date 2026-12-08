<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 Lisp language v1 proposal

This Common Lisp subset is the text-console application language of Phase 5e. The supported
constructs and deliberate limits are below. An implementation provides the same results when
running interpreted bootstrap code and native code in the supported common subset.
[ADR 0018](../../docs/adr/0018-lisp-world.md) · [Object layout](../../docs/superpowers/specs/2026-11-27-lisp-world-design.md#words-storage-and-allocation)

## Reader and values

- Source is UTF-8. Unescaped ASCII symbol letters fold to uppercase. Backslash quotes one
  symbol character and vertical bars quote a symbol-name span. `;` starts a comment through the
  line ending. Read proper and dotted lists, signed decimal and `#x` integers,
  strings with backslash quoting, simple vectors `#(...)`, character names `#\Space` and
  `#\Newline`, and single-scalar character literals. Accept `'`, `#'`, backquote, comma and
  comma-at. The fixed reader supports only these dispatch forms. Malformed input, unsupported
  syntax and unrepresentable literals signal `reader-error`.
- There is a user package with the standard subset bindings and a separate keyword namespace.
  `:NAME` interns a self-evaluating constant. Simple symbol names and keywords provide the
  package syntax. `GENSYM` makes an uninterned symbol. `NIL` is the empty list and false.
  Every other value is true, with `T` the canonical true value.
- Values include signed fixnums from −536,870,912 through 536,870,911, conses, symbols,
  Unicode scalar characters, strings, simple vectors, byte vectors, hash tables, structures,
  closures and signed 16.16 fixed-point objects. The unbound and EOF markers are internal.
- `CAR` and `CDR` accept conses and `NIL`. `RPLACA` and `RPLACD` require a mutable cons.
  Accessors signal `type-error` on the wrong kind and an index condition on out-of-range use.
  Strings index Unicode scalars. Byte-vector elements are fixnums in `0..255`.
  [Common Lisp CAR and CDR](https://www.lispworks.com/documentation/HyperSpec/Body/f_car_c.htm)

## Bindings, functions and control

| Form | Semantics |
| --- | --- |
| `QUOTE`, `IF`, `PROGN` | Quote data, conditional with optional else defaulting to `NIL`, and left-to-right sequencing with the last form's values |
| `LET`, `LET*`, `SETQ` | Parallel and sequential lexical bindings, and assignment to the applicable binding |
| `LAMBDA`, `FUNCTION`, `DEFUN` | Lexical closures, capture of named or lambda function objects, and native global definition |
| `FLET`, `LABELS` | Local function bindings, with names in scope in the definitions for `LABELS` |
| `BLOCK`, `RETURN-FROM` | Lexical named exit delivering values to an active block |
| `TAGBODY`, `GO` | Lexical local labels and transfer within an active tagbody, which returns `NIL` normally |
| `CATCH`, `THROW` | Dynamic exit selected by the innermost matching `EQL` tag |
| `UNWIND-PROTECT` | Evaluate cleanups left to right on normal or nonlocal departure |
| `DEFVAR`, `DEFPARAMETER` | Make a name special. `DEFVAR` initializes only an unbound name when given an initializer. `DEFPARAMETER` always assigns |

Compiled bodies of named functions and macros have an implicit block with that name. The block
is active in the body and begins after evaluation of any parameter initializer.
Variables and functions occupy separate namespaces. Special variables bind dynamically per Lisp
process. Parameters and `LET` bind proclaimed special variables dynamically. The supported
`DECLARE (SPECIAL ...)` clause marks bindings in a function or binding body. Assignment to an
unbound special installs its current binding or global value. Reading an unbound variable or
calling an undefined function signals the corresponding condition.

Required positional parameters may be followed by `&OPTIONAL`, `&REST` and `&KEY` in that order.
Optional and keyword parameters support initializer and supplied-p variables. Initializers
run in parameter order with earlier bindings in scope. The rest list is in call order and
contains the keyword pairs when both `&REST` and `&KEY` are present.
Keyword names default to the parameter name in the keyword namespace. Missing required arguments,
extra arguments without an accepting parameter, unknown keys and malformed keyword pairs signal
`program-error`. For duplicate keys use the leftmost value. `FUNCALL` and `APPLY` dispatch a
function or a function-name symbol. `APPLY` splices its final proper list. Evaluation of operands
is left to right. A closure holds its lexical captures, including shared mutable bindings.

Returns may carry zero or more values. Single-value contexts use the primary value, or `NIL`
when absent. `VALUES`, `VALUES-LIST`, `MULTIPLE-VALUE-BIND`, `MULTIPLE-VALUE-LIST` and
`MULTIPLE-VALUE-PROG1` expose that convention. Missing binding values are `NIL`, excess values
are discarded by the binding, and nonlocal value transfers preserve order. Cleanups discard
their own normal values. A new nonlocal transfer in a cleanup supersedes the transfer that
entered it. Unwinding executes each pending cleanup at most once. Transfers to expired lexical
targets or missing dynamic exit tags signal `control-error`.

`DEFUN` and `DEFMACRO` publish a new binding only after successful compilation. The cold
compiler seed load is the interpreted exception. Named global calls observe the currently
published function cell. A function object already captured and an activation already entered
keep their definition. Failed compilation signals a condition and preserves the earlier binding. When a compiled
form evaluates a nested definition, it publishes the resulting closure at that point.

## Running programs

`run lisp SOURCE [ARG...]` compiles the file and runs it in a fresh native world as a guest task.
The shell also accepts `FILE.LSP [ARG...]` or `run FILE.LSP [ARG...]` for this mode. `*ARGV*` is a special
variable whose initial value is a list of the supplied source path followed by the
arguments, all as strings. File paths are resolved in the task's current directory.
`lisp -- SOURCE [ARG...]` ends option parsing before the source path.

The native module is compiled before program forms execute. Subsequent invocations reuse a
valid module for the current source and toolchain versions. Top-level macro definitions are
available for compile-time expansion. Program entry runs top-level forms in source order
with the normal scheduler. A foreground
program can read the console with `(read)` and use Lisp worker processes. Evaluation
does not echo values or enter the debugger. The task exits 0 when evaluation completes,
or prints an error and exits 1 at the first unhandled error. `run lisp` with no source
starts the interactive world. `run lisp --repl SOURCE...` loads startup sources into a
bootstrap REPL, and `--seed` and `--bootstrap` retain their compiler boot behavior.

## Workbench commands

At the REPL, `:describe NAME` prints the symbol's kind, implementation, and argument
information when the runtime has it. `:find-definition NAME` prints the absolute FAT path,
1-based line and Unicode scalar column, and FAT change stamp of a direct top-level `DEFUN`
or `DEFMACRO` loaded from source in this session. `:describe` also prints that location and
any leading documentation string from that definition's source. A location is current when
the disk entry still has the loaded stamp and stale otherwise. Republishing a definition
without an attributable source clears the old location. Built-ins, cached modules, and
restored bands may lack locations. Location records are session data.

From the guest shell, `run lisp --batch SOURCE [REPORT]` starts a fresh native world and
evaluates a UTF-8 source file of up to 64 KiB in order. It stops at the first read error or
unhandled evaluation error without entering the debugger. Source evaluation cannot block
waiting for input or another process. On success it prints the primary value of the last
form, or `NIL` for an empty file. Its `*ARGV*` contains only the source path. It exits 0 for
success and 1 for failure.

If given, `REPORT` names a separate guest file which receives UTF-8 JSON. Schema 1 includes
`schema`, `ok`, `source` (absolute path), `sourceVersion` (the FAT stamp or `null` if the source
could not be loaded), and `forms` (the number of completed forms). A successful report has
`result` as printed Lisp. A failure has `stage` (`startup`, `file`, `read`, or `eval`), `error`,
and `line` and `column` when a form was located. Result and error text are previews of up to
512 UTF-8 bytes. `truncated` indicates that the byte limit was reached. Failure to write the
report also exits 1. A report under `/WORK` is available through the guest workspace bridge.

## Macros and structures

`DEFMACRO` receives unevaluated operands. Its initial lambda-list subset supports required,
optional and rest operands, including `&BODY` as the rest spelling. Backquote supports nested
quasiquote, unquote and proper-list splicing. `MACROEXPAND-1` expands one outer macro and
`MACROEXPAND` repeats until the outer form ceases to be a macro call. Both return the expansion
and a second flag. Global macro lookup is the public `MACROEXPAND` environment. The compiler
also respects lexical function shadowing when expanding a form inside its scope.
[Common Lisp macro expansion](https://www.lispworks.com/documentation/HyperSpec/Body/f_mexp_.htm)

The provided macros are `WHEN`, `UNLESS`, `COND`, `CASE`, `AND`, `OR`, `DOLIST`, `DOTIMES`,
`LOOP`, `SETF`, `INCF` and `PUSH`. `CASE` uses `EQL` for its literal keys and accepts a final
`T` or `OTHERWISE` clause. `LOOP` supports a repeated body with an implicit block named `NIL`.
`RETURN` is shorthand for `RETURN-FROM`
to that name. The list and count macros also establish a `NIL` block. `SETF` supports variables,
`CAR`, `CDR`, `AREF`, `CHAR`, `BYTE-REF`, `GETHASH` and generated struct accessors. Place operands
are evaluated once in source order, including for the modifying macros.

`DEFSTRUCT` accepts a name and named slots with optional default forms. It installs `MAKE-NAME`,
`NAME-P`, `COPY-NAME`, and one `NAME-SLOT` accessor per slot. Constructors accept slot keywords,
evaluate omitted default forms at construction and default absent initializers to `NIL`.
`DEFSTRUCT` creates an exact type with a tagged descriptor and named slots. Incompatible layout
redefinition within a world signals `program-error`. `DEFMETHOD` specializes only the first
required argument on an exact struct type and may have one unspecialized fallback.
A call selects the current exact method or the
fallback, or signals a missing-method condition. Publish changes to the dispatch closure and its
captured method table together through its function cell. The captured table is ordinary Lisp data
and persists with the closure.

## Data operations and arithmetic

`COPY-BYTE-VECTOR-RANGE`, `COPY-STRING-RANGE` and `COPY-VECTOR-RANGE` take destination,
destination index, source, source index, and count. The corresponding `FILL-…-RANGE` forms take
destination, index, value, and count. Each returns the destination. Ranges allow an empty slice
at the end of an object and use memmove ordering for overlap. All sequence and range checks
precede a mutation. Byte fills accept a fixnum from 0 through 255, string fills accept a Unicode
scalar character, and vector fills accept any Lisp value.

On the v5.1 runtime, byte and string transfers use the corresponding native block operations on
their checked untagged payloads. Vector operations apply the collector's write barrier to each
changed slot. The legacy runtime uses scalar transfers with the same Lisp contract.

`COPY-BYTE-RECT` and `FILL-BYTE-RECT` treat byte vectors as 2D byte arrays, for sprite and tile
editors: a rectangle is `width` bytes in each of `rows` rows, the first at a start index and each
next row `stride` bytes on. `COPY-BYTE-RECT` takes destination, destination start, destination
stride, source, source start, source stride, width, rows and an optional key byte, and skips
source bytes equal to the key when one is given. `FILL-BYTE-RECT` takes destination, start,
stride, a byte value from 0 through 255, width and rows. Each returns the destination. A zero
width or zero rows changes nothing. Otherwise a stride below the width is an `index-error`, and
so is a rectangle that leaves its vector. Rectangles in one vector whose spans meet are copied in
address order, as memmove would, when their strides are equal, and are an `index-error`
otherwise. All checks precede a mutation. On CONS-32 the transfers are `MOVER`, `MOVEK` and
`FILLR` through `cons32_block.h` ([ADR 0029](../../docs/adr/0029-fast-block-operations.md)),
except an overlapping copy, which uses a byte loop.

- `EQ` compares value identity. `EQL` also compares fixed-point values of the same numeric
  type by payload. `EQUAL` compares cons trees and strings structurally and otherwise uses
  `EQL`. Traversals detect cycles and signal a condition for a cyclic structural comparison
  that cannot be resolved by identity. `EQUAL` hash keys must have an acyclic comparison
  structure and stay structurally stable while in the table.
- Supply the list, predicate, string and sequence primitives needed by the seed compiler,
  including `CONS`, `LIST`, `LIST*`, `APPEND`, `REVERSE`, `LENGTH`, `NTH`, `NULL`, `NOT`,
  `ATOM`, `CONSP`, `SYMBOLP`, `NUMBERP`, `AREF`, `CHAR`, `VECTOR`, `MAKE-ARRAY` for rank one,
  `MAKE-BYTE-VECTOR`, `BYTE-REF`, `SYMBOL-NAME`, `INTERN` and `GENSYM`.
- `MAKE-HASH-TABLE` supports tests `EQ`, `EQL` and `EQUAL`. `GETHASH` returns a value or its
  default plus a presence flag. `SETF` inserts or replaces. `REMHASH`, `CLRHASH` and
  `HASH-TABLE-COUNT` provide deletion, clearing and count. Persist entries in insertion order.
- `+`, `-`, `*`, `/`, `1+`, `1-`, comparisons, `TRUNCATE`, `MOD`, `ASH`, `LOGAND`, `LOGIOR`,
  `LOGXOR` and `LOGNOT` support fixnums. Check the mathematical result before boxing. Integer
  overflow signals `fixnum-overflow`. A zero divisor signals `division-by-zero`. `/` requires
  an exactly representable integer result in this subset, with `arithmetic-error` for a
  nonintegral result. `TRUNCATE` returns quotient toward zero and remainder. `MOD` returns a
  remainder with the divisor's sign when nonzero.
- `FX` converts a fixnum to signed 16.16, and `FX-TRUNCATE` converts back toward zero. `FX+`,
  `FX-`, `FX*` and `FX/` act on signed 16.16 operands. Products and quotients use a wide
  intermediate and truncate toward zero when reducing to the 16.16 grid. Check the final raw
  value against the signed 32-bit range. The core can use unsigned 16-bit limbs in C.
- `FX-SIN` and `FX-COS` accept a fixed-point angle in turns. Reduce it modulo one turn, then
  take the lower index in a 1,024-sample sine cycle. Cosine shifts by 256 samples modulo
  1,024. Each sample is the nearest raw 16.16 sine value, ties to even, with exact cardinal
  points. The checked-in integer samples or their guest reproduction are build inputs.

## Conditions and console

Conditions carry a kind, report and tagged fields. `CONDITION` includes `WARNING` and
`SERIOUS-CONDITION`. The latter includes `STORAGE-CONDITION` and `ERROR`. Error kinds include
`TYPE-ERROR`, `PROGRAM-ERROR`, `CONTROL-ERROR`, `UNBOUND-VARIABLE`, `UNDEFINED-FUNCTION`,
`ARITHMETIC-ERROR`, `READER-ERROR` and `FILE-ERROR`. `DIVISION-BY-ZERO` and `FIXNUM-OVERFLOW`
specialize `ARITHMETIC-ERROR`. A handler matches the named kind and its subtypes.

`MAKE-CONDITION` constructs a supported kind, with optional `:REPORT` string and
`:FIELDS` vector. `CONDITION-KIND`, `CONDITION-REPORT` and `CONDITION-FIELDS` expose
the three fields. `ERROR`, `SIGNAL` and `WARN` accept a condition
or a format-control string with arguments. `SIGNAL` calls matching dynamic handlers and returns
`NIL` if they return normally and none transfers control. `ERROR` enters the interactive
debugger when unhandled. `WARN` offers `MUFFLE-WARNING`, prints the warning when it proceeds,
and returns `NIL`.

`HANDLER-BIND` invokes callbacks in the signalling context, most recent binding first. Its
current group is inactive during its handler's call. `HANDLER-CASE` transfers to the selected
clause after unwinding. `RESTART-CASE` establishes dynamic named alternatives with parameter
lists. `INVOKE-RESTART` selects the innermost active matching name in the current process and
transfers to its clause, running intervening cleanups. An absent restart signals `control-error`.
The REPL lists available restart names and up to eight attached logical frames. It offers
`ABORT` for each top-level form. An active named `ABORT` takes precedence over the top-level
restart. At `DEBUG>`, enter the printed restart name, including any vertical bars or escapes,
and an optional argument list. The built-in `USE-VALUE` takes one datum as a replacement for
checked pair access or division. The argument list and replacement are read as data.
`--no-debugger` reports unhandled errors directly for batch use.
The test primitive `%NATIVE-DIVIDE` accepts two fixnums and executes the guarded native divide
leaf from the foreground REPL, including the kernel's reason-9 recovery on a zero divisor.
Ordinary `/` checks the divisor before operating.
[Common Lisp condition types](https://www.lispworks.com/documentation/HyperSpec/Body/09_aa.htm)

`READ`, `PRINT`, `PRIN1`, `PRINC` and `FORMAT` operate through the guest console and supported
string I/O. `FORMAT` accepts `~A`, `~S`, `~D`, `~X`, `~%` and `~~`, with `T` for the console and
`NIL` for a returned string. Integer formatting uses the fixnum value. The readable printer
escapes supported strings and symbols and signals when a value exceeds its readable subset.
Debug output uses bounded summaries for cycles and other opaque values. Supported ordinary
acyclic literal data round-trips through the reader.

The extension provides `SAVE-WORLD` at a top-level quiescent boundary and a guest session
entry for warm boot. The bootstrap exposes four process operations inside one world.
`%SPAWN` takes a function designator and arguments and returns a positive process ID.
A worker starts with its own dynamic binding chain. `%YIELD` gives other ready processes
a turn and returns `NIL`. `%SLEEP` adds its nonnegative millisecond argument to the
sampled kernel clock, waits until that deadline and returns `NIL`. `%JOIN` waits for a worker, returns its primary value or
signals its error, and consumes the process ID. A worker may have one joiner at a time.
A self-join or cyclic join signals `control-error`. These bootstrap operations use a FIFO
ready queue and run workers while the REPL waits for input. Kernel foreign calls use typed runtime bridges. Ratios, bignums, floats, complex
numbers, full CLOS, general packages, pathnames, custom readtables and external threads lie
outside this version. [World bands](../lisp/band-v1.md)

### Interactive text applications

`(console-event)` waits in the foreground Lisp process for the next raw kernel
console event and returns its word as a fixnum. Other ready Lisp processes can
run during the wait. `(console-pending-p)` tests the event queue without consuming
an event. `(console-size)` returns a dotted pair of width and height.
`(console-row y string attr)` replaces a row, clipping or space-padding to the
console width and mapping Unicode to console glyphs with a question-mark fallback.
A fourth argument can supply the string already displayed with that attribute,
so the console only writes cells whose characters changed.
`(console-cursor x y)` moves the cursor and `(console-clear)` clears the console.
These three output operations return NIL.

`(read-text-file path)` returns a Unicode string decoded from up to 32768 UTF-8
bytes or a negative kernel status. Directories, invalid UTF-8 and oversized files
give -4. `(write-text-file path string)` encodes UTF-8 and creates or replaces the
file. It returns zero on success or a negative status, including -4 for an
oversized encoding. Both calls preserve newlines and embedded NUL characters in
the contents. Paths follow the calling task's guest working directory.

`(make-string n)` allocates a mutable string of n U+0000 characters under the same
length bound as a simple vector. `(string-search needle text start end from-end)`
returns the first match's scalar index within the half-open range, the last match
when from-end is true, or NIL. An empty needle matches at start or end respectively.
`(eval form)` evaluates in the null lexical environment and the current process's
dynamic environment, preserving the form's multiple values.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
