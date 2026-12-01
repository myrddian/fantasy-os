# Active CPU simulation on the M1 Max and M5 Max

Clang profile-guided optimization (PGO) of the host CPU and memory translation unit gave the largest measured gain. An EMACS editing replay reached **55.00 MHz on M1 Max** and **85.50 MHz on M5 Max**, about 1.9× the release build on each. Both builds executed **264,112,000 guest clocks and 128,343,751 native dispatches** for the same 48 edits. At the machine's 16 MHz clock this sequence takes 16.507 guest seconds in either build.

## Same binaries on both Macs

The first training profile counted branches while advancing two warm snapshots, 240 refreshes each of autonomous Robo Maze and Copper-Blitter. EMACS was held out. Only `build/cpu-unit.c` was compiled with the profile. The guest image, microcode, C sources, host ISA target, Odin harness and other compiler optimization levels were identical. Training counters were absent during measurement. A fresh compile of the reference CPU object matched the existing release object byte for byte.

| Workload | M1 Max release → PGO | M1 gain | M5 Max release → PGO | M5 gain |
| --- | ---: | ---: | ---: | ---: |
| Robo Maze | 23.21 → 38.30 MHz | +65.0% | 36.40 → 62.07 MHz | +70.5% |
| Copper-Blitter | 40.57 → 75.05 MHz | +85.0% | 64.15 → 116.41 MHz | +81.5% |
| EMACS editing | 28.59 → 55.00 MHz | +92.4% | 43.76 → 85.50 MHz | +95.4% |

Each entry is the median of four interleaved runs per build. The graphics harness advanced 240 vblanks. EMACS inserted 12 characters, moved left 12 times, moved right 12 times, then backspaced 12 times. It checked the cursor and interrupt-wait state after each key. Timed work includes advancing the machine, composing RGB and draining stereo PCM. [All 123 headless runs](cpu-simulation-pgo-2026-12-01.tsv)

## Why the CPU gets cheaper to simulate

Apple Clang 21.0.0 compiled the release CPU unit at `-O3`. Its arm64 `cons32_sequencer_edge` called separate routines for bus sampling, polling, operand reads, ALU evaluation and retirement. With the graphics profile, Clang inlined these common paths. Seven of the eight direct call sites left in the function lead to cold fragments, and the eighth enters a vector. The stock-workload profile produced a similar layout. This shows a concrete change in the generated machine code. The A/B measures the combined effect of Clang's decisions, including branch layout and inlining. [CPU edge](../../hardware/cpu/sequencer.c) · [Bus and execution units](../../hardware/cpu/units.c)

Four-second M5 Max main-thread samples of EMACS illustrate how symbol attribution changes. In the release build, 1,395 of 1,729 stacks included the CPU sequencer, and 340 ended there. With stock-trained PGO, 1,335 of 1,722 stacks included the sequencer and all 1,335 ended there. Work previously attributed to separate fetch, poll and retire functions now appears inside the sequencer. Further profiling of the optimized binary needs instruction addresses or inline-aware source attribution.

A second profile came entirely from the repository's Robo-Soccer and panel benchmark, including boot and warmup. **All three evaluation workloads were held out.** On M5 Max this improved throughput by 54–62% in Maze, 79–82% in Copper-Blitter and 77–90% in EMACS across two separately interleaved series. Host speed varied between series. Each percentage uses the reference medians from its own series.

| Alternative CPU experiment on M5 Max | Maze | Copper-Blitter | EMACS |
| --- | ---: | ---: | ---: |
| Raise LLVM's CPU-unit inlining threshold to 1000, no training | +15.9% | +15.5% | +17.9% |
| Read full-lane words directly after RAM/ROM validation and wait checks | +1.9% | −4.2% | +1.8% |
| Bypass generic ALU calculation for unflagged pass-through operations | −4.8% | −5.9% | −3.0% |

The inlining-threshold series had three repetitions per build. The other two had four. PGO is the first choice for a release-build trial. The higher inlining threshold is a cheaper build experiment when training is unavailable. The exact threshold is LLVM-specific.

## M1 Max paced desktop

The Mac Studio ran the native Cocoa, Metal and Core Audio desktop from the same autonomous Maze snapshot with system volume at 1%. Each build discarded 360 refreshes, then presented 3,600 refreshes. Both reached turn 430, advanced the published scene counter from 203 to 1,370, executed 960,000,000 measured clocks in 60 seconds, and recorded zero work-deadline misses, audio underruns or audio queue resets. This is one capture per build.

| Host time per refresh | Release | Stock-trained PGO |
| --- | ---: | ---: |
| Machine advancement, p99 | 11.27 ms | 7.68 ms |
| Total frame work, p99 | 13.73 ms | 10.31 ms |
| Total frame work, maximum | 14.43 ms | 12.03 ms |

The additional 3.42 ms of p99 frame headroom was visible while the game continued to run at 16 MHz. Frame work ends before the pacer sleeps.

## Fidelity and remaining CPU candidates

On M5 Max, a separate replay of each variant matched the reference at every refresh or settled edit on cumulative guest clocks, native dispatches, audio frame count and a hash over the complete visible RGB and returned stereo PCM. The final serialized machine snapshots matched byte for byte. The M1 headless runs also matched guest clocks and dispatch totals. The release checkout passed `make test`. A clean build using the stock-trained CPU object passed `make test-all`, including component, debugger, desktop and guest integration suites.

A separate untimed trace counted attempts and retirements by latched microword. Two stock handlers stood out. [Native handlers](../../microcode/native/core.uasm) · [Processor edge ordering](../../spec/microarchitecture/processor-v1.md)

| Workload | LIT share of execute attempts | LIT attempts that retired | LOAD share of execute stalls |
| --- | ---: | ---: | ---: |
| Robo Maze | 12.81% | 99.52% | 34.75% |
| Copper-Blitter | 13.39% | 100.00% | 36.84% |
| EMACS | 13.83% | 99.30% | 41.83% |

For another source-level experiment, measure how many LOAD stalls are specifically waiting for an already-issued own bus transaction. On those edges, a shortcut would still sample the bus, honor fault and vector priority and advance the clock. For LIT, compare specialization of the exact latched microword against the PGO build. Guard admission, stack limits, fills and spills and preserve the observed pre-edge operands. Writable control store rules out identifying either handler solely by its address. The counts establish frequency. Neither specialization has a measured speedup.

## Reproducing stock-profile training

Use a separate macOS build tree with Apple Clang and the matching LLVM profile tool. Make does not track flag changes in object timestamps. The forced CPU rebuilds below select the intended compiler flags for each stage.

```sh
make build/native-stack-v6.c32u build/kernel.c32n build/bench-soccer.img build/bench-panel.img
make -W build/cpu-unit.c CPU_UNIT_CFLAGS='-O3 -fprofile-instr-generate' build/libcons32.a
profile_rt="$(cc -print-resource-dir)/lib/darwin/libclang_rt.profile_osx.a"
odin build tools/emulatorbench -collection:cons32=. -o:speed -out:build/cpu-train \
    -extra-linker-flags:"-u ___llvm_profile_runtime $profile_rt"
LLVM_PROFILE_FILE="$PWD/build/cpu-training.profraw" build/cpu-train \
    build/kernel.c32n build/bench-soccer.img build/bench-panel.img
xcrun llvm-profdata merge -o build/cpu-training.profdata build/cpu-training.profraw
cpu_flags="-O3 -fprofile-instr-use=$PWD/build/cpu-training.profdata -Werror=profile-instr-out-of-date"
make -W build/cpu-unit.c CPU_UNIT_CFLAGS="$cpu_flags" build/libcons32.a
make CPU_UNIT_CFLAGS="$cpu_flags" test-all
```

The measured profiles and experimental builds were generated locally. Adoption would require a release-build decision and retraining when the CPU source or compiler changes.
