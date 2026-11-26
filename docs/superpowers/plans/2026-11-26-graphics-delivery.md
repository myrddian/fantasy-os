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

The fixture intentionally drops a sprite. After publication, `STATUS` bits 1:0 are zero for idle and bit 2 remains set for the last render, giving `STATUS == 4`. Plan G1's `STATUS == 0` expression therefore needs correction. Record the corrected fixture and review evidence under G11. [Task 11 fixture](2026-11-26-graphics-device.md#task-11-the-guest-platform-header-and-compiled-fixture) · [Register semantics](../specs/2026-11-26-graphics-design.md#video-registers)

## Agent handoff and approval

1. **Coordinator assigns.** Record the two distinct agent IDs, the worktree and the approved prerequisite commits. Give both agents the same scope and acceptance criteria. Keep implementation and review in separate agent sessions.
2. **Implementer submits.** Deliver a scoped commit and hand off the base and candidate SHAs, the tests run with their outcomes, and any open questions or deviations. Change the ledger state to **In review** through the coordinator.
3. **Reviewer decides.** Inspect the settled candidate diff and independently run the relevant checks. Derive expected timing and pixel values from the design. Submit an explicit **Approved** or **Changes requested** verdict with the reviewed SHA, evidence and any findings. The reviewer returns findings to the implementer for fixes. A changed candidate returns to independent review.
4. **Coordinator closes.** Check that the approval identifies the candidate being integrated, confirm the required checks, integrate it on the delivery branch, and record the final commit and approval before marking **Finished**. If integration changes reviewed code, return the integrated candidate for review. Then release the dependent nodes. The coordinator's integration review accompanies the independent approval.

The coordinator records blockers and their owners, follows up on review findings, and updates the next ready nodes as approvals land. The final integration runs `make test` and `make test-desktop` and records both results with G14.

## Delivery ledger

**Ready to assign:** G01. Stage each later node when its prerequisite rows are **Finished**. States are **Pending**, **Implementing**, **In review**, **Changes requested**, **Blocked** and **Finished**. In the evidence column, record the base, candidate and integrated SHAs as they become available, the test results, and the independent review verdict or blocker. Link to longer results when available.

| Node | State | Implementer agent | Reviewer agent | Evidence or blocker |
| --- | --- | --- | --- | --- |
| G01 | Pending | — | — | — |
| G02 | Pending | — | — | — |
| G03 | Pending | — | — | — |
| G04 | Pending | — | — | — |
| G05 | Pending | — | — | — |
| G06 | Pending | — | — | — |
| G07 | Pending | — | — | — |
| G08 | Pending | — | — | — |
| G09 | Pending | — | — | — |
| G10 | Pending | — | — | — |
| G11 | Pending | — | — | Fixture status check above |
| G12 | Pending | — | — | — |
| G13 | Pending | — | — | — |
| G14 | Pending | — | — | ADR acceptance depends on the owner's decision |
