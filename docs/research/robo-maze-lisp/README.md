<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Robo Maze on the 16 MHz Lisp runtime

The packaged starter pilot averaged **209.76 ms per complete turn** and the evolved pilot **294.44 ms**. The combined prototype took **184.76 ms** and **220.82 ms**. Training the champion fell from **14.665 s to 8.432 s**. General builtin argument passing produced the largest improvement. Extending it to vector and byte-vector reads produced the second largest. The pilot, trainer and factory remained the packaged Lisp programs.

## Guest workload

At revision `4379071` the driver boots the system disk, launches ROBOMAZE from the shell, selects New Game in slot 1, and steps the starter bot twelve times on seed 81. It then presses T to run the game's actual two-round, ten-turn evolution, presses F2 in the in-game source editor to compile the selected pilot, and steps the evolved bot twelve times. This exercises the display, factory, Lisp scheduler and background soundtrack. The starter clears the first floor on turn 12. The evolved pilot plays the next floor, so the two twelve-turn means cover different routes.

Guest breakpoints measure from N at the control loop until the next control-loop entry, after the board and notice are updated. A second interval covers `rm_decision`, which runs the bot, handles its result and commits the factory action. The difference includes control handling, drawing and any time other tasks run. Training covers T to the entry of the pilot editor with the winning genome available. Applying the pilot and returning to the board are timed separately. These are guest wall clocks at 16,000 clocks per millisecond. The endpoints do not time host input transport or wait for physical scanout.

## Results on seed 81

| Workload | Packaged | Combined prototype | Clocks saved per action | Time reduction |
| --- | ---: | ---: | ---: | ---: |
| Starter, whole turn | 209.76 ms | 184.76 ms | 400,019 | 11.9% |
| Starter, decision and commit | 105.72 ms | 77.40 ms | 453,069 | 26.8% |
| Evolved, whole turn | 294.44 ms | 220.82 ms | 1,177,830 | 25.0% |
| Evolved, decision and commit | 223.64 ms | 150.92 ms | 1,163,421 | 32.5% |
| Train champion | 14.665 s | 8.432 s | 99,723,777 | 42.5% |

The combined image uses builtin argument slots, the new vector reads, shorter DOTIMES and lexical SETQ blocks, the stack-limit microcode and the checked pair read. Guarded CAR/CDR emission was measured separately. On the starter route, 107 ms per optimized turn still falls outside decision and commit, including one floor change and board rebuild. On the evolved route, the corresponding mean was 70 ms.

On a second seed, 217, both images selected genome 12 and reproduced the same 24-turn route. Starter turns averaged **209.95 → 183.37 ms**, evolved turns **302.77 → 231.46 ms**, and training **16.911 → 9.270 s**. The training improvement was 45.2% on this seed. [Second-seed measurements](seed-217.tsv)

### What each optimization bought

Positive numbers are guest milliseconds saved against that row's control. A negative value means the trial took longer.

| Change | Control | Starter whole turn | Evolved whole turn | Train champion |
| --- | --- | ---: | ---: | ---: |
| General builtin argument slots | Packaged | 13.88 | 48.61 | 4,123.59 |
| Add direct AREF and BYTE-REF | Same expanded slots executable, cases disabled | 12.33 | 19.23 | 1,776.66 |
| Shorter DOTIMES and lexical SETQ blocks | General slots, original compiler | 1.32 | 1.39 | 4.44 |
| Microcoded stack-limit check | General slots and shorter blocks | 4.23 | 2.78 | 232.11 |
| Microcoded checked pair read | Original helper at the same address | 1.54 | 1.75 | 176.37 |
| Guarded CAR/CDR compiler emission | Same guard-capable executable and pair helper, original modules | 1.34 | −5.41 | −15.66 |
| Microcoded checked pair read on the combined image | Other optimizations, original helper at the same address | 0.01 | 0.01 | 100.17 |

Each change has its own control. Module sizes, heap state, GC phase and display timing can affect small deltas. The vector control has the same function bodies and uses the same table size as the enabled image, with only the two builtin table tags disabled. It uses the ordinary runtime call for wrong types, unsupported arities and invalid indices. The guarded compiler produced zero CAR/CDR sites in both FACTORY.C32M and EVOLVE.C32M. The compiler itself does encounter eligible calls when installing the evolved pilot. In the same matched guard comparison, F2 to the paused board fell from 7,672,464 to 7,410,301 clocks (479.53 to 463.14 ms). This includes compilation, installation and redraw. Gameplay showed no consistent benefit from this specialization.

### Which work remains

* **Vector and sensor access.** An exact trace of the first starter decision and commit saw 66 named calls, including 12 AREF and three BYTE-REF. The first evolved decision saw 159, including 23 AREF, five BYTE-REF and three SCAN calls. Fetching position, heading, factory state and terrain explains why the direct-read prototype helps. Guarded specialization of tiny user functions such as RM-TILE is a separate, unmeasured opportunity.
* **GC and dispatch.** On the combined trainer, shading accounted for 7.9% of running PC samples, object validation 5.6%, native dispatch 5.0% and bitmap membership 3.0%. This supports profiling validation and marking further. The measured speedups use the existing collector. The game exercises compiled pilot and factory code, so it provides little evidence about improvements to the general interpreter.
* **Display work.** Visible starter turns benefit less than training from language changes. For improving how the game feels, instrument board redraw and scene publication alongside the Lisp work. The samples outside the ROBOMAZE executable also include the kernel, other tasks and dynamically loaded code. They cannot all be attributed to drawing.

## Verification and reproduction

All 13 primary configurations returned genome 9 and the same visible position, heading, action, event, tick count, reboots and target on each turn. The driver tested direct reads on the experimental image through two additional source-editor installs. These exercised a multiword byte vector, vector and byte read bounds, type handling, lexical shadowing, and changing BYTE-REF while evaluating an argument to an already compiled call.

Run `python3 -B docs/research/robo-maze-lisp/reproduce.py stock full` from the repository root for the packaged and combined images. Omit the image names for the full comparison. The runner uses private disks and firmware in `build/robo-maze-lisp-reproduction`, verifies the seed-81 state transcript, and leaves the packaged sources unchanged. The benchmark and checked-read patches are research prototypes. These results measure simulator guest clocks.

[Mean guest clocks](summary.tsv) · [Per-turn clocks and game outcomes](guest-clocks.tsv) · [Named call counts](named-calls.tsv) · [PC profiles](profiles.tsv) · [Vector specialization](vectors.patch)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
