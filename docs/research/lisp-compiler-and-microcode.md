<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Lisp compiler, calling convention and boot microcode at 16 MHz

Using compiled callers’ rooted argument slots directly gave the largest improvement on revision `4379071`. It reduced a 300-iteration compiled sum from 927 to 358 ms. Two changes written in the system Lisp compiler and an experimental stack-check instruction brought that to 311 ms. Paced EMACS inserts went from 334 to 272 to 265 ms. These were separate research images. Application source was identical throughout.

## Guest measurements

The columns add different changes to the same packaged editor and runtime. “Compiler only” changes the Lisp code generator for DOTIMES and lexical SETQ. “Direct slots” changes how common builtins receive arguments. The fourth column combines those three changes. The last column adds the boot-loaded microcode.

| Guest milliseconds | Packaged | Compiler only | Direct slots | Direct slots + compiler | All + microcode |
| --- | ---: | ---: | ---: | ---: | ---: |
| Compiled integer sum, 300 iterations | 926.67 | 891.39 | 358.46 | 327.48 | 310.71 |
| Build and count a list of 300 pairs | 1,013.91 | 979.01 | 415.26 | 386.52 | 369.73 |
| 300 calls to a compiled Lisp function | 1,075.92 | 1,050.97 | 507.12 | 476.57 | 452.32 |
| Same sum in the REPL interpreter | 1,185.28 | 1,194.41 | 1,165.12 | 1,170.30 | 1,170.30 |
| Bulk copy of 4,096 preallocated characters | 16.87 | 17.23 | 16.21 | 15.68 | 15.66 |
| First EMACS insert | 417 | 415 | 345 | 353 | 345 |
| Paced inserts 1–12, per key | 334.58 | 334.50 | 275.58 | 276.17 | 268.83 |
| Paced inserts 49–60, per key | 333.75 | 333.83 | 272.50 | 272.17 | 265.42 |
| 12 letters queued together, whole burst | 946 | 943 | 813 | 819 | 805 |
| Ctrl-N to next visible line | 283 | 280 | 237 | 245 | 239 |
| Launch EMACS from the shell | 10,984 | 10,915 | 10,612 | 10,544 | 10,507 |

Each REPL result is the mean of 30 consecutive calls, from Return to the expected printed result and the next prompt. Each group restored its own post-setup snapshot. The individual forms were typed and the guest had 160 million clocks to settle before the benchmark groups. Polling granularity was 4,000 clocks (0.25 ms). Compiler or allocation differences can change where a collection falls within the sequence. The interpreter and bulk-copy controls bound how far these gains generalize. EMACS used the 7,840-byte, 160-line fixture and completed-redisplay check at 16,000-clock intervals. Its movement and burst rows are individual actions. [Editor fixture and original profile](emacs-interactive-editing.md)

## Where the clocks go

On the packaged editor’s first insert, 833 GC safe points came from inside a scheduling quantum and another 119 came from the poll after a quantum. Each called one incremental slice. No collection started during that key. The collector was marking earlier allocations while the editor ran. Of 345 cons allocations, 339 came from rebuilding argument lists inside the runtime call bridge. Passing common builtins the already evaluated, rooted arguments removed 99 apply frames from this key. It reduced cons calls from 345 to 147 and slices from 952 to 853. The prototype changes the runtime ABI path used by Lisp programs. The editor commands and benchmark functions remain Lisp.

The DOTIMES compiler originally emitted an entry whose only job was to jump to the loop-variable write. Moving the write into that entry removes one trip through the Lisp dispatcher per iteration and one at loop exit. The SETQ experiment put the lexical write and the existing copy of its primary result in one compiled block. It retained the temporary, capture-cell write, evaluation order and multiple-value behavior. On the direct-slot runtime these changes individually reduced the 358.46 ms sum to 342.95 and 342.77 ms. Together they reached 327.48 ms on stock microcode.

| First compiled sum, exact counts | Packaged | Direct slots | Direct slots + both compiler changes + microcode |
| --- | ---: | ---: | ---: |
| Named calls staged | 902 | 902 | 902 |
| Native dispatcher entries | 3,316 | 3,316 | 2,715 |
| Apply frames pushed | 903 | 2 | 2 |
| Cons allocations | 1,507 | 5 | 5 |
| GC slice entries | 4,230 | 3,328 | 2,726 |
| New GC cycles | 0 | 0 | 0 |

The compiler changes removed 601 dispatcher entries in the sum. The packaged editor’s first insert still took 770 dispatcher entries with every prototype. Its hot path runs through small named functions. Of 219 named calls on this key, 23 were to `%STRUCT-SLOT`. There were seven calls each to `EM-TEXT` and `EM-BUFFER-TEXT`, four each to `EM-POINT` and `EM-BUFFER-POINT`, and four each to `EM-SIZE` and `EM-BUFFER-SIZE`. Each of these wrapper pairs ultimately reads a field. The two named calls apiece to CAR and CDR read the width and height in the console-size pair, once in EM-DRAW and once in EM-ECHO.

A separate exact opcode replay counted zero native CONS, CAR or CDR instructions during that same key on either image. The packaged image entered the checked pair helper 2,178 times and the list-advance helper 1,067 times. The combined experimental image entered them 1,596 and 848 times, respectively. The latter helper calls the former, so their counts overlap. On the combined image, 717 list advances succeeded, each reading both fields. Native machine instructions, Lisp function calls, and runtime pair accesses measure different work. A hardware assist for checked traversal could benefit many more operations than a special case at the named CAR/CDR call sites. Its end-to-end gain remains unmeasured.

With all changes, the first 12 paced keys produced 12,699 running PC samples and 205 idle samples. Collector-specific routines held 31.4% of running samples, including 10.3% in `lisp_gc_shade`. Shared checks in `lisp_object_record` (6.4%) and `lisp_bitmap_has` (6.1%) are additional and serve non-GC callers too. In the repeated compiled sum, `lisp_native_step` held 10.6%, object validation 6.9%, the scheduling quantum 6.6%, and shading 6.4%. These percentages are exclusive PC samples with different denominators for each workload.

## What boot microcode bought

The simulator loaded a scratch control-store image once, before the kernel’s first clock. An experimental RDCTX selector compared both native stack pointers with their limits and returned whether both had at least 2,048 bytes remaining. It used existing datapath operations and scratch registers. Both the ordinary-instruction and microcode versions preserved the compiled helper’s stack frame and existing storage-condition path. The evaluator and compiler generate no microcode at a keypress or function redefinition.

| On the direct-slot runtime | Original helper | Shorter stock v6 sequence | Microcoded check |
| --- | ---: | ---: | ---: |
| Successful isolated helper, including CALL, frame, return and HALT | 159 clocks | 111 clocks | 62 clocks |
| Compiled sum, guest ms | 358.46 | 348.01 | 337.93 |
| 300 compiled function calls, guest ms | 507.12 | 492.85 | 479.12 |
| Paced EMACS inserts 49–60, ms/key | 272.50 | 271.67 | 265.83 |

A successful check saved 97 guest clocks relative to the original helper. When repeated roughly 3,300 times, that accounts for about 20 ms, close to the observed 20.53 ms sum improvement. Shorter stock instructions captured about half the loop benefit. All three helper bodies passed nine threshold combinations. The isolated microinstruction passed 30 data/return stack combinations, including both exact limits, a four-byte shortfall on either side, and an unsigned return-pointer underflow. The selector occupies a reserved encoding in the scratch image. A production proposal needs an ISA decision, verified assembler/loader and snapshot behavior, interrupt tests and a stock-image compatibility path. These are simulator guest-clock results. FPGA timing was outside the experiment.

## Next engineering targets

1. Take the direct-slot calling convention through production correctness testing first. Every named call must resolve the current symbol function. The ordinary path must remain available for redefined functions, unsupported signatures, type errors and logical debugger frames. The measured alternative of rejecting immediate tags earlier in the write barrier alone saved less than 1 ms per paced insert.
2. Test compiler specialization of tiny Lisp functions, starting with the observed wrapper and structure-reader chain. Compare the currently bound function object with the expected one at each optimized named call, after evaluating its operands. A mismatch takes ordinary dispatch. If a captured function is retained, keep it visible to GC. Measure elapsed clocks and guards missed on both cold and warm calls. Redefine the generated reader as well as its caller during the test. A guard per nested call has a real cost and its gain has yet to be measured.
3. Expand bounded straight-line compiler blocks on workloads that spend time in dispatch. Preserve a scheduling and GC boundary on cycles and measure maximum delay to another runnable Lisp process under allocation pressure. For the interpreter, profile evaluator frame construction separately. It took about 1.17 seconds on the combined image and runs a different path.
4. Keep the stack assist as a hardware candidate with a known software alternative. A generic primitive whose contract is expressed in native machine state is easier to keep across Lisp heap revisions. CONS-32 already has CAR, CDR and tagged-number instructions. Its Lisp pair arena also has liveness, NIL and condition semantics that a replacement must preserve. A previous raw-slot-read experiment accelerated the isolated loop by 23%, with only 79 applicable reads in the trainer and no visible whole-probe change at the reported precision. [Robo-Soccer microcode measurements](robo-soccer-performance.md#read-only-slot-microcode-experiment)

## Verification

The combined image passed tests for negative and mutated loop indices, closures capturing the loop binding, restoration of a special binding, early return, assignment of multiple values, captured lexical writes, nonlocal exit and ordered side effects. In the running packaged editor, Esc : defined GREET, bound Ctrl-T once, and produced A followed by B after redefining GREET. Separate REPL tests exercised a redefined named callee, an older captured function object, and overriding the builtin +. The compiler-only experimental disk also passed the packaged EMACS editing, Lisp conditions and REPL loop integration suites. Full release and peer-scheduling verification of the experimental images remains open.

The Texas Instruments MicroExplorer is a close historical comparison. Its Macintosh II had a 68020 host and a separate Lisp coprocessor. Symbolics’ Ivory designers describe a tagged Lisp processor with microcoded primitives such as CAR and CDR. Both precedents support measuring the operation the language actually executes. [MicroExplorer system description](https://ntrs.nasa.gov/api/citations/19900017209/downloads/19900017209.pdf#page=106) · [Ivory architecture paper](https://gwern.net/doc/cs/hardware/1987-baker.pdf)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
