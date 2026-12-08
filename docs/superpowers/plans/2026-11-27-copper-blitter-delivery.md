<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 Copper and Blitter delivery graph and ledger

[Implementation plan](2026-11-27-copper-blitter.md) · [Technical design](../specs/2026-11-27-copper-blitter-design.md) · [ADR 0017](../../adr/0017-copper-blitter.md)

## Dependency graph

Each arrow points from a prerequisite to its dependent. All prerequisites must be **Finished**
before a node can be approved and integrated. The coordinator may start scoped work on a settled
interface while the preceding review runs. Independent nodes may run in parallel with separate
file scopes. The coordinator sequences edits to shared register dispatch, frame ticks,
composition, component test drivers and the Makefile.

```mermaid
flowchart TD
    CB01[CB01 Architectural contract] --> CB02[CB02 Device layout and bus plumbing]
    CB02 --> CB03[CB03 Copper rendering and display]
    CB03 --> CB04[CB04 Blitter and framebuffer pages]
    CB04 --> CB05[CB05 Snapshot validation and replay]
    CB04 --> CB06[CB06 Host inspection]
    CB04 --> CB07[CB07 Guest API, cleanup and showcase]
    CB05 --> CB08[CB08 End-to-end verification and measurement]
    CB06 --> CB08
    CB07 --> CB08
```

## Deliverables and independent review evidence

| Node | Deliverable | Reviewer evidence |
| --- | --- | --- |
| CB01 | [Architectural contract](2026-11-27-copper-blitter.md#cb01--architectural-contract) | Check versioned layouts and edge ordering, independently calculate the memory and timing budget, and verify Copper latching and page publication can be implemented on a line renderer. |
| CB02 | [Device layout and bus plumbing](2026-11-27-copper-blitter.md#cb02--device-layout-and-bus-plumbing) | C, Odin and snapshot layout agree. Reset clears new storage, preserves disk and sample RAM, and leaves legacy bus behavior correct. |
| CB03 | [Copper rendering and display](2026-11-27-copper-blitter.md#cb03--copper-rendering-and-display) | Hand-derived RGB and edge expectations, malformed list rejection, edits around SUBMIT and VB, and 2× offset mapping. |
| CB04 | [Blitter and framebuffer pages](2026-11-27-copper-blitter.md#cb04--blitter-and-framebuffer-pages) | Derive exact clipped and overlapping transfer results, lane guards and duration. Verify hidden work and same-edge VB publication. |
| CB05 | [Snapshot validation and replay](2026-11-27-copper-blitter.md#cb05--snapshot-validation-and-replay) | Malformed payloads fail transactionally. Mid-operation and pending-flip saves reproduce output, state and exact publication edges. |
| CB06 | [Host inspection](2026-11-27-copper-blitter.md#cb06--host-inspection) | Check debugger and MCP against the machine I/O view. Compare guest state, clocks and RGB across inspected and uninterrupted runs. |
| CB07 | [Guest API, cleanup and showcase](2026-11-27-copper-blitter.md#cb07--guest-api-cleanup-and-showcase) | Boot the system disk and observe the effects. Exercise clean exit, forced kill and trap cleanup, including cancellation of an unpublished page. |
| CB08 | [End-to-end verification and measurement](2026-11-27-copper-blitter.md#cb08--end-to-end-verification-and-measurement) | Independently exercise the benchmark and both test suites. Check replay and the byte match between monitor and SDL at the selected virtual blank. |

## Handoff and approval

1. The coordinator assigns an implementer agent and a different reviewer agent for every node.
   Assign scope, acceptance criteria, prerequisites and a checkout or file boundary. Each agent uses
   a separate session. The reviewer inspects the candidate without editing it.
2. The implementer hands off the base and candidate identifiers, changed files, check results, and
   any deviations or dependencies. Use commit SHAs when available, or record a reproducible digest
   of the scoped files for uncommitted candidates. The coordinator records **In review**.
3. The reviewer independently verifies the candidate and returns **Approved** or **Changes requested**
   with the candidate identifier, test evidence and findings. For changes requested, the implementer
   fixes the issues and hands off a new candidate, which receives another independent review.
4. The coordinator verifies approval matches the integrated candidate, checks cross-node behavior
   and records the evidence before marking **Finished**. A change to reviewed behavior during
   integration goes back to the reviewer. Only the owner can accept ADR 0017.

## Delivery ledger

| Node | State | Implementer agent | Reviewer agent | Evidence or blocker |
| --- | --- | --- | --- | --- |
| CB01 | Finished | `design_implementer` | `design_reviewer` | Approved SHA-256 `f5a84296376b4fa58eedd208dbd9e1413206bc560629aa4d8b4b3b39c82d0842`. Independent layout, timing, peak bandwidth and document checks passed. Baseline `make test` and `make test-desktop` passed at `6d68a71`. ADR remains Proposed. |
| CB02 | Finished | `layout_implementer` | `layout_reviewer` | Approved manifest SHA-256 `138cf3b6ed228dea7945b1bcdf3bbd3d38f53a4379169aa29145c0bd9e24f48e`. Both agents passed `make check test-core test-devices`. Independent ASan/UBSan probes covered layout, reset, wait counts, lanes, register masks and physical locks. |
| CB03 | Finished | `copper_implementer` | `copper_reviewer` | Approved manifest SHA-256 `57bfafe172adc0bf653f9ed4f413ff90e6309d29cd76c16d47d218f34531b5dc`. Both agents passed video tests. Sanitizers and an independent bus and composition probe covered same-edge latching, bank locks, 2× clipping, palette moves and malformed lists. |
| CB04 | Finished | `blitter_implementer` | `blitter_reviewer` | Approved SHA-256 `e35b98b54fdbd4161dfe8c1656e6ff4379a8377ab96677d8e17e5b4f1eebea0c`. Both agents passed the video suite and separate sanitizer probes. Implementer also passed 2,000 seeded cases. Independent probes verified exact retirement, same-edge flip and release ordering. |
| CB05 | Finished | `snapshot_implementer` | `snapshot_reviewer` | Approved manifest SHA-256 `be8034c2131d9d23539711a07b839ee8624619f0a1bc5c20b553712066f0c7ba`. Both agents passed video and 76 machine tests. Independent MMIO replay after disabling and re-enabling buffering reproduced the exact retirement and flip edge, device bytes and RGB. |
| CB06 | Finished | `host_implementer` | `host_reviewer` | Approved manifest SHA-256 `22be1727559ec5e383f0f130276fe1fea56dbf8b8815bd1a070c73a04c2eaeb1`. Both agents passed MCP, 45 UI tests and real desktop attachment. Independent queries showed active Copper and Blitter state at a fixed clock. Debugger pause, step and resume reproduced CPU, RAM, device and RGB bytes. |
| CB07 | Finished | `guest_implementer` | `guest_reviewer` | Approved manifest SHA-256 `013e17caa34915529c825b625e8f0ad6faba5c62f7bcd475dd61dd0e4e45c54d`. Independent tests covered ownership contention and release, exit/kill/trap, shell launch and return, fixed pixel probes, animation in both regions, and byte-identical SDL, monitor and replay exports. |
| CB08 | Finished | `integration_implementer` | `integration_reviewer` | Approved manifest SHA-256 `10de74bb762585c6a3791345ab964d6261c661f36b87ab038d2ae255f2850e5c`. Reviewer and coordinator passed `make test`, `make test-desktop` and `make bench-video`. Exact peak costs were 177,663 render edges and 1,579,040 Blitter edges. Showcase pixel probes, animation, replay and SDL byte comparison passed. |

## Integrated evidence

The delivery worktree is `codex/copper-blitter` based on `6d68a71`. The coordinator captured
the system-disk demo at vblank 60, edge 16,000,000. The monitor and SDL PPMs matched with
SHA-256 `5f35776d6080849492331de0a212d5e0419c57e85db480cedfb85e1fc51628a0`.
The benchmark measurements and outstanding board checks are in the
[FPGA verification notes](../../fpga-and-verification.md#copper-and-blitter).

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
