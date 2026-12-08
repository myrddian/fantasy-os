<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# cons32cc phase 2 close-out measurements

Same-source normal and SSA system images were built separately with the stock native v6 microcode. Automatic inlining was off. The four fixed-end workloads use the original study profiler and markers. Its clock column charges dispatched instructions, so reset and halt edges can differ slightly from the standalone bench totals. Each workload ran separately. The historical comparison uses the software and guest compiler shipped at 12ad1c2.

| Fixed work | 12ad1c2 clocks | Normal clocks | SSA clocks | SSA / normal change |
| --- | --- | --- | --- | --- |
| Loader boot to first check | 12,842,459 | 12,754,617 | 12,526,646 | -1.79% |
| DUEL ELF parse | 5,599,533 | 5,528,383 | 5,449,649 | -1.42% |
| Lisp REPL form | 31,379,987 | 31,139,987 | 30,009,987 | -3.63% |
| Guest CC compiling hello.c | 61,219,546 | 68,329,984 | 67,743,169 | -0.86% |
| Total | 111,041,525 | 117,752,971 | 115,729,451 | -1.72% |

The historical CC row executes a smaller guest compiler. It answers how long that revision took to compile the same input. The same-source columns isolate the backend selection.

## Stack traffic and interrupt masking

| Window | Normal clocks | SSA clocks | Normal spilled | SSA spilled | Normal filled | SSA filled | Longest masked, normal / SSA |
| --- | --- | --- | --- | --- | --- | --- | --- |
| REPL form | 31,139,987 | 30,009,987 | 4,751 | 2,511 | 4,750 | 2,510 | 6,703 / 6,546 |
| Console script, phase 1 through halt | 1,052,957,220 | 1,040,637,338 | 40,540 | 29,301 | 40,523 | 29,299 | 7,022 / 6,897 |
| Console, first 60M edges | 59,999,869 | 59,999,961 | 201 | 285 | 171 | 254 | 5,273 / 5,154 |
| System boot, first 16M edges | 15,893,609 | 15,948,762 | 49 | 31 | 28 | 15 | 12,563 / 12,050 |
| Guest CC | 68,329,984 | 67,743,169 | 636 | 378 | 634 | 377 | 63,760 / 64,580 |

The complete console script counts actual data-stack RAM transfers starting after the first marker and ending at successful halt. It includes register-window flushes at context switches. The other rows retain the study profiler’s buffer-depth estimate for historical comparison. That estimator can also charge stack-context replacement. A fixed time interval can contain different numbers of switches. Use the complete script for the fixed-work comparison.

In the allocator trials, closing dead slots moved four drops in TaskSleep ahead of Schedule. Actual console spills fell from 41,763 to 27,974. Holding the repeated kernel tick address brought that count to 28,183. The clock-only guard then produced 9,765 REPL spills. A guard limited to loop frame traffic produced 5,019. Requiring a multiply guarded retry as well retained the benefit in save_copy without those extra REPL spills. On the matched guard trial, 1,340 calls to save_copy took 21,730,942 SSA clocks versus 21,342,945 normal and 30,217,880 before the guard.

The 8,295-clock bound still holds over the fixed-work console and REPL. The system boot and CC loader windows exceed it on both paths. An edge-by-edge replay of the near-expiry case found 498/499 clocks from the request sample to timer programming on normal code and 505/506 on SSA. The scheduler tick did not run during the interval. Clock differences by function were clock_read −2, sleep +5, queue_alarm −1, refresh_alarm +8, before −3 and timer_arm 0. Both paths took 22 clocks from the final sample to the store. The SSA paths in sleep and refresh_alarm materialise more long literals. In steady DUEL, tick fell from 169 clocks before address reuse to 159, against 157 normal. seq_tick took 176 on each path.

## Allocator experiments

The rows follow the experiments in implementation order. Each cell gives dispatched clocks / profiler-estimated spilled words. For a consistent series this table uses the original estimator even for the complete console script. The fixed-work hardware transfer counts are in the preceding table. The guest CC binary includes the compiler under development, so compare the final two rows to isolate the backend on the final sources.

| Source and policy | REPL | Full console | Console 60M | Boot 16M | Guest CC |
| --- | ---: | ---: | ---: | ---: | ---: |
| Handoff normal | 31,139,987 / 4,766 | 1,052,957,222 / 41,437 | 59,999,958 / 203 | 15,892,219 / 49 | 67,429,719 / 577 |
| Handoff SSA | 30,039,984 / 4,274 | 1,062,557,349 / 42,749 | 59,999,961 / 289 | 15,952,417 / 39 | 66,779,111 / 538 |
| Close dead slots | 30,019,979 / 2,509 | 1,062,557,348 / 28,936 | 59,999,957 / 279 | 15,953,091 / 31 | 66,873,168 / 379 |
| Hold tick address | 30,009,988 / 2,513 | 1,062,557,309 / 29,131 | 59,999,960 / 287 | 15,949,835 / 31 | 66,899,989 / 373 |
| Broad clock guard | 31,229,322 / 9,765 | 1,060,957,449 / 29,181 | 59,999,836 / 243 | 15,916,819 / 35 | 68,089,317 / 582 |
| Add final shuffle pass | 31,229,316 / 9,766 | 1,060,957,449 / 29,181 | 59,999,836 / 243 | 15,916,810 / 35 | 68,139,987 / 585 |
| Guard limited to frame loops | 30,049,988 / 5,019 | 1,039,837,340 / 30,264 | 59,999,961 / 286 | 15,943,149 / 31 | 68,337,337 / 422 |
| Final normal | 31,139,987 / 4,751 | 1,052,957,222 / 41,625 | 59,999,869 / 201 | 15,893,609 / 49 | 68,329,984 / 636 |
| Final SSA | 30,009,987 / 2,511 | 1,040,637,340 / 30,325 | 59,999,961 / 285 | 15,948,762 / 31 | 67,743,169 / 378 |

The terminal shuffle pass changed eligible instruction shapes, with no change to the full-console result in the measured build. Its unit tests cover near-stack limits and the barriers around effects, labels and fixed instructions.

## Execution mix

| Four workloads combined | Normal instructions | SSA instructions | Normal clocks | SSA clocks |
| --- | --- | --- | --- | --- |
| shuffle | 17,181,080 | 18,347,124 | 19,932,465 | 21,070,074 |
| frame | 847,133 | 977,007 | 2,997,005 | 3,627,235 |
| load | 4,532,485 | 4,166,402 | 18,104,878 | 16,667,327 |
| store | 940,987 | 938,403 | 3,351,881 | 3,268,543 |
| litlong | 959,569 | 923,522 | 1,409,353 | 1,389,722 |
| call | 2,282,606 | 2,278,545 | 16,662,533 | 16,565,012 |
| enterleave | 506,775 | 492,594 | 5,575,060 | 5,419,094 |
| branch | 4,923,217 | 4,749,314 | 18,422,234 | 17,604,859 |
| alu | 10,959,669 | 10,193,692 | 17,295,752 | 17,180,279 |

## Console operations, DUEL and Lisp

Across 43 console phases the geometric-mean change in clocks per operation was -0.65%. The largest slower rows follow. Each phase includes any kernel scheduling and interrupt work during the operation.

| Console phase | Normal clocks/op | SSA clocks/op | Change |
| --- | --- | --- | --- |
| Ctrl+Alt+F1, no graphics owner | 511,949 | 597,827 | +16.77% |
| idle (handlers only) | 607,787 | 647,407 | +6.52% |
| cons32_puts of 40 chars | 7,385 | 7,781 | +5.36% |
| GraphicsResume, 1 page | 4,941,761 | 5,012,202 | +1.43% |

Each DUEL sample spans 30 vblanks and eight million edges. The first two columns sum clocks in DUEL functions. The final column prices matching functions at normal call counts, compensating for differences in the work reached inside each time window.

| Start frame | Normal DUEL clocks | SSA DUEL clocks | Change at normal call counts |
| --- | --- | --- | --- |
| 300 | 4,310,655 | 4,346,180 | -6.99% |
| 360 | 4,658,904 | 4,927,620 | -6.26% |
| 450 | 4,267,379 | 4,413,805 | -7.38% |

| Lisp primitive | Normal edges | SSA edges |
| --- | --- | --- |
| copy-byte-vector-range | 14,968 | 14,750 |
| fill-byte-vector-range | 9,309 | 9,065 |
| copy-string-range | 13,390 | 13,088 |
| fill-string-range | 9,015 | 8,792 |
| copy-vector-range | 116,452 | 103,857 |
| copy-byte-rect-64x48 | 14,343 | 13,893 |
| copy-byte-rect-key | 37,315 | 36,798 |
| fill-byte-rect-64x48 | 9,827 | 9,484 |

The resident test kernel’s trap-stack high-water marks were 33 versus 30 data words and 17 versus 17 return words, normal versus SSA.

## Static output and compile cost

| Program | .text N | .text S | insns N | insns S | shuffles N | shuffles S | shuffles per useful op N / S | frame ops N / S | LIT.long N / S | static estimate S/N | functions S wins / loses / ties |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| kernel.o | 88978 | 91832 (+3.2 %) | 37043 | 38618 (+4.3 %) | 10308 | 12874 | 0.42 / 0.55 | 1924 / 2000 | 1844 / 1781 | 1.043 | 311 / 385 / 134 |
| libc.o | 6194 | 6524 (+5.3 %) | 2751 | 2932 (+6.6 %) | 1062 | 1281 | 0.68 / 0.84 | 115 / 115 | 84 / 76 | 1.020 | 26 / 31 / 6 |
| libgfx.o | 45246 | 47018 (+3.9 %) | 19197 | 20361 (+6.1 %) | 5510 | 7197 | 0.44 / 0.61 | 1211 / 1394 | 952 / 858 | 1.017 | 101 / 153 / 39 |
| libsnd.o | 33428 | 34366 (+2.8 %) | 13920 | 14663 (+5.3 %) | 4027 | 5370 | 0.43 / 0.62 | 562 / 649 | 868 / 760 | 1.033 | 87 / 129 / 29 |
| system-objs/LISP.o | 128462 | 138916 (+8.1 %) | 54213 | 59788 (+10.3 %) | 16479 | 21774 | 0.49 / 0.69 | 3890 / 6525 | 1519 / 1418 | 1.163 | 152 / 535 / 59 |
| bench-soccer/DUEL | 100898 | 104756 (+3.8 %) | 42399 | 45004 (+6.1 %) | 12171 | 15957 | 0.44 / 0.61 | 2494 / 2961 | 2337 / 2093 | 1.037 | 246 / 356 / 81 |
| programs/ROBOLISP | 231618 | 246228 (+6.3 %) | 97523 | 105856 (+8.5 %) | 28857 | 38035 | 0.46 / 0.66 | 6522 / 9701 | 3888 / 3543 | 1.113 | 389 / 906 / 145 |
| system-objs/SHELL.o | 8990 | 9532 (+6.0 %) | 3733 | 4034 (+8.1 %) | 1066 | 1512 | 0.44 / 0.67 | 225 / 271 | 156 / 146 | 1.057 | 19 / 31 / 6 |
| programs/CC | 250878 | 265904 (+6.0 %) | 111789 | 119716 (+7.1 %) | 35657 | 46752 | 0.49 / 0.69 | 2611 / 5041 | 1666 / 1565 | 1.016 | 543 / 741 / 108 |
| Tools | 195564 | 212330 (+8.6 %) | 82450 | 91449 (+10.9 %) | 25442 | 34425 | 0.49 / 0.71 | 5266 / 8213 | 2882 / 2646 | 1.068 | 233 / 911 / 164 |
| Test programs (99) | 96744 | 93224 (-3.6 %) | 33664 | 33912 (+0.7 %) | 7036 | 7993 | 0.28 / 0.33 | 1809 / 1709 | 4400 / 4402 | 0.987 | 326 / 167 / 243 |

Group totals over all programs (static instructions):

| Group | Normal | SSA |
| --- | ---: | ---: |
| shuffle | 147615 | 193170 |
| lit | 91551 | 82539 |
| litlong | 20596 | 19288 |
| frame | 21244 | 29756 |
| load | 33241 | 30489 |
| store | 13495 | 13495 |
| call | 34652 | 43750 |
| enterleave | 5385 | 8823 |
| branch | 49007 | 39574 |
| alu | 81697 | 73811 |
| nop | 199 | 1638 |
| insn | 498682 | 536333 |

Normal host compilation of the compiler sources had a three-run median of 0.89 seconds elapsed and 185.47 MB maximum resident memory.

SSA host compilation of the compiler sources had a three-run median of 0.98 seconds elapsed and 191.18 MB maximum resident memory.

Compiler selfcheck translation coverage from `--ssa-report` follows.
```text
ssa: lifted 1359 refused 6 (context 1 variadic 5) folded 48 branches 1 removed 96 reused 1341 forwarded 4 hoisted 1425
ssa: step4 lowered 1358 alloc 0 no-enter 0 leave 0 far 0 check 0 normal 1
```

## Automatic inlining

The same final SSA sources were also built with automatic inlining enabled throughout the host and guest toolchains. Boot, DUEL parsing and guest CC got faster. The REPL got slower and spilled more. The full console script also spilled more. Automatic inlining remains opt-in.

| Workload | Off clocks | On clocks | Off spills | On spills |
| --- | ---: | ---: | ---: | ---: |
| Boot to first check | 12,526,646 | 12,339,029 | 10 | 10 |
| DUEL parse | 5,449,649 | 5,284,994 | 0 | 0 |
| REPL | 30,009,987 | 31,157,919 | 2,511 | 2,906 |
| Guest CC | 67,743,169 | 66,887,120 | 378 | 482 |
| Console, first 60M edges | 59,999,961 | 59,999,675 | 285 | 313 |
| Boot, first 16M edges | 15,948,762 | 15,913,374 | 31 | 31 |
| Fixed-work console | 1,040,637,338 | 1,040,317,782 | 29,301 | 29,813 |

With normal code generation the matching automatic-inlining trial gave the following results.

| Workload | Off clocks | On clocks | Off spills | On spills |
| --- | ---: | ---: | ---: | ---: |
| Boot to first check | 12,754,617 | 12,610,583 | 13 | 13 |
| DUEL parse | 5,528,383 | 5,379,442 | 0 | 0 |
| REPL | 31,139,987 | 32,379,983 | 4,751 | 9,875 |
| Guest CC | 68,329,984 | 67,539,708 | 636 | 667 |
| Console, first 60M edges | 59,999,869 | 59,999,960 | 201 | 236 |
| Boot, first 16M edges | 15,893,609 | 15,898,636 | 49 | 49 |
| Fixed-work console | 1,052,957,220 | 1,058,717,469 | 40,540 | 41,626 |

## Debug frames

These builds preserve a frame pointer in every emitted function throughout the system. Compare to the frameless-eligible builds above for the cost of a complete frame chain.

| Workload | Normal with frames clocks | SSA with frames clocks | Normal with frames spills | SSA with frames spills |
| --- | ---: | ---: | ---: | ---: |
| Boot to first check | 13,463,955 | 13,270,608 | 13 | 10 |
| DUEL parse | 5,941,807 | 5,714,944 | 0 | 0 |
| REPL | 40,079,999 | 38,659,996 | 4,883 | 1,530 |
| Guest CC | 78,749,001 | 78,378,753 | 579 | 372 |
| Console, first 60M edges | 59,999,913 | 59,999,954 | 13 | 10 |
| Boot, first 16M edges | 15,999,954 | 15,922,959 | 32 | 31 |
| Fixed-work console | 1,077,761,780 | 1,076,962,411 | 40,988 | 30,687 |

With the previous 5,000-clock post-tick FIFO admission cutoff, SSA debug frames reached
8,588 clocks with interrupts masked during the F12 switch over a graphics borrower. The
normal debug-frame build peaked at 7,171 clocks in that phase. The SSA trace admitted Ctrl,
Alt and F12 at elapsed samples of 2,282, 3,209 and 4,136 clocks. The console switch and a
chained handler then extended the same masked interval. No host console-record request ran.

The final kernel limits post-tick admission to 4,000 clocks and retains the 2,500-clock
pre-tick cutoff. The F12 phase now peaks at 7,175 clocks with SSA debug frames and 6,907
with normal debug frames. Without debug frames the same phase peaks at 6,295 and 5,632
clocks respectively. The complete-console clock count for each build matched its own run
under the former threshold. Deferred events remain in the hardware FIFO and retain their
order. Across the full scripted window, the instruction profiler measured a longest masked
span of 7,512 clocks with SSA debug frames and 7,223 with normal debug frames. The boot and
guest-compiler loader spans reported above remain separate work.

The later [paired optimisation study](ssa-optimisation-tactics.md) compares isolated
follow-ups with this baseline, including physical transfer counts for the short console window.

## Verification

Clean builds passed `make test` and `make -k test-all` with both backend defaults. The full
targets include the slow and desktop suites. The compiler harness reported 699 passed and
zero failed in each mode. The final compiler also passed the SSA unit suite under sanitizers.
The compiler selfcheck in the standard suite builds the compiler sources. Bootstrapping the
toolchain from inside the guest is the separate `make test-selfhost` target.

The six original differential generators each ran 400 fresh seeds at seven revisions.
Each target result was checked against host C compiled with `-fwrapv`.

| Revision | Seed interval per generator | Programs | Guest executions |
| --- | --- | ---: | ---: |
| Dead-slot closing | 812000–812399 | 2,400 | 4,800 |
| Tick address retention | 813000–813399 | 2,400 | 4,800 |
| First guard | 814000–814399 | 2,400 | 4,800 |
| Shuffle reduction | 815000–815399 | 2,400 | 4,800 |
| Inlining and frames integrated | 816000–816399 | 2,400 | 14,400 |
| Narrowed guard | 817000–817399 | 2,400 | 14,400 |
| Final compiler | 818000–818399 | 2,400 | 14,400 |

All 62,400 executions matched. The final six configurations cover normal and SSA, each
with ordinary options, automatic inlining or debug frames. An independent stack evaluator
also compared 50,000 generated instruction streams across the terminal shuffle pass,
including labels, fixed instructions, effects and near-depth boundaries. All matched.

The delayed-drain integration test also passed on four freshly linked kernels. Normal and SSA,
each with and without debug frames, preserved FIFO order and recovery after a stalled drain.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
