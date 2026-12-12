# Graphics V2: handover and rescue point (2026-12-11, updated 2026-12-12)

Everything another agent needs to pick up the Graphics V2 implementation. Read this first, then
the files it names.

## Where the work is

- **Repository:** `myrddian/fantasy-os` (GitHub, `origin`). Main checkout: `/Users/enzoreyes/fantasy-os`.
- **Worktree:** `/Users/enzoreyes/fantasy-os/.claude/worktrees/clever-torvalds-d4a670`.
- **Branch:** `claude/graphics-v2-impl`, based on `origin/main` at `993de8ff` (PR #62). About 75
  commits ahead. Pushed to `origin/claude/graphics-v2-impl` as a backup (2026-12-11, owner approved); no PR. Nothing is merged.
- **Never push or merge without the owner's say-so.** Never enable auto-merge.

## How to work here

- Read `AGENTS.md`, `CLAUDE.md`, `docs/coding-standard.md` first.
- Run make as `PATH="/usr/bin:$PATH" make test` (Anaconda's jq 1.6 and Homebrew GNU ar break it).
  `make test` before every commit; `make test-all` once before the branch is offered for merge.
  Never run `make test-selfhost` or `make test-slow` unless the owner asks.
- Commit trailer: `Co-Authored-By: <the model that did the work> <noreply@anthropic.com>`.
- Model note (2026-12-11): the Fable model limit resets on 17 December; use Opus (design, review) and Sonnet (simpler implementation) until then.
- Process: superpowers *subagent-driven development*. One implementer per task, then an
  independent reviewer (task spec + code quality), fix loop up to 5 rounds, minors deferred in
  the ledger. Shared rules: `.superpowers/sdd/implementer-common.md` and `reviewer-common.md`.
  Briefs come from the plan with the skill's `scripts/task-brief`; review diffs with
  `scripts/review-package <plan> <base> <head>`.
- **Ledgers** (git-ignored, local only): `.superpowers/sdd/<plan>/progress.md`. The master ledger
  is `.superpowers/sdd/2026-12-10-graphics-v2-impl/progress.md`; it holds every owner decision
  in date order. Task briefs, reports and reviews sit beside each ledger.
- Every libgfx task must keep V1's stepped edges from growing (batch `1605 5733 4738 1764 3555`,
  raster copy `1512 3775 3199 3660 3272`) and keep V1/V2 frames byte-identical
  (`make test-libgfx-identity`, `cons32-gfxdiff`). Measure frame costs with FRAME_COST or the
  frame timeline, not timer 0 (it wraps at 160,000 edges).

## Design documents

- `docs/adr/0038-graphics-v2-contract.md`: the V2 contract. §9 freezes the V1-style libgfx
  calls; §10 splits graphics into two libraries chosen at link time.
- Specs: `spec/devices/mmio-v14.md`, `spec/bus/memory-v9.md`, `spec/abi/libgfx-v3.md`,
  `spec/abi/libgfx-v3-frames.md`, `spec/abi/kernel-v8.md` (interim V2 section), snapshot v19,
  ABI v22.
- Plans in `docs/superpowers/plans/`: master `2026-12-10-graphics-v2-impl.md` (with *Open design
  issues*), stage plans `…-stage2-upload-bus` to `…-stage8-kernel`, and
  `2026-12-11-graphics-v2-frame-timeline.md`.

## State

| Part | State |
|---|---|
| Stages 1–6 (device model, upload/bus, CP transfers, pixel processors, snapshot/ABI, hosts) | Done, reviewed |
| Frame timeline (host-side frame clock) | Done, reviewed |
| Stage 7 (LIBGFX V1 calls on V2) Tasks 1–9, 3K, 9P | Done, reviewed |
| Stage 7 Task 10 (scene Copper as row tables) | **Parked** on branch `claude/graphics-v2-v1compat-task10-wip` (failing test only) |
| Stage 7 Tasks 11 and 13, the V1 library's hold restore | Not started; V1 stream |
| V2 library and the kernel on V2 (the V2 library plan, Tasks 1–16) | **Done, reviewed** (2026-12-12): see "V2 stream: done" below |
| Final whole-branch review, merge | Not started |

## Two work streams (owner, 2026-12-11)

The owner halted the V1 port on 2026-12-11: **get V2 working on its own, with no V1 layer**.
The V1-compatibility work is handed to another agent with free tokens. The streams touch
different files and can run in parallel on separate branches.

### V2 stream (this branch, `claude/graphics-v2-impl`)

1. **Stage 7 Task 12 — start the V2 library** (ADR 0038 §10): a separate static library with
   assets and list mode; its open fails on a V1 machine. The owner amendment is at the top of
   Task 12 in the Stage 7 plan.
2. **Design the rest of the V2 library** (brainstorm, ADR 0038 amendment, plan):
   - the retained command list (open design issue (d));
   - interrupt source 10, FRAME_PUBLISHED, raised when a flip completes (mmio-v14, C17 model,
     tests), which the kernel enables to wake graphics waiters;
   - hold handling: the kernel saves nothing; V2 programs get `LOST` for uploaded resources and
     resubmit (V2 is immediate mode).
3. **Rewrite Stage 8 for V2** from the owner decisions at the top of its rulings table, and
   implement it: kernel device layer, BlitWait compatibility wait, epoch, source 10, system
   callers moved to the V2 library.
4. Final review, deferred minors, `make test-all`, offer the branch.

### V2 stream: done (2026-12-12)

The V2 library plan (`2026-12-11-graphics-v2-library.md`) is complete on this branch, every task
reviewed; its ledger and reports are in `.superpowers/sdd/2026-12-11-graphics-v2-library/`.

| Tasks | Commits | What works |
|---|---|---|
| 1 | b717fb26 | Interrupt source 10, FRAME_PUBLISHED, in the device model |
| 2–8 (and 7B, 7C, 8 fixes) | 7988b900 … a0667e81 | LIBG2 (`build/libg2.o`, `/SYS/LIB/LIBG2.O`, `<cons32_g2.h>`): sessions, frames and fences, palette and display calls, assets, raw list mode, the retained draw list with passes and incremental writes, release and debug builds, text through the atlas |
| 9 | 3eff5ae4 | Kernel ABI v9 (`spec/abi/kernel-v9.md`), accepted by the owner 2026-12-12 |
| 10 | f1dcc5f3 | One kernel image binds V1 or V2 at boot (the device layer, `kernel/gfx_device*`); `make test-kernel-v2` runs the test kernel on V2 |
| 11 | 8cc0498f | GraphicsWait on source 10; BlitWait waits for a quiet device on V2 |
| 12 | 7ad6f126 | The epoch, GraphicsOwned, GraphicsRestores; borrowing and task end on V2 |
| 13 (and fixes) | c4b88cfd, bb07f580, f7809084, 8cbb12ab | Hold, return and resume with no save and the kernel's bind frame; LIBGFX's V2 driver rebinds after a handover, so the GUI keeps working |
| 14 (and fixes) | 2ce7d289, 051fb90a, 29a8fcc3 | LIBG2 on the kernel's services: CONFLICT, LOST, `g2_restore`; the handover race swept before every guarded span |
| 15 | 21708211 | The system on V2: consoles, the GUI on LIBGFX's V2 driver, a scene pane not available, the GUI lending to a LIBG2 program and holding and resuming it (`make test-system-v2`) |
| 16 | (this task) | COPBLIT2, the copper-blitter demo on LIBG2 (`/DEMO/COPBLIT2` on `system-v2.img`), at 60 Hz; measurements in `docs/research/perf-log.md` |

Deferred tests, recorded in the task reports: `wait_on_publication` (the kernel's task table has
no switch count), `no_exports_no_open` (needs a kernel built without the four exports) and a
forced partial failure of `g2_restore`.

### V1 stream (hand to another agent)

Branch from `claude/graphics-v2-v1compat-task10-wip` (or from the V2 branch tip) and work in its
own worktree. It is compatibility only: the frozen V1 calls on the V2 device (ADR 0038 §9).

1. **Stage 7 Task 10 — the scene Copper as row tables.** Plan text: Task 10 of
   `2026-12-10-graphics-v2-stage7-libgfx.md`. The WIP branch has the failing
   `identity_scene_copper` test. Carried items:
   - mark F17, F18 (trimmed), F19/G22, F20, the >26-extent refusal and the kept staged map value
     "accepted by the owner 2026-12-11" in `spec/abi/libgfx-v3*.md`;
   - the F20 example in `libgfx-v3-frames.md` says two rows (512 bytes); it is three (768);
   - `v2_stores.c` (~lines 92 and 150): if the head entry is staged and the tail's staging upload
     then fails, the older staged value at the head's address is lost; restore it or document it;
   - row tables are a residency unit and must work with streaming and F20's kept rows;
     `gfx2_residency_reset` stays the single invalidation entry.
2. **Stage 7 Task 11 — scene sessions and sharing** (plan Task 11).
3. **The V1 library's hold restore** (owner design, 2026-12-11): after a hold the kernel saves
   nothing, so the V1 library keeps a log of a program's raster drawing (with compaction and a
   fallback to `LOST` on overflow) and RAM copies of its V1-style uploads (tiles, maps, bitmaps),
   and replays them when the graphics epoch changes. Needs a short design first.
4. **Stage 7 Task 13 — both devices in `make test`, demos, measurements.** Carried: measure the
   streamed submit CPU (the cut's worst case is about 26³ iterations) with a wrap-safe clock;
   explain Task 9's "ten vertical blanks" figure; Task 9 minors 4 (eviction ignores placement)
   and 5 (`gfx2_needs_fit` reads two registers per call); optional streaming follow-ups (a graded
   fallback; one TRAM offset for an extent shared by groups).

5. **`scripts/graphics-v1-only.txt`** (V2 library plan ruling N14): the programs that stay on
   LIBGFX and were not tested on V2 by the V2 stream. Each needs a V2 build or a decision at the
   cut-over.
6. **LIBGFX's commit path and refusals** (V2 library Task 7C concern): LIBG2 trusts the
   program's commands in its release build and relies on the device's refusal; LIBGFX's V2
   driver should report a refused commit to its caller as LIBG2 does, not only in its debug
   checks.

Rules for both streams: V1 stepped edges must not grow (the baseline since Task 13 is batch
`1607 5735 4740 1766 3557`, raster copy `1514 3775 3199 3660 3272`; see the perf log), V1/V2 frames stay byte-identical, and
`gfx2_*` driver code shared by the two libraries must stay behaviour-preserving for both.

## Owner decisions not yet in a committed spec

All are in the master ledger. The ones a successor must not miss:

- Accepted 2026-12-11: F17, F18 (trimmed), F19/G22, F20, the >26-extent refusal, and keeping an
  older staged map value after a failed upload. The spec still reads "pending" for them (V1
  stream item 1).
- Stage 8: K1 accepted; K2 → BlitWait is a real wait for the device to be quiet; K3 → source 10;
  K6/K7/K8/K10/most of K14 → no kernel save, library-side restore; the rest accepted as written.
- V2 is immediate mode, V1 persistent. A program links one library, never both.

## Open design issues (master plan)

(a) framebuffer read-back inside bands; (b) the PP dispatch model; (c) a row-synchronous VRAM
engine; (d) the retained command list, which LIBG2's draw list answers for V2; (e) the
decoded-command cap; (f) the sequencer and DMA redesign (owner 2026-12-12, after V2 and before
RTL work). None blocks the V1 stream.
