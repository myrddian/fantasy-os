<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Lisp graphics and sound delivery graph

[Implementation plan](2026-11-28-lisp-graphics-sound.md) · [Phase 5e delivery](2026-11-27-lisp-world-delivery.md)

## Dependency graph

Solid arrows are delivery prerequisites. Dotted arrows show where a library adopts the shared
platform improvements. The library cores can start against v5.0 using their documented
bring-up paths. AV13 checks the two libraries and the shared improvements together on v5.1.

```mermaid
flowchart TD
    P5E[Phase 5e bounded delivery] --> AV00[AV00 Baseline and contract designs]
    AV00 --> AV01[AV01 Native v5.1 block operations]
    AV00 --> AV02[AV02 Device bus refusals]
    AV02 --> AV01
    AV02 --> AV03[AV03 Per-task latch and strict faults]
    AV00 --> AV04[AV04 CPU clock selectors]
    AV02 --> AV04
    AV04 --> AV03
    AV04 --> AV05[AV05 Kernel alarms and waits]
    AV03 --> AV05
    AV01 --> AV06[AV06 LIBC and language block access]
    AV00 --> AV07[AV07 Common guest library and call ABI]
    AV07 --> AV08[AV08 LIBGFX drawing and presentation]
    AV03 -. refusal reporting .-> AV08
    AV05 -. frame waits .-> AV08
    AV06 -. block uploads .-> AV08
    AV08 --> AV09[AV09 Graphics scene effects and demos]
    AV07 --> AV10[AV10 LIBSND voice and sample services]
    AV03 -. refusal reporting .-> AV10
    AV06 -. sample uploads .-> AV10
    AV10 --> AV11[AV11 MOD service and sound demos]
    AV05 -. alarms and sound end events .-> AV11
    AV09 --> AV12[AV12 Shared Lisp graphics and sound bridge]
    AV11 --> AV12
    AV12 --> AV13[AV13 Integrated Lisp graphics and sound]
    AV03 --> AV13
    AV05 --> AV13
    AV06 --> AV13
    AV13 --> AV14[AV14 Lisp graphics module]
    AV13 --> AV15[AV15 Lisp sound module]
    AV14 --> AV16[AV16 Packaged Lisp access and joint acceptance]
    AV15 --> AV16
    AV16 --> GUI[GUI phase]
```

## Deliverables and approval

| Node | State | Deliverable | Independent review evidence |
| --- | --- | --- | --- |
| AV00 | Finished | Pin the base, reconcile shared reservations and draft the CPU, kernel, LIBGFX and LIBSND designs. | The three independent proposal approvals are recorded below. `library_abi_reviewer` matched the proposal hashes and confirmed that the implementation plan selects the reviewed alternatives. |
| AV01 | Finished | Deliver all five block operations with independently checked timing. | Independent approval of `8596f4325ab87be4bde3a1b78c1b3e995a71633b5f450073560aeb5003f2946e`. All 19 joined files match `ffbc9574fff8f022a6f0f7b269ba1a69fb335eeaf3bc484743f2e7ce04c7f3f1`. The reviewer reproduced 35 clock measurements and verified progress, strict traps, snapshot replay, and byte-identical v5.0 microcode. |
| AV02 | Finished | Classify device refusals and implement CPU response, latch, observability and snapshot changes. | All 66 standalone files match the independently approved `0e8736a1b4b27294cc98e41341c7900f4b29b00f6bd59d19d5c006a45604aa16`. The separately approved AV01 join delivered native reason 14, exact refusal progress, and a Copper VBlank lock between two halfword bytes. |
| AV03 | Finished | Preserve refusal and strict state across kernel task switches and report strict faults. | All 34 integrated files match independently approved `1d0a5992e2a928cf3f19b2dad664ba3b69ba0b1f865abc11b00b30f355fe3909`. Guest task isolation and slot reuse, audited strict read and write recovery, fatal reasons 12 and 14, exact crash data, and byte-identical v5.0 kernel and microstores passed. |
| AV04 | Finished | Add consistent CPU clock reads through the v5.1 context contract. | All 31 integrated files match independently approved `a3d496cfc3468c11abeec711f0b0dd45fdeda63248e9833382bf41ffb9f4263c`. Rollover during stalls and IRQ stack switches, snapshot replay, passive MCP inspection, and byte-identical legacy control stores and C32N fixtures passed. |
| AV05 | Finished | Deliver timer alarms, cycle sleep and event waits. | Independent approval of `3b8c743b8c64fbef764c50e62c0b52074ec3dab0ab2798d00e9725655325e20d`. The 20 integrated files match `524ee31908aec24839b1644161c3545f39d83f76661eb1cde5de06d3404b8b9f`. Exact wrapped Timer 1 expiry, no early waiter, frame and sound acknowledgement races, task cleanup and three-pending-alarm snapshot and PCM replay passed. |
| AV06 | Finished | Expose block operations to C, HolyC32 and Lisp and use them in libc. | Independent approval of `3b47b35c33a73589cd389b4ce96b02e3d45a777a89e640b22122de189959e1de`. The 26 integrated paths match `0648977015a851be0761bcaf63cf37345042b411d327d61cf76109d5991841b9`. Four guest/host ELF files matched and 896 range cases passed. Marginal copy, overlap and fill costs per word fell to 29, 26 and 24 guest edges. |
| AV07 | Finished | Define and verify the common library link and calling convention. | Independent approval of `ba8eca69444217f82a34daccd169667fbdf7561f3fa9591f6d58268f1365464c`. All 12 files match. Seven host and guest ELF artifacts were identical. Both callers, the installed header and the existing tools-help path passed. |
| AV08 | Finished | Deliver LIBGFX drawing, scratch, text and presentation. | Independent approval of `bbcf40455a805bf036f7947c0cbb6c54826bf39f78c6a3a680f4c6281ba3e6e7`. The integrated 22 files match `f8c4225b39a4a2ed02624ec7e8d960ae24fcdea153cd8c23e5378ab22727c452`. Guest drawing, overlap, damage, atlas, progress and pixel-identical monitor and SDL frames passed. |
| AV09 | Finished | Deliver LIBGFX scene helpers, Copper builder and demo migration. | R2 independently approved at `a48d2875c3b71e94aad87e2bee7dd93e07033e711066e673f3f58800b0d14568`; 31 integrated files match `69481dd78d9e7cbe6ec6cec79f014c357ae5fa1787792a3074b91e2356fa9625`. Matched RGB and SDL, snapshot replay and the restored cadence of ten per 30 blanks. The first publication moved from blank 92 to 133. |
| AV10 | Finished | Deliver LIBSND samples, voices, synth and filter. | Independent approval of `64a73efccbdffff0aa990f0f86a5b0849b30ff6426435124628043859a26a6c1`. The 18 integrated files match `8c8a292bedeb42a04f328c975648258e0ea58a046882b14b17e53c8ad7dd2d5e`. Guest C and HolyC32, resource lifetime, synth, 44,100 stereo frames and the existing sound demos passed. |
| AV11 | Finished | Deliver MOD playback, sound effects and demo migration. | Independent approval of `6f302167e38192aba2f1a865c13551bf746546a5cc51d74b12018e13f8c32919`; all 57 integrated files match `2f6102e7eb64ff24822c6f2260b331885593638422f1a0383a0261f9e836eebc`. An independent oracle matched 1,503 guest deadlines. SDL audio and killed and normally exited loaders, including their 2 MiB arena reacquisition, passed. |
| AV12 | Finished | Give Lisp a single typed bridge to LIBGFX and LIBSND. | Independent approval of `03203228a0bc1740180a7ecced226da19d9214f6701d7ef06b565bb060ea9703`. All 39 integrated paths match `d2dfcfa980f5872736191d0d85a744bd8d3a31955a0ad5bf43940fe1aae19955`. Actual interpreted and native calls, 82 signatures, concurrent RGB and stereo, peer ownership checks and resave from legacy band generation 2 to 3 passed. |
| AV13 | Finished | Verify a live Lisp program using both libraries and their shared v5.1 paths. | `delivery_reviewer` independently approved R2 `747d5076a11d7ff063ff026304d867e348795f6d573218a4bf7140afe3c8f192`. All 38 paths match. The profiled guest verified exact refusal and wait behavior, responsive REPL during raster output and mixed sound, quiescent legacy resave, warm native startup, pixel-identical monitor and SDL captures, active stereo PCM, and clean COPBLIT exit. |

Each node has an implementer agent and a different reviewer agent once assigned. The coordinator
records both identities, the exact baseline and candidate digest, then integrates the reviewed
files after the reviewer approves that candidate. Scope or behavior changed during integration
returns to independent review before the node is marked **Finished**.

### AV00 assignments

| Scope | Implementer agent | Reviewer agent |
| --- | --- | --- |
| Block operations, refusal and timing contracts | `lisp_isa_implementer` | `lisp_isa_reviewer` |
| LIBGFX design | `blitter_implementer` | `blitter_reviewer` |
| LIBSND design | `libsnd_design_implementer` | `lisp_delivery_reviewer` |

Phase 5e merged into GitHub `main` at `ec51a9a` after independent review and the bounded full
suite. The merged baseline retains the U3 disk-read export and tools and covers Lisp in the
guest help index. [Phase 5e PR](https://github.com/myrddian/fantasy-os/pull/17)

The owner selected the v5.1 profile with v5.0 compatibility, buffered 1024 × 768 as the graphics
default, and one cooperative sound owner with in-memory effects. The individual specs record
these decisions and their remaining review questions.

| Proposal | Approved SHA-256 | Review focus |
| --- | --- | --- |
| [Native blocks, device refusals and precise waits](../specs/2026-11-28-native-blocks-device-refusals-precise-waits.md) | `ef521d808d72adfdb387bf51e883b5427be5354878bc8e14f05c3225263189f3` | Legacy decode, partial block progress, fault context, timer arithmetic, near deadlines and IRQ acknowledgement. |
| [LIBGFX](../specs/2026-11-28-graphics-library-design.md) | `de039258c7784835c1308ae93dc546844b15c62960ec0b4594f537ed23e5118d` | Draw-page epochs, release ordering, task lifetime, Lisp buffer access and hardware timing. |
| [LIBSND](../specs/2026-11-28-sound-library-design.md) | `f8b64c01fa0836a7febae42d9a44ba3f91e7617e789ae3d7751a9e37042137f5` | Cancellable MOD loading, replacement interlocks, exact tracker deadlines, refusal reporting and owner lifetime. |

### Planned independent assignments

| Node | Implementer agent | Reviewer agent |
| --- | --- | --- |
| AV01 | `block_ops_implementer` | `block_ops_reviewer` |
| AV02 | `device_refusal_implementer` | `device_refusal_reviewer` |
| AV03 | `fault_context_implementer` | `fault_context_reviewer` |
| AV04 | `clock_context_implementer` | `clock_context_reviewer` |
| AV05 | `kernel_wait_implementer` | `kernel_wait_reviewer` |
| AV06 | `block_access_implementer` | `block_access_reviewer` |
| AV07 | `library_abi_implementer` | `library_abi_reviewer` |
| AV08 | `libgfx_core_implementer` | `libgfx_core_reviewer` |
| AV09 | `libgfx_effects_implementer` | `libgfx_effects_reviewer` |
| AV10 | `libsnd_core_implementer` | `libsnd_core_reviewer` |
| AV11 | `libsnd_music_implementer` | `libsnd_music_reviewer` |
| AV12 | `lisp_device_bridge_implementer` | `lisp_device_bridge_reviewer` |
| AV13 | `lisp_device_delivery_implementer` | `delivery_reviewer` |

### GitHub main integration

While the AV release tests ran, [U4](https://github.com/myrddian/fantasy-os/pull/18) merged at
`d5126bc`. `u4_integration_implementer` resolved the merge and restored the documented NULL
returns for `calloc` and `realloc` when a program supplies its own libc startup. The v5.0 and
v5.1 kernels retain the U4 heap-lock exports in the same shim slots, followed by the v5.1
extensions on the v5.1 kernel. Both system disks include VI. The earlier artifact comparisons
in the graph apply to their reviewed pre-U4 baselines.

`u4_copblit_implementer` found that the 32 MiB guest publishes scene three one blank later
than the 16 MiB guest. The fixture captures the same scene in both guests at blank 142,
retaining its exact RGB, snapshot, animation, SDL and steady-cadence checks.

`u4_integration_reviewer` independently approved source tree
`27b96e2a32efa31643a6b3cf1cbdf9e0e9195072` before this ledger entry. The reviewer reproduced
the custom-startup regression, verified the repaired guest behavior and confirmed both RAM
sizes capture the expected scenes.

The allocator fix also moved the temporary ARGS ELF read from six to seven pages, shifting
its loaded code base by one page. The kernel regression test now verifies that ARGS reuses
pages from the released THREADS code range and waits for ARGS before comparing pool state.
`u4_integration_reviewer` approved this final source tree at
`7dd55c555a976517d2cbbb8bb8d8bbec17971a7e`.


### Lisp modules before GUI

| Node | Deliverable | Implementer | Independent reviewer | State |
| --- | --- | --- | --- | --- |
| AV14 | Reusable Lisp graphics sessions, drawing, bitmaps and presentation | `lisp_gfx_implementer` | `lisp_media_reviewer` | Finished |
| AV15 | Reusable Lisp sound sessions, scheduled music and in-memory effects | `lisp_snd_implementer` | `lisp_media_reviewer` | Finished |
| AV16 | v5.1 image packaging, ordinary Lisp access and combined acceptance | Coordinator | `lisp_media_reviewer` | Finished |

The v5.1 graphics and sound bridge is the dependency. This follow-on starts at `dae32ad`,
which includes FAT v3 and the existing Lisp game examples. An approval must name the candidate
and record the guest checks before the coordinator marks its node **Finished**.

AV14 review approved `GFX.LSP` at SHA-256
`1d876e80f2fc6b5713694c1fbc553c31d2defb22a6d245d023a59d01d77f904a` and its fixture at
`9b164091dfedfa2446ed1693632f884e9aa6f8a8dca5f243e2220b09b9a7d2a7`. From the packaged
Lisp prompt the reviewer verified the 1024 × 768 default, peer rejection, unwind and reopen,
invalid slices, and nine independently calculated SDL RGB pixels from the public drawing API.

AV15 review approved `SND.LSP` at SHA-256
`9a80b1deb1f1aad8a3b55f6c23ade9f1ba50c8f214175742452cdd3ce6b56b31` and its fixture at
`243a83c25d063f6cb80756f7e560ca4e856d9f0e9e0ab90e25780231d8943701`. The reviewer checked failed
open rollback, unwind, sliced PCM upload, owner isolation and reopen. Packaged Lisp played MOD
music and a panned sample effect while presenting graphics and evaluating at the REPL. All
4,410 sampled stereo frames were active, followed by 4,410 silent frames after shutdown.

AV16 review approved the installer, public docs and integration fixtures with manifest SHA-256
`dddadbe9103c68fe12d88d6a67e27e3b88cbb6ecba165c205ffd46c6df3b7567`. The reviewer extracted both
modules from the FAT v3 v5.1 image and matched them byte for byte. The seed REPL loaded both files
at the ordinary prompt, exercised both devices concurrently and closed them cleanly. A separate
case compiled a Lisp client with the installed guest compiler source and called both public APIs.
The v5.0 disk retained its existing Lisp files. The normal gate exposed inherited FAT v3 boot
budgets in the symbol/debugger fixtures. Moving observation from 12M to 16M guest edges restored
the checks on both RAM sizes and preserved the debugger's final 48M-edge comparison.

The sound regression target also had inherited FAT v3 boot waits. The reviewer confirmed the
shell prompt was present at 30M edges and both autoplay demos were active at 50M. Their existing
PCM, quit and cleanup assertions pass with those observation points. All other `make test`
targets passed in the normal run, and the corrected `test-sound-software` passed separately.

The GitHub release integrated `3fb2d04`, which optimises Lisp evaluator dispatch and
power-of-two division. `lisp_media_reviewer` approved exact source tree
`2d2b211148190b6ee7ae330455b5973061d182fe` before this ledger entry. The reviewer confirmed the
bridge still dispatches graphics and sound through their dedicated paths, with ownership,
cleanup, and portable band rules preserved. The desktop sound fixture now allows 240 vblanks
for FAT v3 boot and guest playback. It completed at 51,942,303 guest edges and retained the
byte-for-byte `/SOUND.OK` assertion.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
