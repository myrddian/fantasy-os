<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# HolyC32 language v1

HolyC32 is CONS-32's own systems language: HolyC-flavoured, tied to this machine, and an easy way into C ([ADR 0010](../../docs/adr/0010-phase5a-platform-and-compiler.md)). It is C mode plus the additions in this file. C mode is the freestanding C99 subset of `cons32cc`: no floating point, no `long long`, no VLAs, and the type sizes of the [C calling convention](../abi/c-calling-v1.md). Everything C mode accepts, HolyC32 accepts with the same meaning, except for the four changes listed under [changes to C meanings](#changes-to-c-meanings).

Grammar fragments use the C99 grammar's nonterminals. `[x]` is optional and `x...` repeats. Each section ends with how the addition maps to C semantics and code, and the [last section](#c-mode) says what C mode does with it.

## Dialect selection

- A file whose path ends in `.HC` is HolyC32. Any other file is C.
- `-HC` makes every input file HolyC32, and `-std=c` makes every input file C.
- Files included with `#include` are read in the dialect of the file being compiled.
- The runtime (`compiler/runtime/*.c`) is always compiled as C, even with `-HC`.
- One program may mix both dialects. The files share one set of external names, so a HolyC32 file can call C functions and use C declarations, and a C file can call a HolyC32 function through an ordinary C declaration.

The lexer differs in two places in HolyC32. `@` is a punctuator, and a number stops before `..`, so `1...5` is the three tokens `1`, `...` and `5`.

## Reserved words

These words are reserved in a HolyC32 file and must not be used as identifiers. The parser reads each one as its keyword wherever the keyword can start a construct: a type name in a declaration, `device` and `interrupt` at the start of a declaration, `asm` before `{`.

`U0` `U8` `I8` `U16` `I16` `U32` `I32` `Bool` `class` `device` `interrupt` `asm`

The intrinsic names `Fix`, `Unfix`, `Tag`, `Cons`, `Car`, `Cdr` and `SetInterruptHandler` are built in when they are followed by `(` and no declaration of that name is visible. A visible declaration of the same name wins.

The [C builtins](c-builtins-v1.md), `__builtin_ei`, `__builtin_di`, `__builtin_setivec`, `__builtin_settvec`, `__builtin_switch_context` and the `__interrupt` specifier, are accepted in HolyC32 as in C, and so are the [source tags](#source-tags) `__shared` and `__device`.

`Print` is the runtime's `int Print(const char *fmt, ...)`. A print statement declares it implicitly at file scope when no function named `Print` is visible, so a HolyC32 file needs no header to print.

## Types

| Type name | Meaning | Size |
| --- | --- | --- |
| `U0` | `void` | — |
| `U8` | `unsigned char` | 1 |
| `I8` | `char` (signed) | 1 |
| `U16` | `unsigned short` | 2 |
| `I16` | `short` | 2 |
| `U32` | `unsigned int` | 4 |
| `I32` | `int` | 4 |
| `Bool` | `_Bool` | 1 |

A type name is a complete type specifier. It does not combine with `unsigned`, `long` or another specifier, but it takes qualifiers: `const U8 *s`, `volatile U32 count`.

`class` is a synonym for `struct`. It names the same tag space, so `class P` and `struct P` are the same type.

```c
class Point {
    I16 x;
    I16 y;
};

U0 Move(class Point *p, I16 dx)
{
    p->x += dx;
}
```

## Changes to C meanings

1. **Empty parameter lists.** `U0 F()` declares a function with no parameters, as `void F(void)` does in C. C reads `()` as "parameters unspecified".
2. **Character pointers.** `U8 *` and `I8 *` (`char *`) convert to each other implicitly, in assignment, initialization, arguments and return. HolyC strings are `U8 *`, but a string literal still has type `char[N]`, so `U8 *s = "hi";` and `Print(s)` both work. Qualifiers are still checked: `const U8 *` does not convert to `U8 *`.
3. **A function name not followed by `(` is a call** when the function can be called with no arguments. See [calls without parentheses](#calls-without-parentheses). `&F` is the address.
4. **Statements at file scope** are allowed. See [top-level statements](#top-level-statements-and-program-start).

## Print statement

```
print-statement:
    string-literal [, assignment-expression]... ;
```

A statement that starts with a string literal is a call of `Print` with the literal and the expressions as its arguments, and its result is discarded. Adjacent literals join as in C first.

```c
"Hello, HolyC32!\n";             /* Print("Hello, HolyC32!\n"); */
"%d * %d = %d\n", n, 7, n * 7;   /* Print("%d * %d = %d\n", n, 7, n * 7); */
```

The formats are Print's: `%d %u %x %c %s %%` with a width and the `-` and `0` flags. The arguments get the default argument promotions of a variadic call.

**Code:** an ordinary variadic call of `Print` (c-calling-v1). The text goes to the text console.

## Default arguments

```
parameter-declaration:
    declaration-specifiers declarator [= assignment-expression]

argument-expression-list:
    [assignment-expression] [, [assignment-expression]]...
```

A parameter may have a default in any position. The default must be an integer or address constant, such as `3`, `'x'`, `"text"` or `&table`. It is converted to the parameter's type when it is declared.

A call may leave any argument position empty, and it may leave out trailing arguments. Each position, from the first to the last parameter, is filled as follows:

- An argument that is written is used.
- An empty or missing position takes the parameter's default.
- An empty position whose parameter has no default is an error: "argument N of 'F' has no default value".
- A missing trailing position whose parameter has no default leaves the call short, which is the usual argument count error.
- An empty position past the last parameter is an error: "too many arguments: 'F' takes N", or "argument N of 'F' has no default value" for a variadic function.

```c
I32 F(I32 a = 1, I32 b = 20, I32 c = 300);

F(4, , 6);   /* F(4, 20, 6) */
F(, , 9);    /* F(1, 20, 9) */
F(7);        /* F(7, 20, 300) */
F();         /* F(1, 20, 300) */
```

The defaults belong to the function type that the call sees. A later declaration that gives no defaults keeps the earlier declaration's defaults, so a prototype with defaults can be followed by a definition that repeats none. When two declarations both give defaults, the later one applies.

**Code:** the defaults are inserted at the call site. A call with defaults is the same call with every argument written out.

## Calls without parentheses

A name of a function that is not followed by `(` is a call with no arguments when every parameter has a default, or when the function has none:

```c
U0 Beep();
I32 Add(I32 a = 1, I32 b = 2);

Beep;            /* Beep(); */
r = Ten + Add;   /* r = Ten() + Add(1, 2); */
```

- `&F` is the address of F, as in C, and never calls it. A function pointer is written `fp = &F;`.
- A function with a required parameter cannot be named bare: "'G' needs arguments; write &G for its address".
- An interrupt handler is never called this way. Its bare name stays a function designator, as `SetInterruptHandler(Name)` needs.

**Code:** an ordinary call.

## Case ranges

```
labeled-statement:
    case constant-expression ... constant-expression : statement
```

`case LO ... HI:` labels every value from LO to HI inclusive. It is the same as writing `case LO: case LO+1: ... case HI:`, so fall-through, `break`, duplicate detection and jump tables behave as for single cases.

```c
switch (c) {
case 'a' ... 'z':
    return 1;
case '0' ... '9':
    return 3;
}
```

- LO and HI are integer constant expressions. They are compared in the signedness of the promoted controlling expression.
- HI below LO is an error: "empty case range LO ... HI".
- A range of more than 4,096 values is an error.
- A value that another case already has is the usual "duplicate case value" error, reported once per range.

**Code:** one case per value, then the switch lowering of c-calling-v1's code generator: a jump table when the cases are dense, otherwise a compare chain.

## Top-level statements and program start

At file scope, anything that does not start a declaration is a statement. A declaration starts with a storage class, `inline`, `_Static_assert`, a type specifier or qualifier, a typedef name, `device` or `interrupt`. So a call, an assignment, a print statement, a block, a loop, a `switch` or an `asm` block can appear between declarations:

```c
I32 trace;

U0 Step(I32 d) { trace = trace * 10 + d; }

Step(1);
"first\n";
for (I32 k = 2; k <= 3; k++)
    Step(k);
```

- Declarations between top-level statements stay file-scope declarations, with C's rules. An object's initializer must still be constant, so `I32 x = F();` is an error. Write `I32 x; x = F();`.
- A file's top-level statements form one routine. Locals declared inside them (in a block or a `for`) are that routine's locals. Labels and `goto` work across the file's top-level statements.
- `return` at file scope is an error: "return outside a function".

**Program start** ([c-calling-v1, startup](../abi/c-calling-v1.md#startup)) clears BSS, sets up the heap, selects text mode and clears the console, then:

1. runs the top-level statements of every file, file by file in the order the files are given on the command line, each file's statements in source order
2. calls `main` if a file defines it, with no arguments (`argc` 0, `argv` NULL when it has those parameters)

The halt state follows `main`'s return value, or 0 when the program has no `main`. HALT leaves that value as TOS.

**Code:** each file with top-level statements gets an internal routine `__cc_unit_toplevel` (label `__S<id>___cc_unit_toplevel`), an ordinary function with no parameters. The code generator defines `__cc_toplevel`, which the runtime's start file calls, as `CALL` of each file's routine in command-line order, then `RET`. A struct-returning call in a top-level statement gets its hidden result buffer in the routine's frame, as in any function.

## Devices

```
device-declaration:
    device declaration-specifiers declarator @ constant-expression ;
```

A device declaration names an lvalue at a fixed address:

```c
device U32 TEXT_MODE @ 0xF0056000;
device U8 TEXT_RAM[4800] @ 0xF0057000;

TEXT_MODE = 1;
TEXT_RAM[2 * (80 * y + x)] = 'A';
```

- The object is implicitly `__device` ([source tags](#source-tags)), element by element for an array: every read and write is a bus access, in program order.
- The address is an integer constant expression. It must be a multiple of the type's alignment: "device address 0x... is not aligned for its type".
- The type must be a complete object type. A function type, a missing `@ ADDR` and an initializer are errors.
- One declarator per declaration.
- A device has no storage in the program and no linkage. It may be declared at file scope or in a block, and its name follows the usual scope rules. Two files may declare the same device.
- `&TEXT_MODE` is the constant address, usable in a static initializer: `volatile U32 *mode = &TEXT_MODE;`.
- The access width follows the type. Device registers accept only full-word access ([native-v2, memory access](../isa/native-v2.md#memory-access)), so a register is declared `U32` or `I32`, while byte windows such as text RAM may be `U8`.

**Code:** the same as an extern object placed at the address. Its symbol is bound to the address and never emitted. -S writes the operand as the number, with the name in a comment.

## Source tags

The type qualifiers `__shared` and `__device` mean in HolyC32 what they mean in C
([C builtins, source tags](c-builtins-v1.md#source-tags)), with the same rules for combinations,
pointer targets and members:

```c
__shared I32 ticks;          // written by an interrupt handler or another task
I32 *__shared cursor;        // the pointer itself is shared
class Queue { __shared U32 head; U32 size; };
U32 Status(__device U32 *reg) { return *reg; }
```

Untagged objects may have their values reused within a straight line; `__shared`, `__device` and
`volatile` objects are read at every use. A [device declaration](#devices) is a `__device` object.

## Interrupt handlers

```
interrupt-definition:
    interrupt declaration-specifiers declarator compound-statement

interrupt-prototype:
    interrupt declaration-specifiers declarator ;
```

```c
__shared I32 ticks;

interrupt U0 TimerTick()
{
    IRQ_ACK = 1;
    ticks++;
}

SetInterruptHandler(TimerTick);
```

- `interrupt` applies only to a function declared at file scope: a definition, or a prototype such as `interrupt U0 Tick();`, which lets the handler be installed before it is defined. It takes no parameters and returns `U0`. Each violation is reported at the declaration: "'interrupt' applies only to functions", "interrupt handler 'X' must be defined (declared) at file scope", "... cannot take parameters", "... must return U0".
- Every HolyC32 declaration of a handler must say `interrupt`, and an ordinary function's must not: "conflicting declarations of 'X': ...". A C file cannot say `interrupt`. Its prototypes of a handler that say [`__interrupt`](c-builtins-v1.md#interrupt-handlers) are compared, and its other prototypes (`void X(void);`) are not, but a C *definition* without `__interrupt` counts as a declaration without `interrupt`: a C definition of X and a HolyC32 `interrupt` declaration of X are an error "conflicting declarations of 'X'", in either file order, reported at the declaration that comes second.
- A handler cannot be called directly, from HolyC32 or from C, whatever the order of the files: every call whose callee is a named interrupt handler, also through `*`, `&` or a cast as in `(*X)()`, is an error at the call, "cannot call interrupt handler 'X' directly; install it with SetInterruptHandler or __builtin_setivec". The check runs once every file is parsed, so a C file that declares `void X(void);` and calls it is rejected even when it comes before the HolyC32 file that defines the handler. Taking the address (`&X`, or `X` decaying in C) stays legal.
- Calling a handler through any expression the compiler cannot resolve to the function is undefined behaviour, for example `(0, Tick)()`, `(c ? Tick : Tick)()` or a function pointer variable. Only a call whose callee is the handler's name, possibly under `*`, `&` or a cast, is detected. The handler's `IRET` pops the caller's return address as an interrupted NPC and sets IE.
- `SetInterruptHandler(Name)` installs a handler: the argument is a handler's name or `&Name`. Anything else is an error: "'SetInterruptHandler' needs an interrupt handler". The call has type `U0`.
- The handler runs with interrupts disabled. It must acknowledge its source at the interrupt controller ([peripherals v2](../devices/mmio-v2.md#interrupt-controller)). Interrupts are enabled and disabled with `asm { EI }` and `asm { DI }`, or with `__builtin_ei()` and `__builtin_di()`.
- A handler may call ordinary functions. Data it shares with the interrupted program must be `__shared` (or `volatile`): the compiler reuses what it read from an untagged object ([value reuse](../abi/c-calling-v1.md#value-reuse)).

**Code:** [c-calling-v1, interrupt handlers](../abi/c-calling-v1.md#interrupt-handlers): `ENTER m`, the body, `LEAVE`, `IRET`. Every `return;` and the end of the body leave through `LEAVE; IRET`. `SetInterruptHandler(Name)` is `LIT Name; SETIVEC`.

## Inline native code

```
asm-statement:
    asm { [instruction-separator]... [instruction [instruction-separator]...]... }

instruction:
    mnemonic [operand]

operand:
    [-] integer-constant
    [-] character-constant
    & identifier

instruction-separator:
    ;   or the start of a new source line
```

An `asm` block is a statement. Its instructions use [native ISA v6](../isa/native-v6.md), one per line or separated by `;`:

```c
asm { EI }
asm {
    LIT 20; LIT 22; ADD
    LIT &result; STORE
}
asm { LIT 5; CALL &Double; DROP }
```

- Mnemonics match the case-sensitive stock native assembler names through `NOP`, and `WAITIRQ`,
  `MOVER`, `FILLR` and `MOVEK`. Add
  `.short` or `.long` to an operand instruction to force its width. A short symbolic
  transfer in an ELF object requires a known text target in the same output section.
  A short immediate must fit its opcode's encoding.
- An operand is a number, optionally negated, or `&identifier`, the address of a global object,
  device or function. A local cannot be named ("asm operand '&x' must name a global object or
  function"). `RDCTX` accepts selectors 0 through 18. `WRCTX` accepts 0 through 7, 11 through
  14 and 17. The [block and MMIO builtins](c-builtins-v1.md#blocks-and-checked-mmio) are
  available in HolyC32.
- Macros expand inside the block, so a `#define` constant can be an operand.
- There are no labels inside a block. A jump target is `&function` or a number.

The instructions are emitted exactly as written, at the block's position. The block is a barrier for the peephole pass: no rewrite matches an instruction of the block, so no rule applies inside the block or across its edges, and dead-code removal never removes the block's instructions. A `JMP`, `RET` or `HALT` in a block does not make the code after the block dead either.

The block must leave the data stack as it found it, because the code generator keeps nothing there between statements ([c-calling-v1, frames](../abi/c-calling-v1.md#frames)). A block that uses the frame (`LDL`, `STL`, `LEAL`) relies on the slot order of code generator v1, which is not ABI.

## Tagged words

The intrinsics map one to one to the native tagged-word opcodes ([native-v1](../isa/native-v1.md)):

| Intrinsic | Type | Opcode |
| --- | --- | --- |
| `Fix(I32 x)` | `U32` | `FIX`: the low 30 bits of x as a fixnum, tag 0 |
| `Unfix(U32 w)` | `I32` | `UNFIX`: checks tag 0 (else trap 7) and sign-extends the payload |
| `Tag(U32 w)` | `U32` | `TAG`: the low two bits |
| `Cons(U32 car, U32 cdr)` | `U32` | `CONS`: a new pair on the pair heap, tag 1 (trap 5 when the heap is full) |
| `Car(U32 pair)` | `U32` | `CAR`: the first word of a valid pair (else trap 6) |
| `Cdr(U32 pair)` | `U32` | `CDR`: the second word |

```c
U32 p = Cons(Fix(20), Fix(22));
Unfix(Car(p));   /* 20 */
Tag(p);          /* 1 */
```

Arguments are converted to the parameter types as by assignment. The intrinsics are not constant expressions. The pair heap is `00C00000–00DFFFFF` and is never reclaimed.

**Code:** the operands left to right, then the opcode.

## C mode

C mode never accepts HolyC32 syntax. The machine operations a kernel needs are the [C builtins](c-builtins-v1.md) instead, reserved names that need no new syntax. The HolyC32 words (`U32`, `class`, `asm`, ...) stay ordinary identifiers in C, so a construct is recognized by its shape and only while the word has no declaration in scope: a `typedef int U32;` in a C file keeps working. Each construct below, compiled in a `.c` file (or with `-std=c`), gets one error that names HolyC32 and says what to do, at the token shown, and the statement or declaration is then skipped:

| HolyC32 construct | Reported at | In C mode |
| --- | --- | --- |
| `class Name`, `class {` | `class` | "'class' is HolyC32; use struct or compile with -HC" |
| `U0 ... Bool` before a declarator or `*` | the type name | "'U32' is a HolyC32 type; use 'unsigned int' or compile with -HC" (the C type is named: `void`, `unsigned char`, `char`, `unsigned short`, `short`, `unsigned int`, `int`, `_Bool`). In a cast or `sizeof` the same message replaces "use of undeclared identifier" |
| `Fix` `Unfix` `Tag` `Cons` `Car` `Cdr` | the name | "'Fix' is a HolyC32 intrinsic; there is no C equivalent, compile with -HC", where C finds an undeclared identifier |
| `SetInterruptHandler` | the name | "'SetInterruptHandler' is a HolyC32 intrinsic; use __builtin_setivec in C, or compile with -HC", where C finds an undeclared identifier |
| `device T NAME ...;` | `device` | "'device' declarations are HolyC32; use a volatile pointer to the address, or compile with -HC" |
| `device T NAME @ ADDR;` | the `@` | "'@' is HolyC32 (device declarations); C has no fixed-address declarations, use a volatile pointer or compile with -HC". The preprocessor reports it and the compile stops before parsing |
| `interrupt U0 F()` | `interrupt` | "'interrupt' handlers are HolyC32; use __interrupt in C, or compile the handler as HolyC32 (-HC or a .HC file)" |
| `asm { ... }` | `asm` | "'asm' blocks are HolyC32; compile with -HC, or write the operation in C". `asm` before `(` is an ordinary undeclared identifier |
| `case a ... b:` | the `...` | "case ranges are HolyC32; write one case per value, or compile with -HC" |
| `= default` in a parameter | the `=` | "default arguments are HolyC32; pass every argument in C, or compile with -HC" |
| `F(1, , 3)`, `F(1,)` | the empty position's `,` or `)` | "empty argument positions are HolyC32; pass every argument in C, or compile with -HC" |
| a statement at file scope: `if`, `for`, ..., `F(1);`, `x = 1;`, `x++;` | its first token | "top-level statements are HolyC32; put the code in a function or compile with -HC" |
| a string at file scope | the string | "top-level statements are HolyC32 (a bare string prints there); put the code in a function or compile with -HC" |

Constructs that are valid C keep their C meaning:

| HolyC32 construct | In C mode |
| --- | --- |
| `"fmt", args;` inside a function | not a print: `"fmt";` is a valid C expression statement that prints nothing, and `"fmt", x;` is a comma expression |
| `F;` | a function designator, as C says, not a call |
| `()` | parameters unspecified (C99), not "no parameters" |
| `U8 *` from `char *` | "incompatible pointer types" |

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
