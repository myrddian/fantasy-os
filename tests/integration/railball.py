# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Play the bundled Railball game through emulated video, input and sound."""

from pathlib import Path
import shutil
import sys
import tempfile

from lisp_demos import Machine


FRAME = 266_667
ENTER, ESCAPE, SPACE, RIGHT, UP, MUTE, PASS = 40, 41, 44, 79, 82, 16, 27
LEFT, DOWN = 80, 81
HELMET = "83ffe0"
MARKER = "67ffe1"
PUCK = "fff6bf"
SKATE_BLADES = "c6fff4"
MIDFIELD_LINE = "45697a"
TOP_RAIL = "a2c2ca"
SKID_SPRAY = "b5d8ef"


def key(machine, scancode, down):
    machine.tool("input_push", word=0x01000000 | (int(down) << 16) | scancode)


def tap(machine, scancode):
    key(machine, scancode, True)
    key(machine, scancode, False)


def color_x(machine, color, left, right, y, height):
    for x in range(left, right, 64):
        width = min(64, right - x)
        rows = machine.tool("frame_read", x=x, y=y, w=width, h=height)["rows"]
        hits = [x + i for row in rows for i in range(width) if row[i * 6:i * 6 + 6] == color]
        if hits:
            return min(hits)
    return None


def video(machine):
    return machine.tool("video_inspect")


def sound(machine):
    return machine.tool("sound_inspect")


def wait_frames(machine, predicate, description, limit=30):
    for _ in range(limit):
        machine.step(FRAME)
        if predicate():
            return
    raise AssertionError(f"{description}: {video(machine)}\n{machine.console()}")


def launch(machine):
    machine.await_prompt("/>")
    before = video(machine)["published"]
    machine.line("run railball")
    heard_whistle = False
    for _ in range(100):
        audio = machine.tool("sound_measure", clocks=FRAME)
        heard_whistle |= audio["nonsilent_frames"] > 0 and any(
            voice["env"] > 0 for voice in sound(machine)["voices"]
        )
        if video(machine)["published"] >= before + 3:
            assert heard_whistle, "no audible synth whistle at kickoff"
            assert video(machine)["raster_640"]["active"], "missing buffered scoreboard"
            assert video(machine)["sprite_result"] == 7, "expected six skaters and the puck"
            assert video(machine)["render_edges"] == 9380  # BG0 plus six 24 x 32 boxes and the puck
            return
    raise AssertionError(f"Railball did not reveal its scene: {machine.console()}")


def start_play(machine):
    tap(machine, ENTER)
    starts = []
    positions = []
    for frames in (13, 60, 60):
        machine.step(frames * FRAME)
        music, _, _, pa = sound(machine)["channels"][:4]
        assert music["control"] & 1 and music["loop_length"] == music["length"] > 0
        assert 0 < music["volume"] < pa["volume"] and pa["control"] & 1
        assert player_x(machine) is None, "faceoff released before the third call"
        starts.append(pa["start"])
        positions.append(music["position"])
    assert starts[0] > starts[1] > starts[2], "expected separate three, two, one samples"
    assert positions[0] < positions[1] < positions[2], "music stopped during the count-in"
    machine.step(44 * FRAME)
    return starts[0]


def check_attract(machine):
    initial = color_x(machine, HELMET, 208, 350, 234, 30)
    assert initial is not None, "could not find Volt's skater in the composed scene"
    before = video(machine)
    machine.step(7 * FRAME)
    after = video(machine)
    moved = color_x(machine, HELMET, 208, 350, 234, 30)
    assert moved is not None and moved > initial + 20, (initial, moved)
    assert after["published"] - before["published"] >= 6, (before, after)


def player_x(machine):
    return color_x(machine, MARKER, 110, 450, 180, 64)


def player_origin(machine):
    x = player_x(machine)
    assert x is not None, "player marker missing"
    marker = machine.tool("frame_read", x=x, y=180, w=16, h=64)["rows"]
    y = 180 + next(row for row, pixels in enumerate(marker) if MARKER in pixels)
    return x, y


def player_pose(machine):
    x, y = player_origin(machine)
    rows = machine.tool("frame_read", x=x - 18, y=y + 12, w=48, h=64)["rows"]
    volt = {"07111b", "19535e", "26a797", "83ffe0", "f2fbdd", "27434d", "c6fff4",
            "478088", "2974a1", "ffc970", "12343f", "58dbba", "db994e"}
    return tuple((col // 6, row, pixels[col:col + 6]) for row, pixels in enumerate(rows)
                 for col in range(0, len(pixels), 6) if pixels[col:col + 6] in volt)


def blades(machine):
    x, y = player_origin(machine)
    rows = machine.tool("frame_read", x=x - 22, y=y + 60, w=54, h=18)["rows"]
    positions = tuple((col, y) for y, row in enumerate(rows) for col in range(40)
                      if row[6 * col:6 * col + 6] == SKATE_BLADES)
    assert positions, "no skate blades under the player"
    return positions


def skate_spray(machine):
    x, y = player_origin(machine)
    return color_x(machine, SKID_SPRAY, x - 18, x + 30, y + 60, 16) is not None


def rink_position(machine):
    midfield = color_x(machine, MIDFIELD_LINE, 100, 470, 76, 1)
    assert midfield is not None, "missing midfield landmark"
    for top in (100, 164, 228):
        rows = machine.tool("frame_read", x=midfield, y=top, w=1, h=64)["rows"]
        if "5b7d8c" in rows:
            x, y = player_origin(machine)
            return x - midfield, y - top - rows.index("5b7d8c")
    raise AssertionError("missing center-circle landmark")


def take_puck(machine):
    three = start_play(machine)
    wait_frames(machine, lambda: color_x(machine, MARKER, 220, 275, 204, 28) is not None,
                "player marker did not compose")
    pa = sound(machine)["channels"][3]
    assert pa["control"] & 1 and pa["start"] > three, "missing spoken go on the whistle"
    start = color_x(machine, MARKER, 220, 275, 204, 28)
    assert start is not None, "player marker did not compose"
    armor = machine.tool("frame_read", x=start - 22, y=218, w=54, h=46)["rows"]
    for color in ("2974a1", "58dbba", "db994e"):
        assert any(color in row for row in armor), f"missing skater detail color {color}"
    # Win the faceoff at dash speed so there is room for a clean shot or pass.
    tap(machine, SPACE)
    machine.step(18 * FRAME)
    stop = player_x(machine)
    assert stop is not None and stop > start + 48, (start, stop)
    puck = color_x(machine, PUCK, stop + 10, stop + 40, 230, 32)
    assert puck is not None and 17 <= puck - stop <= 25, (stop, puck)


def check_goal(machine):
    def scored():
        return machine.tool("frame_read", x=269, y=11, w=1, h=1)["rows"] == ["1c2a3a"]

    assert not scored(), "expected a fresh scoreboard at kickoff"
    midfield = color_x(machine, MIDFIELD_LINE, 100, 400, 76, 1)
    stop = player_x(machine)
    assert midfield is not None and stop is not None
    idle = player_pose(machine)
    tap(machine, SPACE)
    machine.step(2 * FRAME)
    wind_up = player_pose(machine)
    assert wind_up != idle and video(machine)["sprite_result"] == 8, "missing shot wind-up"
    audio = machine.tool("sound_measure", clocks=4 * FRAME)
    assert audio["nonsilent_frames"] > 0
    assert any(channel["length"] == 768 and channel["rate"] == 65536
               for channel in sound(machine)["channels"]), "shot did not play a sample"
    wait_frames(machine, lambda: video(machine)["sprite_result"] == 11, "missing shot trail")
    release = player_pose(machine)
    assert release != wind_up, "shot never moved into follow-through"
    machine.step(12 * FRAME)
    assert color_x(machine, PUCK, 410, 625, 228, 40) is not None, "puck did not fly toward goal"
    shifted = color_x(machine, MIDFIELD_LINE, 100, 400, 76, 1)
    stationary = player_x(machine)
    assert shifted is not None and shifted < midfield - 100, "tile map did not scroll toward the shot"
    assert stationary is not None and abs((stop - midfield) - (stationary - shifted)) <= 2, (
        "idle skater drifted relative to the scroll"
    )

    wait_frames(machine, scored, "Volt's score did not change from zero to one")
    wait_frames(machine, lambda: color_x(machine, "8d542d", 604, 640, 217, 55) is not None,
                "Cinder goal never came into view")
    cheer, pa = sound(machine)["channels"][2:4]
    assert pa["control"] & 1 and pa["volume"] == 235, "missing spoken goal above the crowd"
    assert cheer["control"] & 1 and cheer["volume"] == 215, "missing goal cheer"
    return wind_up, release


def check_mute_and_exit(machine):
    gain = sound(machine)["globals"]["master_volume"]
    tap(machine, MUTE)
    wait_frames(machine, lambda: sound(machine)["globals"]["master_volume"] == 0, "mute failed")
    assert machine.tool("sound_measure", clocks=3 * FRAME)["nonsilent_frames"] == 0
    tap(machine, MUTE)
    wait_frames(machine, lambda: sound(machine)["globals"]["master_volume"] == gain, "unmute failed")
    tap(machine, MUTE)
    wait_frames(machine, lambda: sound(machine)["globals"]["master_volume"] == 0, "second mute failed")
    tap(machine, ESCAPE)
    machine.await_prompt("/>")
    assert machine.console()[-2] == "exit 0"
    assert sound(machine)["globals"]["master_volume"] == gain, "exit left the sound device muted"


def check_pass(machine, shot_poses):
    launch(machine)
    take_puck(machine)
    idle = player_pose(machine)
    tap(machine, PASS)
    machine.step(2 * FRAME)
    prepare = player_pose(machine)
    assert prepare != idle and prepare not in shot_poses, "pass needs a different wind-up from a shot"
    assert video(machine)["sprite_result"] == 8, "puck released before the passing pose"
    wait_frames(machine, lambda: video(machine)["sprite_result"] == 11, "missing pass trail")
    machine.step(FRAME)
    release = player_pose(machine)
    assert release != prepare and release not in shot_poses, "pass needs its own release pose"
    wait_frames(machine, lambda: color_x(machine, PUCK, 235, 295, 193, 43) is not None,
                "pass did not travel toward the upper teammate")
    key(machine, UP, True)
    wait_frames(machine, lambda: color_x(machine, TOP_RAIL, 300, 360, 86, 1) is not None,
                "camera never reached the top rail", limit=130)
    key(machine, UP, False)
    tap(machine, ESCAPE)
    machine.await_prompt("/>")
    assert machine.console()[-2] == "exit 0"


def check_dash(machine, shot_poses):
    launch(machine)
    start_play(machine)
    wait_frames(machine, lambda: player_x(machine) is not None, "player marker did not compose")
    idle = player_pose(machine)
    start = player_x(machine)
    tap(machine, SPACE)
    machine.step(2 * FRAME)
    effort = sound(machine)["channels"][1]
    assert effort["control"] & 1 and effort["volume"] == 134, "dash did not play an exertion grunt"
    crouch = player_pose(machine)
    assert crouch != idle and crouch not in shot_poses, "dash does not show a crouch"
    machine.step(3 * FRAME)
    lunge = player_pose(machine)
    assert lunge != crouch and player_x(machine) > start + 35, "dash did not extend into a lunge"
    machine.step(19 * FRAME)
    # The puck can cover a few armor pixels after the dash picks it up.
    idle_helmet = tuple(pixel for pixel in idle if pixel[1] < 16)
    assert idle_helmet and idle_helmet == tuple(pixel for pixel in player_pose(machine) if pixel[1] < 16), (
        "dash did not settle into idle"
    )
    tap(machine, ESCAPE)
    machine.await_prompt("/>")


def check_body_check(machine):
    launch(machine)
    start_play(machine)
    wait_frames(machine, lambda: player_x(machine) is not None, "player marker did not compose")
    idle = blades(machine)
    key(machine, RIGHT, True)
    strides = set()
    for _ in range(3):
        machine.step(3 * FRAME)
        strides.add(blades(machine))
    assert len(strides) == 3 and idle not in strides, "skate blades did not cycle through strides"

    # Cinder dashes into the carrier. Both the loose puck and the player move
    # left even while the player is still holding Right.
    wait_frames(machine, lambda: video(machine)["sprite_result"] == 11, "no loose-puck trail")
    hit_x, _ = rink_position(machine)
    marker = player_x(machine)
    puck = color_x(machine, PUCK, marker - 40, marker + 30, 230, 32)
    assert puck is not None
    machine.step(6 * FRAME)
    following = player_x(machine)
    loose = color_x(machine, PUCK, following - 100, following + 20, 230, 32)
    assert loose is not None and loose - following < puck - marker - 10, "puck did not slide free"
    assert rink_position(machine)[0] < hit_x - 5, "incoming check did not push the carrier back"
    channels = sound(machine)["channels"]
    assert any(ch["rate"] == 0x4800 for ch in channels), "missing check sound"
    assert channels[1]["control"] & 1 and channels[1]["volume"] == 195, "missing impact grunt"
    assert channels[2]["control"] & 1 and channels[2]["volume"] == 108, "missing crowd reaction"
    machine.step(12 * FRAME)
    down = rink_position(machine)[0]
    assert down < hit_x - 48, "fallen player did not slide across the ice"

    # The blue visor drops near the blades, then rises as the skater props
    # up on a glove, kneels, plants a skate, and finally stands.
    def visor_height():
        return min(row for _, row, color in player_pose(machine) if color == "2974a1")

    prone = visor_height()
    assert prone >= 38, "skater never lay flat"
    machine.step(16 * FRAME)
    propped = visor_height()
    planted = rink_position(machine)[0]
    machine.step(7 * FRAME)
    kneeling = visor_height()
    machine.step(7 * FRAME)
    rising = visor_height()
    assert prone > propped > kneeling > rising, (prone, propped, kneeling, rising)
    assert abs(rink_position(machine)[0] - planted) <= 2, "skater steered before getting up"
    machine.step(18 * FRAME)
    assert rink_position(machine)[0] > planted + 12, "skater did not regain control"
    key(machine, RIGHT, False)
    tap(machine, ESCAPE)
    machine.await_prompt("/>")


def bottom_board_y(machine):
    rail_rows = machine.tool("frame_read", x=144, y=376, w=1, h=64)["rows"]
    return 376 + rail_rows.index(TOP_RAIL)


def bottom_board_gap(machine):
    # Measure against the boards so camera motion cancels out.
    rail = bottom_board_y(machine)
    helmet = "ffc168"
    lowest = -1
    for x in range(260, 452, 64):
        rows = machine.tool("frame_read", x=x, y=rail - 44, w=64, h=64)["rows"]
        for y, row in enumerate(rows):
            if helmet in row:
                lowest = max(lowest, y)
    assert lowest >= 0, "missing Cinder skater beside the bottom boards"
    return 44 - lowest


def board_effect(machine):
    rail = bottom_board_y(machine)
    offsets = set()
    chips = []
    for x in range(256, 448, 64):
        rows = machine.tool("frame_read", x=x, y=rail - 50, w=64, h=60)["rows"]
        for y, row in enumerate(rows):
            if TOP_RAIL in row:
                offsets.add(y - 50)
            if "f4fdff" in row:
                chips.append(y)
    return offsets, min(chips, default=60)


def check_boards(machine):
    launch(machine)
    start_play(machine)
    wait_frames(machine, lambda: player_x(machine) is not None, "missing player at faceoff")
    machine.step(26 * FRAME)
    key(machine, RIGHT, True)
    key(machine, DOWN, True)
    tap(machine, SPACE)
    machine.step(18 * FRAME)
    approaching = bottom_board_gap(machine)
    assert board_effect(machine) == ({0, 1}, 60), "unexpected effect before contact"
    wait_frames(machine, lambda: any(ch["rate"] == 0x3400 for ch in sound(machine)["channels"]),
                "skater never struck the boards", limit=12)
    machine.step(FRAME)
    impact = bottom_board_gap(machine)
    outward, first_chip = board_effect(machine)
    assert max(outward) >= 3 and first_chip < 60, "missing local board flex or ice spray"
    key(machine, RIGHT, False)
    key(machine, DOWN, False)
    machine.step(4 * FRAME)
    inward, next_chip = board_effect(machine)
    assert min(inward) <= -2 and next_chip < first_chip, "board did not spring back or chips did not rise"
    machine.step(3 * FRAME)
    departing = bottom_board_gap(machine)
    assert approaching > impact + 16 and impact <= 6 and departing > impact + 16, (
        "fallen skater did not rebound into the rink", approaching, impact, departing
    )
    machine.step(18 * FRAME)
    assert board_effect(machine) == ({0, 1}, 60), "impact sprites did not clear"
    tap(machine, ESCAPE)
    machine.await_prompt("/>")


def check_light_board_hit(machine):
    launch(machine)
    start_play(machine)
    wait_frames(machine, lambda: player_x(machine) is not None, "missing player at faceoff")
    key(machine, RIGHT, True)
    tap(machine, SPACE)
    machine.step(47 * FRAME)
    key(machine, RIGHT, False)
    key(machine, LEFT, True)
    key(machine, DOWN, True)
    wait_frames(machine, lambda: any(ch["rate"] == 0x3400 for ch in sound(machine)["channels"]),
                "missing lighter board impact", limit=55)
    offsets = set()
    for _ in range(7):
        machine.step(FRAME)
        edge, chip = board_effect(machine)
        offsets.update(edge)
        assert chip == 60, "light board contact produced ice spray"
    assert max(offsets) > 1 and min(offsets) < 0, "light contact did not shake the board"
    key(machine, LEFT, False)
    key(machine, DOWN, False)
    tap(machine, ESCAPE)
    machine.await_prompt("/>")


def check_carve(machine):
    launch(machine)
    start_play(machine)
    wait_frames(machine, lambda: player_x(machine) is not None, "player marker did not compose")
    key(machine, LEFT, True)
    machine.step(7 * FRAME)
    x0, y0 = player_origin(machine)
    straight = player_pose(machine)
    key(machine, LEFT, False)
    key(machine, DOWN, True)
    machine.step(2 * FRAME)
    x1, y1 = player_origin(machine)
    assert x0 > x1 + 2 and y1 > y0, "turn dropped the incoming velocity"
    assert player_pose(machine) != straight and not skate_spray(machine), "missing banking pose"
    machine.step(3 * FRAME)
    x2, y2 = player_origin(machine)
    assert y2 - y1 > x1 - x2 >= 0, "skater did not carve into the new heading"

    key(machine, DOWN, False)
    machine.step(2 * FRAME)
    assert player_origin(machine)[1] > y2 and skate_spray(machine), "vertical stop did not skid"
    machine.step(8 * FRAME)
    stopped = rink_position(machine)
    machine.step(3 * FRAME)
    assert rink_position(machine) == stopped and not skate_spray(machine), "skater never settled"
    tap(machine, ESCAPE)
    machine.await_prompt("/>")


def main():
    mcp, kernel, disk = sys.argv[1:]
    with tempfile.TemporaryDirectory(prefix="cons32-railball-") as temp:
        image = shutil.copyfile(disk, Path(temp) / "work.img")
        with Machine(mcp, kernel, image) as machine:
            launch(machine)
            check_attract(machine)
            take_puck(machine)
            shot_poses = check_goal(machine)
            check_mute_and_exit(machine)
            check_pass(machine, shot_poses)
            check_dash(machine, shot_poses)
            check_carve(machine)
            check_body_check(machine)
            check_boards(machine)
            check_light_board_hit(machine)
    print("Railball: local board shake, ice spray, rebounds, knockdowns, sliding, get-ups, body checks, loose pucks, momentum, turns, skids, action animations, scrolling, scoring and audio passed")


if __name__ == "__main__":
    main()

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
