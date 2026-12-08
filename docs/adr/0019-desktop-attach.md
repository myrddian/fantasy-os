<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# 0019 · Attach to a running desktop

**Status:** Implemented.

## Decision

Launch `cons32-desktop` with `--listen SOCKET` to make its running machine available to
a local MCP client. `cons32-mcp --attach SOCKET` continues to speak MCP over stdio.
It handles initialization and tool discovery locally and connects to the desktop for each
tool call. A missing desktop is a tool error. The next call can reach a restarted desktop.
The desktop owns the machine, the disk session, and the debugger view for the lifetime of the
window. This adds attach mode to the host debugger in [ADR 0014](0014-host-debugger.md).

Serve at most one attach request per SDL frame, between SDL input polling and frame clock
advancement. Accept, read and write over nonblocking local sockets. Bound request size,
response size and the time a peer can hold a socket. A bridge sends a versioned envelope with
one newline-terminated JSON-RPC tool call. The desktop uses the same request validation and
result formatting as the headless server. A request with a lost reply can have changed the
machine, so the bridge reports the uncertainty and does not replay the request.

Require a short absolute socket path within a user-owned directory with no group or other
permissions. Refuse to replace an existing entry and unlink only the socket the desktop
created at clean shutdown. Each desktop can listen at a distinct pathname.

## Run control

The debugger window and MCP operate on the same view. Native steps and pauses use the
debugger's dispatch-edge semantics. Resume re-enables the desktop's regular frame clock.
A breakpoint stays active when the debugger window is hidden. Client disconnects leave run
state and breakpoints as they were. A paused machine queues guest input until it is resumed
or stepped. The existing desktop display freeze applies while paused.

The tool list covers console input and reads, inspection, native stepping and breakpoints.
Continuous clocks and audio remain under desktop control. Headless sessions retain their
private machine and virtual clock operations. Both transports expose the guest workspace tools.
An attached workspace request waits across frames for the guest supervisor to reply. The desktop
continues advancing the machine at its regular frame rate. A paused desktop declines new workspace
operations. [Workspace bridge ABI](../../spec/abi/workspace-v1.md)
Program runs keep the pending request across frames until the isolated guest task exits or the
bounded attach wait expires. Other tools retain the short attach timeout.

## Verification

`make test-attach` boots a desktop with dummy SDL drivers, attaches via the actual stdio
bridge, tests a shared breakpoint and native step, and checks the SDL framebuffer for shell
output typed through MCP. It also reconnects the same bridge across a desktop restart.
The test is included in `make test-desktop` on macOS and Linux.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
