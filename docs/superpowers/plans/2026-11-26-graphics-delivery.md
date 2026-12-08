<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 graphics delivery graph and ledger

Each node delivers one task from Plan G1. Codex coordinates delivery by assigning an implementer agent
and a separate reviewer agent, verifying the handoff, and updating the ledger. Plan G1 defines the
implementation and checks for each task. The graphics design defines the expected hardware and host
behavior. [Plan G1](2026-11-26-graphics-device.md) · [Graphics design](../specs/2026-11-26-graphics-design.md) · [ADR 0013](../../adr/0013-graphics-device.md)

## Dependency graph

An arrow points from a prerequisite to its dependent. A node is ready to assign when every incoming prerequisite is **Finished**. Nodes with no dependency between them can proceed in separate worktrees. The coordinator sequences changes to shared files, especially `video_internal.h`, `video_main.c`, Odin bindings and the Makefile.

```mermaid
flowchart TD
    G01["G01 Specifications and layout"] --> G02["G02 Register and window access"]
    G02 --> G03["G03 Frame timing and publication"]
    G02 --> G04["G04 Tiles and scrolling backgrounds"]
    G04 --> G05["G05 Affine background"]
    G03 --> G06["G06 Plain sprites and layer priority"]
    G04 --> G06
    G06 --> G07["G07 Affine sprites"]
    G07 --> G08["G08 Sprite budget and accounting"]
    G03 --> G09["G09 Shared frame composition"]
    G08 --> G10["G10 Snapshot replay and vblank runs"]
    G09 --> G10
    G08 --> G11["G11 Guest header and compiled fixture"]
    G09 --> G11
    G05 --> G12["G12 Desktop and benchmark"]
    G10 --> G12
    G11 --> G12
    G12 --> G13["G13 End-to-end demo"]
    G13 --> G14["G14 Documentation and measurements"]
```

G04 uses the register and layout interfaces while G03 builds the frame clock. G05 extends the sampler that G06 uses for layer priority, so their implementation can proceed independently. G09 needs G03's latched presentation state and published buffer contract. G10 and G11 both need the completed sprite accounting and frame composition. G12 brings the affine background and both host and guest paths together for the benchmark and demo.

## Deliverables and review evidence

The evidence below highlights what the reviewer should verify. Each review also covers the checks in the linked Plan G1 task.

| Node | Prerequisites | Deliverable and review evidence |
| --- | --- | --- |
| G01 | — | [Specifications and layout](2026-11-26-graphics-device.md#task-1-specifications-versions-and-layout). Bus v3, MMIO v4, snapshot v7 and ABI v9 agree with the offsets, reset values, IRQ mask and legacy fixtures. |
| G02 | G01 | [Register and window access](2026-11-26-graphics-device.md#task-2-register-decode-and-the-graphics-window). Verify rejected writes leave state intact, inspection is side-effect-free, and graphics and legacy stores take three and two edges respectively. |
| G03 | G02 | [Frame timing and publication](2026-11-26-graphics-device.md#task-3-frame-clock-submit-and-publish). Verify submit, busy and ready transitions, same-edge publication, late renders, VRAM write refusal, presentation latches and IRQ 6. |
| G04 | G02 | [Tiles and scrolling backgrounds](2026-11-26-graphics-device.md#task-4-tiles-text-backgrounds-and-the-scene-palette). Verify tile nibble order, map sizing, scroll wrap, flips, palette banks, transparency and signed rounding. |
| G05 | G04 | [Affine background](2026-11-26-graphics-device.md#task-5-the-affine-background). Independently check identity, rotation, scaling, negative references and wrap behavior for BG1. |
| G06 | G03, G04 | [Plain sprites and layer priority](2026-11-26-graphics-device.md#task-6-plain-sprites-priority-and-clipping). Verify pivots, clipping, extreme coordinates, layer order and transparency using the task's temporary sprite acceptance rule. |
| G07 | G06 | [Affine sprites](2026-11-26-graphics-device.md#task-7-affine-sprites-and-512--512-sources). Verify rotation, scaling, flips, negative floor, 512 × 512 source and the extreme matrix fixture. |
| G08 | G07 | [Sprite budget and accounting](2026-11-26-graphics-device.md#task-8-the-sprite-budget-and-render-accounting). Verify exact-fit and overflow decisions, zero-cost and transparent sprites, counters and timing. |
| G09 | G03 | [Shared frame composition](2026-11-26-graphics-device.md#task-9-the-single-composition-path). Verify both raster sizes, legacy text, key and clip rules, offscreen scaling, and use of the published scene size. |
| G10 | G08, G09 | [Snapshot replay and vblank runs](2026-11-26-graphics-device.md#task-10-snapshot-validation-and-replay). Reject invalid state and confirm busy-snapshot replay reproduces the publication edge, RGB bytes and device state. |
| G11 | G08, G09 | [Guest header and compiled fixture](2026-11-26-graphics-device.md#task-11-the-guest-platform-header-and-compiled-fixture). Verify guest packing and the integer box helper, fixture pixels and counters, and compiler self-check. Apply the status rule below. |
| G12 | G05, G10, G11 | [Desktop and benchmark](2026-11-26-graphics-device.md#task-12-the-desktop-and-the-benchmark). Verify raster-sized SDL presentation, pointer bounds, frame export and worst-case `render_edges=175616`. |
| G13 | G12 | [End-to-end demo](2026-11-26-graphics-device.md#task-13-the-end-to-end-demo). Verify the 1024 × 768 desktop probes, the published-frame count and byte equality for replay, SDL and monitor output. |
| G14 | G13 | [Documentation and measurements](2026-11-26-graphics-device.md#task-14-documentation-provenance-and-measurements). Review benchmark medians and environment, README commands, FPGA notes, provenance and the final suites. Record the owner's decision before changing ADR 0013 to **Accepted**. |

### G11 status check

The fixture intentionally drops a sprite. After publication, `STATUS` bits 1:0 are zero for idle and bit 2 remains set for the last render, giving `STATUS == 4`. The compiled fixture and Plan G1 now use that value. [Task 11 fixture](2026-11-26-graphics-device.md#task-11-the-guest-platform-header-and-compiled-fixture) · [Register semantics](../specs/2026-11-26-graphics-design.md#video-registers)

## Agent handoff and approval

1. **Coordinator assigns.** Record the two distinct agent IDs, the worktree and the approved prerequisite commits. Give both agents the same scope and acceptance criteria. Keep implementation and review in separate agent sessions.
2. **Implementer submits.** Deliver a scoped commit and hand off the base and candidate SHAs, the tests run with their outcomes, and any open questions or deviations. Change the ledger state to **In review** through the coordinator.
3. **Reviewer decides.** Inspect the settled candidate diff and independently run the relevant checks. Derive expected timing and pixel values from the design. Submit an explicit **Approved** or **Changes requested** verdict with the reviewed SHA, evidence and any findings. The reviewer returns findings to the implementer for fixes. A changed candidate returns to independent review.
4. **Coordinator closes.** Check that the approval identifies the candidate being integrated, confirm the required checks, integrate it on the delivery branch, and record the final commit and approval before marking **Finished**. If integration changes reviewed code, return the integrated candidate for review. Then release the dependent nodes. The coordinator's integration review accompanies the independent approval.

The coordinator records blockers and their owners, follows up on review findings, and updates the next ready nodes as approvals land. The final integration runs `make test` and `make test-desktop` and records both results with G14.

## Delivery ledger

Stage each node when its prerequisite rows are **Finished**. States are **Pending**, **Implementing**, **In review**, **Changes requested**, **Blocked** and **Finished**. In the evidence column, record the base, candidate and integrated SHAs as they become available, the test results, and the independent review verdict or blocker. Link to longer results when available.

| Node | State | Implementer agent | Reviewer agent | Evidence or blocker |
| --- | --- | --- | --- | --- |
| G01 | Finished | `g01_implementer` | `g01_reviewer` | Base `7c53bf9`, approved and integrated `d042be2`. Both agents passed `make test`. Reviewer verified layout, reset and preservation at the byte level. |
| G02 | Finished | `g02_implementer` | `g02_reviewer` | Base `d042be2`, approved and integrated `e02f7cc`. Both agents passed `make test`, including three-edge graphics and two-edge legacy stores. |
| G03 | Finished | `g03_implementer` | `g03_reviewer` | Base `e02f7cc`, approved and integrated `a7b7722`. Both agents passed `make test`, including VB, IRQ 6, render timing and rejection fixtures. |
| G04 | Finished | `g04_implementer` | `g04_reviewer` | Base `a7b7722`, approved and integrated `5afbcbe`. `make test` and independent sanitizer probes passed. |
| G05 | Finished | `g05_implementer` | `g05_reviewer` | Base `2368c8e`, approved and integrated `1198871`. Full suite and independent sanitizer probes for signed extremes, wrap and publication passed. |
| G06 | Finished | `g06_implementer` | `g06_reviewer` | Base `98a0836`, approved and integrated `2368c8e`. Full suite and sanitized sprite clipping and priority fixtures passed. G08 owns sprite accounting. |
| G07 | Finished | `g07_implementer` | `g07_reviewer` | Base `1198871`, approved and integrated `08d6654`. Full suite and sanitized affine extremes, clipping and 512 × 512 fixtures passed. |
| G08 | Finished | `g08_implementer` | `g08_reviewer` | Base `08d6654`, approved and integrated `4f54e50`. Full and sanitized suites verified budget, counters and the exact 175,616-edge cap. |
| G09 | Finished | `g09_implementer` | `g09_reviewer` | Base `5afbcbe`, approved and integrated `98a0836`. Full suite, sanitizers and full-byte 1024 × 768 monitor PPM checks passed. |
| G10 | Finished | `g10_implementer` | `g10_reviewer` | Base `4f54e50`, approved and integrated `223a5e1`. Full suites passed. Busy restore matched exact edge and bytes. The 100,000-vblank option was exercised with early halt. |
| G11 | Finished | `g11_implementer` | `g11_reviewer` | Base `223a5e1`, approved and integrated `4520e0a`. Full suite, compiler self-check, fixture TOS `0xF`, HolyC32 and independent arithmetic checks passed. |
| G12 | Finished | `g12_implementer` | `g12_reviewer` | Base `4520e0a`, approved and integrated `c6605dd`. Dummy SDL and benchmark passed. Forced short writes preserved existing output after the atomic export fix. |
| G13 | Finished | `g13_implementer` | `g13_reviewer` | Base `c6605dd`, approved and integrated `92999b9`. 66 publications by vblank 180, zero drops. Monitor, SDL and both replay PPMs matched byte for byte. |
| G14 | Finished | `g14_implementer` | `g14_reviewer` | Base `92999b9`, approved and integrated `6f8d100`. Benchmark, docs, FPGA totals and both suites verified. ADR 0013 remains Proposed. |

## Whole-branch review

`final_graphics_fixer` refreshed graphics exports for the selected vblank count and clarified the
separate `frame_size` and `frame_rgb` interfaces. `final_graphics_reviewer` approved `9ab9298`,
verified the full suite, and confirmed that monitor and SDL exports matched through the
180 → 179 → 180 sequence without cleaning. The approved fix is integrated.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
