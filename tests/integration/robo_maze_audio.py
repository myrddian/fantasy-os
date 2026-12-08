# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Check all four Robo Maze scores on the live sound device.

Run with python3 tests/integration/robo_maze_audio.py MCP KERNEL IMAGE.
"""

from pathlib import Path
import shutil
import sys
import tempfile
from typing import NamedTuple

from robo_maze import (
    EDITOR, FLOOR, MODE, NOTICE, RUN, TICKS, TRACK, Machine, edit, enter_slot, expect, glyphs, launch, pick_mode,
    new_run, press_key, replace, tick,
)


HZ = 16_000_000
# A replay of the generated Switchback for seed 81.
SWITCHBACK = "lbbbbflblbbbflblbbbblfffffffffflbwfffffffffbbbbbbbbbflblbbbbbbbbblbbbbbbbbbblbbbbwf"


def advance(machine, clocks):
    while clocks > 0:
        batch = min(clocks, 48_000_000)
        machine.step(batch)
        clocks -= batch


def stereo(machine):
    stats = machine.tool("sound_measure", clocks=HZ)
    low, high = sorted((stats["rms_left"], stats["rms_right"]))
    assert stats["frames"] == 44_100 and stats["nonsilent_frames"] > 22_050, stats
    assert low > 150 and high < 2 * low, stats
    assert max(stats["peak_left"], stats["peak_right"]) < 32_767, stats


class Mix(NamedTuple):
    ensemble: bool
    kicks: set
    pitches: set
    cutoffs: set
    lanes: set


def listen(machine, seconds):
    """Sample each lane every 40 ms, including the two live bass envelopes."""
    ensemble = False
    kicks, pitches, sweeps, lanes = set(), set(), set(), set()
    for _ in range(round(seconds / 0.04)):
        machine.step(640_000)
        state = machine.tool("sound_inspect")
        active = [n for n, channel in enumerate(state["channels"]) if channel["control"] & 1]
        lanes.update(active)
        if 0 in active:
            kicks.add(state["channels"][0]["volume"])
        acid, sub = state["voices"][6:8]
        # Register writes to the two hardware voices are separate bus transactions.
        # Compare note intervals only after both gates have opened on the new pluck.
        both_gated = acid["control"] & sub["control"] & 1
        if both_gated and acid["env"] > 4 and sub["env"] > 4 and active:
            assert acid["route"] == 1 and acid["control"] & 0xF0 in (0x20, 0x40), acid
            assert sub["route"] == 0 and sub["control"] & 0xF0 == 0x10, sub
            assert abs(acid["freq"] - 2 * sub["freq"]) <= 2, (acid, sub)
            ensemble = True
            pitches.add(sub["freq"])
            sweeps.add(state["globals"]["filter_cutoff"])
    return Mix(ensemble, kicks, pitches, sweeps, lanes)


def hybrid(machine):
    # Some openings give the first two bars to the drums and restrict the bass.
    advance(machine, 5 * HZ)
    mix = listen(machine, 3.0)
    assert mix.ensemble and len(mix.pitches) >= 2 and len(mix.cutoffs) >= 2, mix
    assert len(mix.lanes) >= 3, mix
    stereo(machine)


def title_sections(machine):
    # Eight four-bar MOD orders, speed 6, 132 BPM. Measure relative to the same
    # opening in this live session so loader time does not affect the loop check.
    period = round(HZ * 8 * 4 * 4 * 60 / 132)
    window = 24 * 640_000
    ignition = listen(machine, 0.96)
    assert ignition.kicks and ignition.ensemble, ignition
    advance(machine, 24 * HZ - window)
    breakdown = listen(machine, 0.96)
    assert not breakdown.ensemble and not breakdown.kicks and breakdown.lanes, breakdown
    advance(machine, 15 * HZ - window)
    drop = listen(machine, 0.96)
    assert drop.ensemble and drop.kicks and max(drop.kicks) > max(ignition.kicks), (drop, ignition)
    advance(machine, period - 39 * HZ - window)
    reprise = listen(machine, 0.96)
    assert reprise.ensemble and reprise.kicks == ignition.kicks, (reprise, ignition)
    stereo(machine)


def simultaneous_lists(machine):
    # SAMPLE_BATCH increments progress on each completed tracker group. The SID
    # list uses ordinary MOVEs, for which the architectural progress is the PC.
    sample, synth = 0x00FF0001, 0x0000C001
    observed = {sample: {}, synth: {}}
    for _ in range(60):
        machine.step(720_000)
        channels = machine.tool("sequencer_state")["channels"]
        active = {c["authority"]: c for c in channels if 1 <= c["state"] <= 8}
        assert all(not c["error"] for c in channels), channels
        if sample not in active or synth not in active:
            continue
        for authority in (sample, synth):
            c = active[authority]
            progress = c["progress"] if authority == sample else c["pc"]
            observed[authority].setdefault((c["channel"], c["generation"]), set()).add(progress)
        if all(any(len(marks) >= 2 and max(marks) > 0 for marks in jobs.values())
               for jobs in observed.values()):
            return
    raise AssertionError(f"Concurrent sample and SID lists failed to advance: {observed}")


def busy_score(machine, key, label):
    machine.key(key)
    expect(machine, NOTICE, label, clocks=400_000)
    # Observe two continuous seconds during the operation. A drained short
    # tracker window or a frozen oscillating note both fail these checks.
    notes, samples = set(), set()
    for _ in range(8):
        stats = machine.tool("sound_measure", clocks=HZ // 4)
        assert stats["nonsilent_frames"] > 0 and min(stats["peak_left"], stats["peak_right"]) > 32, stats
        state = machine.tool("sound_inspect")
        notes.add((state["voices"][7]["freq"], state["voices"][7]["control"]))
        samples.add(tuple((c["start"], c["rate"]) for c in state["channels"]))
        assert label in glyphs(machine, NOTICE)
    assert len(samples) > 1 and len(notes) > 1, (samples, notes)


def drive(machine):
    machine.key("n")
    # The shortest servo chirp is 38 ms, so sample every 5 ms across the decision.
    for _ in range(100):
        machine.step(80_000)
        state = machine.tool("sound_inspect")
        if any(v["control"] & 1 and v["env"] for v in state["voices"][:6]):
            break
    else:
        raise AssertionError("No servo sounded on a free synth voice")
    for n in range(2, 10):
        tick(machine, n)
    expect(machine, FLOOR, "FLOOR  2")
    expect(machine, TRACK, "Glass Relay")
    hybrid(machine)

    # Install a switchback pilot through the editor and let it drive to the third score.
    edit(machine)
    moves = {"f": ":forward", "b": ":back", "l": ":left", "w": ":wait"}
    plan = " ".join(moves[step] for step in SWITCHBACK)
    replace(machine, f"(defparameter *path* '({plan}))\n"
                     "(defun bot () (let ((action (car *path*)))\n"
                     "  (setq *path* (cdr *path*)) (or action :wait)))")
    press_key(machine, RUN)
    expect(machine, FLOOR, "FLOOR  3", steps=160, clocks=10_000_000)
    expect(machine, TRACK, "Arc Furnace")
    before = glyphs(machine, TICKS)
    hybrid(machine)
    assert glyphs(machine, TICKS) != before
    machine.key(" ")
    expect(machine, MODE, "PAUSED")


def check(machine):
    launch(machine)
    title_sections(machine)
    simultaneous_lists(machine)
    pick_mode(machine, "NEW GAME")
    enter_slot(machine, 1)
    expect(machine, TRACK, "Clockwork Courier")
    hybrid(machine)
    machine.key("m")
    expect(machine, TRACK, "Muted")
    assert machine.tool("sound_measure", clocks=2_000_000)["nonsilent_frames"] == 0
    machine.key("m")
    expect(machine, TRACK, "Clockwork Courier")
    stereo(machine)
    new_run(machine, 81)
    drive(machine)
    names = {task["name"] for task in machine.tool("task_list")["tasks"]}
    assert "ROBOMAZE" in names and "RMSCORE" not in names, names
    busy_score(machine, "s", "Saving pilot")
    expect(machine, NOTICE, "Game saved", steps=250, clocks=10_000_000)
    busy_score(machine, "t", "Training pilots")
    expect(machine, EDITOR, "LISP SOURCE EDITOR", steps=250, clocks=10_000_000)
    machine.key("\x1b")
    machine.key("q")
    machine.await_prompt("/>")
    assert machine.tool("sound_measure", clocks=2_000_000)["nonsilent_frames"] == 0
    assert all(task["name"] != "RMSCORE" for task in machine.tool("task_list")["tasks"])
    state = machine.tool("sound_inspect")
    assert all(c["control"] & 1 == 0 for c in state["channels"])
    assert all(v["control"] & 1 == 0 for v in state["voices"])


if __name__ == "__main__":
    mcp, kernel, system = sys.argv[1:]
    with tempfile.TemporaryDirectory() as scratch:
        disk = Path(scratch) / "audio.img"
        shutil.copyfile(system, disk)
        with Machine(mcp, kernel, disk) as guest:
            check(guest)
    print("Robo Maze audio passed: title loop, drop, three floors, tracker, SID bass, FX and mute")

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
