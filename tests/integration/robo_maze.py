# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Play, edit, debug and resume Robo Maze through its own graphical controls."""

from pathlib import Path
import shutil
import sys
import tempfile

from lisp_demos import Machine
from robo_maze_preview import button_style, check_motion, preview_pose


MODE = (90, 7, 30, 1)
NOTICE = (5, 47, 118, 1)
EDITOR = (7, 9, 65, 1)
EDITOR_DIAGNOSTIC = (7, 37, 75, 1)
TICKS = (90, 37, 32, 1)
POSITION = (90, 12, 30, 1)
SEED = (45, 3, 38, 1)
FLOOR = (90, 3, 30, 1)
TRACK = (89, 41, 33, 1)
APPLY = 59  # SDL scancode F2
MANUAL = 61  # SDL scancode F4
MANUAL_PAGE = (42, 12, 70, 1)
RUN = 62  # SDL scancode F5
DOWN = 81
SLOTS = (28, 27, 72, 7)
MENU_NOTICE = (28, 37, 72, 1)
PICKER = (28, 23, 72, 1)

PROGRAM = """(defvar *drives* 0)
(defun steer ()
  (if (eq (scan 1 0) :wall) :right :forward))
(defun repeatable ()
  (equal (trial 217 3 2 'steer)
         (trial 217 3 2 'steer)))
(defun bot ()
  (setq *drives* (1+ *drives*))
  (cond ((= *drives* 1) (if (repeatable) (steer) :wait))
        ((= *drives* 4) :right)
        (t (steer))))"""


def glyphs(machine, box):
    x, y, w, h = box
    return "\n".join(machine.tool("glyph_read", x=x, y=y, w=w, h=h)["lines"])


def expect(machine, box, text, *, steps=100, clocks=2_000_000):
    for _ in range(steps):
        machine.step(clocks)
        actual = glyphs(machine, box)
        if text.lower() in actual.lower():
            return
    console = "\n".join(machine.tool("console_read")["lines"]).strip()
    raise AssertionError(f"Expected {text!r} in {box}, saw {actual!r}\n{console}")


def press_key(machine, scancode):
    machine.tool("input_push", word=0x01010000 | scancode)
    machine.tool("input_push", word=0x01000000 | scancode)


def expect_menu(machine):
    expect(machine, SLOTS, "NEW GAME", steps=150, clocks=10_000_000)
    choices = glyphs(machine, SLOTS)
    assert "RESUME" in choices and "QUIT" in choices, choices


def launch(machine):
    machine.await_prompt("/>")
    previous = machine.tool("video_inspect")["raster_1024"]["flips"]
    machine.line("run robomaze")
    # Glyph RAM can still contain the previous menu while the shell loads the game.
    machine.await_state("new title raster", lambda _: title_presented(machine, previous))
    expect_menu(machine)


def title_presented(machine, previous):
    video = machine.tool("video_inspect")
    page = video["raster_1024"]
    return video["width"] == 1024 and page["active"] and page["flips"] != previous


def pick_mode(machine, mode):
    machine.key(mode[0].lower())
    expect(machine, PICKER, mode)
    expect(machine, SLOTS, "SLOT 3")


def enter_slot(machine, number):
    machine.key(str(number))
    expect(machine, MODE, "PAUSED", steps=150, clocks=10_000_000)


def empty_menu(machine):
    launch(machine)
    machine.await_audio()
    # Move down from NEW GAME to RESUME with the same keys as a desktop player.
    press_key(machine, DOWN)
    machine.key("\n")
    expect(machine, PICKER, "RESUME")
    expect(machine, SLOTS, "SLOT 3")
    assert "EMPTY" in glyphs(machine, SLOTS)
    machine.key("3")
    expect(machine, MENU_NOTICE, "empty")
    machine.key("\x1b")
    expect_menu(machine)
    machine.key("q")
    machine.await_prompt("/>")


def edit(machine):
    machine.key("e")
    expect(machine, EDITOR, "LISP SOURCE EDITOR")


def replace(machine, source):
    machine.key("\x01")
    for i in range(0, len(source), 12):
        machine.key(source[i:i + 12])
        machine.step(5_000_000)


def tick(machine, number):
    machine.key("n")
    expect(machine, TICKS, f"TICKS {number} ")


def new_run(machine, seed):
    machine.key("g")
    expect(machine, NOTICE, "New run seed")
    machine.key(f"{seed}\n")
    expect(machine, SEED, f"SEED  {seed}")
    expect(machine, TICKS, "TICKS 0 ")


def raster_indices(machine, x, y, w, h):
    rows = machine.tool("frame_read", x=x, y=y, w=w, h=h, layer="raster")["rows"]
    return list(bytes.fromhex("".join(rows)))


def click_cell(machine, col, row):
    x, y = col * 8 + 4, row * 16 + 8
    for word in (0x02000000 | y << 10 | x, 0x03010001, 0x03000001):
        machine.tool("input_push", word=word)


def heading_compass(machine):
    result = (90, 38, 31, 1)
    expect(machine, result, "=> 0")
    north = preview_pose(machine)
    east = frozenset((-y, x) for x, y in north)
    assert len(north) > 100 and north != east
    active, inactive = button_style(machine, 102, 20), button_style(machine, 111, 24)
    assert active != inactive
    click_cell(machine, 118, 32)
    machine.step(3_000_000)
    assert preview_pose(machine) not in (north, east)
    assert "=> 0" in glyphs(machine, result)
    assert button_style(machine, 102, 20) == active
    expect(machine, result, "=> 1")
    machine.step(500_000)
    assert preview_pose(machine) == east
    assert button_style(machine, 111, 24) == active and button_style(machine, 102, 20) == inactive
    machine.step(20_000_000)
    assert preview_pose(machine) == east and "Facing east" in glyphs(machine, (90, 32, 31, 1))

    # Two quick clicks both count. The reading passes through south before reaching west.
    click_cell(machine, 118, 32)
    click_cell(machine, 118, 32)
    expect(machine, result, "=> 2")
    expect(machine, result, "=> 3")
    press_key(machine, 79)
    expect(machine, result, "=> 0")
    press_key(machine, 80)
    expect(machine, result, "=> 3")
    machine.step(500_000)
    assert preview_pose(machine) == {(y, -x) for x, y in north}


def field_guide(machine):
    edit(machine)
    guide = (90, 10, 31, 28)
    expect(machine, guide, "(scan distance direction)")
    sidebar = glyphs(machine, guide)
    assert "BOT FIELD GUIDE" in sidebar and "TELEMETRY" not in sidebar and "TICKS" not in sidebar
    expect(machine, (90, 37, 31, 1), "(scan 1 :ahead)")
    machine.step(1_000_000)
    # Read composed pixels. A font can map four different glyph IDs to one missing-glyph box.
    icons = [machine.tool("frame_read", x=x * 8, y=y * 16, w=8, h=16)["rows"]
             for x, y in ((106, 31), (106, 35), (117, 33), (102, 33))]
    assert len({tuple(rows) for rows in icons}) == 4 and all(len(set(rows)) > 1 for rows in icons)
    ready = button_style(machine, 106, 10)  # F1
    selected = button_style(machine, 90, 12)
    disabled = button_style(machine, 69, 41)  # empty clipboard
    assert len({ready, selected, disabled}) == 3
    assert all(button_style(machine, x, 41) == ready for x in (7, 26, 43, 56))
    click_cell(machine, 94, 33)
    expect(machine, (90, 37, 31, 1), "(scan 0 :centre)")
    expect(machine, (90, 38, 31, 1), "=> :deck")
    click_cell(machine, 115, 33)  # right arrow beside the grid
    expect(machine, (90, 37, 31, 1), "(scan 1 :right)")
    click_cell(machine, 90, 33)
    expect(machine, (90, 37, 31, 1), "(scan 2 :left)")
    click_cell(machine, 92, 31)
    expect(machine, (90, 37, 31, 1), "(scan 2 :ahead 1 :left)")
    click_cell(machine, 108, 35)
    expect(machine, (90, 37, 31, 1), "(scan 1 :ahead 1 :left)")
    click_cell(machine, 104, 33)
    expect(machine, (90, 37, 31, 1), "(scan 1 :ahead 2 :left)")
    click_cell(machine, 108, 31)
    press_key(machine, 82)  # already on the top row
    press_key(machine, 80)  # already in the left column
    expect(machine, (90, 37, 31, 1), "(scan 2 :ahead 2 :left)")
    press_key(machine, 79)
    expect(machine, (90, 37, 31, 1), "(scan 2 :ahead 1 :left)")
    click_cell(machine, 108, 10)  # F1 button selects Heading
    expect(machine, guide, "North 0", clocks=400_000)
    assert button_style(machine, 106, 10) == selected  # same highlight as a selected tab
    machine.step(4_000_000)
    assert button_style(machine, 106, 10) == ready
    assert button_style(machine, 105, 12) == selected
    assert button_style(machine, 90, 12) == ready
    heading_compass(machine)
    press_key(machine, 58)  # F1
    expect(machine, (90, 37, 31, 1), "(target)")
    expect(machine, (90, 38, 31, 1), "=> :relay")
    click_cell(machine, 118, 32)
    expect(machine, (90, 38, 31, 1), "=> :lift")
    assert "After the relay" in glyphs(machine, (90, 32, 31, 1))
    click_cell(machine, 109, 13)
    expect(machine, (90, 37, 31, 1), "(defun bot () :forward)")
    machine.step(400_000)  # publish the glyphs at vertical blank
    start = preview_pose(machine)
    check_motion(machine, "forward", start)
    for action, result in (("back", "south"), ("left", "west"), ("right", "east"), ("wait", "north")):
        if action == "right":
            press_key(machine, 79)
        else:
            click_cell(machine, 118, 32)
        expect(machine, (90, 37, 31, 1), f"(defun bot () :{action})")
        check_motion(machine, action, start)
        expect(machine, (90, 38, 31, 1), result)
    assert button_style(machine, 117, 32) == disabled
    click_cell(machine, 92, 13)
    expect(machine, (90, 38, 31, 1), "=> :lift")
    press_key(machine, 80)
    expect(machine, (90, 38, 31, 1), "=> :relay")
    click_cell(machine, 92, 12)
    expect(machine, (90, 37, 31, 1), "(scan 2 :ahead 1 :left)")
    press_key(machine, 43)  # Tab returns the arrows to the source
    press_key(machine, 79)
    machine.key("x")
    expect(machine, (11, 11, 70, 1), "(xdefun bot ()")
    machine.key("\x08")
    expect(machine, (11, 11, 70, 1), "(defun bot ()")
    click_cell(machine, 109, 13)
    expect(machine, guide, "(defun bot () :wait)")
    click_cell(machine, 18, 11)
    machine.key("r")
    expect(machine, (11, 11, 70, 1), "(defun rbot ()")
    replace(machine, "\n".join(f"; line {n}" for n in range(1, 29)))
    expect(machine, (11, 38, 70, 1), "; line 28")
    click_cell(machine, 20, 38)
    machine.key("!")
    expect(machine, (11, 38, 70, 1), "; line 28!")
    assert "; line 1" in glyphs(machine, (11, 11, 70, 1))

    click_cell(machine, 46, 41)  # Esc Cancel
    expect(machine, NOTICE, "Edit cancelled")
    expect(machine, TICKS, "TICKS 0 ")
    sidebar = glyphs(machine, guide)
    assert "ROBOT TELEMETRY" in sidebar and "DRIVE LOG" in sidebar and "BOT FIELD GUIDE" not in sidebar
    expect(machine, (90, 27, 31, 1), "NO SENSOR READ")


def idle_motion(machine):
    def tile(x, y):
        frame = machine.tool("frame_read", x=40 + x * 32, y=144 + y * 32, w=32, h=32)
        return tuple(frame["rows"])

    rover, belt = set(), set()
    for _ in range(8):
        machine.step(2_500_000)
        rover.add(tile(2, 2))
        belt.add(tile(8, 2))
    assert len(rover) > 1 and len(belt) > 1
    assert "TICKS 0 " in glyphs(machine, TICKS)


def presentation(machine):
    state = machine.tool("video_inspect")
    assert (state["width"], state["height"]) == (1024, 768), state
    assert state["raster_1024"]["active"] and state["published"] and state["sprite_result"] == 2
    labels = glyphs(machine, (90, 10, 30, 10))
    assert "ROBOT TELEMETRY" in labels and "PROXIMITY SCAN" in labels, labels

    # The front raster under the composed scene is a single 640x480 keyed window.
    left, key = raster_indices(machine, 39, 150, 2, 1)
    right = raster_indices(machine, 679, 150, 2, 1)
    top = raster_indices(machine, 45, 143, 1, 2)
    bottom = raster_indices(machine, 45, 623, 1, 2)
    assert key != left and right == [key, left] and top == [left, key] and bottom == [key, left]
    expect(machine, TRACK, "Clockwork Courier")
    machine.await_audio()
    machine.key("m")
    expect(machine, TRACK, "Muted")
    assert machine.tool("sound_measure", clocks=1_600_000)["nonsilent_frames"] == 0
    machine.key("m")
    expect(machine, TRACK, "Clockwork Courier")
    machine.await_audio()

    machine.key("h")
    expect(machine, (15, 10, 52, 1), "PILOT MANUAL")
    expect(machine, MANUAL_PAGE, "Your first shift")
    press_key(machine, DOWN)
    expect(machine, MANUAL_PAGE, "Reading Lisp")
    expect(machine, (42, 14, 70, 12), "(scan 2 :left)")
    machine.key("\x1b")


def drive_course(machine):
    new_run(machine, 217)
    for n in range(1, 10):
        tick(machine, n)
        if n == 5:
            expect(machine, (90, 16, 30, 1), "02 / LIFT")
        elif n == 6:
            expect(machine, (90, 34, 32, 1), "BELT TRANSFER")
    expect(machine, FLOOR, "FLOOR  2")
    tick(machine, 10)
    machine.key("r")
    expect(machine, NOTICE, "Floor restarted")
    expect(machine, FLOOR, "FLOOR  2")
    expect(machine, SEED, "SEED  217")
    expect(machine, TICKS, "TICKS 0 ")
    expect(machine, (90, 16, 30, 1), "01 / RELAY")
    expect(machine, TRACK, "Glass Relay")
    machine.await_audio()
    expect(machine, POSITION, "POS      2, 2")
    machine.key(" ")
    expect(machine, MODE, "AUTONOMOUS")
    # On this settled floor the starter pilot has no timers. Catch a turn delay
    # without imposing a minimum move rate on rendering or the Lisp runtime.
    for _ in range(24):
        machine.step(317_000)
        tasks = machine.tool("task_list")["tasks"]
        game = next(task for task in tasks if task["name"] == "ROBOMAZE")
        assert game["state"] != "sleeping", "Autonomous play slept between turns"
    machine.key(" ")
    expect(machine, MODE, "PAUSED")


def scan_directions(machine):
    # Check the actual sampled square too, since neighboring tiles can look alike.
    pilot = """(defun check-reading (tile probe forward right)
  (unless (and (eq tile (scan forward right)) (= probe *rm-probe*))
    (error "Wrong scan square")))
(defun bot ()
  (check-reading (scan 0 :centre) *rm-probe* 0 0)
  (check-reading (scan 2 :left) *rm-probe* 0 -2)
  (check-reading (scan 1 :ahead) *rm-probe* 1 0)
  (check-reading (scan 2 :back) *rm-probe* -2 0)
  (check-reading (scan 1 :right) *rm-probe* 0 1)
  (check-reading (scan 2 :ahead 1 :left) *rm-probe* 2 -1)
  (check-reading (scan 2 :right 2 :back) *rm-probe* -2 2)
  :right)"""
    new_run(machine, 81)
    edit(machine)
    replace(machine, pilot)
    click_cell(machine, 10, 41)  # F2 Apply + pause
    expect(machine, NOTICE, "Pilot compiled / paused")
    for n, heading in enumerate(("SOUTH", "WEST", "NORTH", "EAST"), 1):
        tick(machine, n)
        expect(machine, (90, 14, 30, 1), heading)
    edit(machine)
    replace(machine, "(defun bot () (scan 3 :left) :wait)")
    click_cell(machine, 30, 41)  # F5 Apply + run
    expect(machine, NOTICE, "Choose a scan distance")
    expect(machine, TICKS, "TICKS 4 ")


def manual_examples(machine):
    new_run(machine, 217)
    for i, (name, snippet) in enumerate((
        ("Dispatch courier", ":forward)"),
        ("Careful scout", "(let ((tile (scan 1 :ahead)))"),
        ("Counting turns", "(defparameter *steps* 0)"),
    )):
        edit(machine)
        replace(machine, "; my unfinished robot")
        click_cell(machine, 109, 12)
        expect(machine, (90, 15, 31, 12), "North 0")
        machine.key("\x01")
        if i == 1:
            click_cell(machine, 57, 41)
        else:
            press_key(machine, MANUAL)
        expect(machine, (15, 10, 52, 1), "PILOT MANUAL")
        click_cell(machine, 18, 27 + i)
        expect(machine, MANUAL_PAGE, name)
        if i == 1:
            machine.key("c")
        else:
            click_cell(machine, 45, 35)
        expect(machine, (61, 35, 52, 1), "Copied.")
        assert button_style(machine, 42, 35) == button_style(machine, 15, 27 + i)
        click_cell(machine, 106, 10)
        expect(machine, (11, 11, 70, 1), "; my unfinished robot")
        expect(machine, (90, 15, 31, 12), "North 0")
        if i == 0:
            click_cell(machine, 70, 41)
        elif i == 1:
            machine.key("\x16")
        else:
            machine.tool("input_push", word=0x01010000 | 224)  # Ctrl down
            press_key(machine, 25)  # V
            machine.tool("input_push", word=0x01000000 | 224)
        expect(machine, (11, 11, 70, 8), snippet)
        press_key(machine, APPLY)
        expect(machine, NOTICE, "Pilot compiled / paused")
        tick(machine, i + 1)
        expect(machine, (90, 32, 32, 1), "FORWARD")
    tick(machine, 4)
    tick(machine, 5)
    expect(machine, (90, 32, 32, 1), "RIGHT")


def highlighted_errors(machine):
    edit(machine)
    for source, line, message in (
        ("(defun bot ()\n  (when t\n    (if)))", 3, "Write (if test"),
        ("(defun bot ()\n  (setq a 0\n        b))", 3, "SETQ needs"),
        ("(defun bot ()\n  (let ((x 0)\n        (x 1)) :wait))", 3, "Each name"),
        ("(defun steer (x\n  y\n  x) :right)\n(defun bot () :wait)", 3, "Each function input"),
        ("(defun bot ()\n  (when t\n    (if t\n        :right", 3, "Missing closing"),
        ('(defun bot ()\n  ; ignore " and (\n  "unfinished\n  :right)', 3, "Unfinished string"),
        ("(defun bot ()\n  :left)\n)", 3, "Unexpected )"),
    ):
        replace(machine, source)
        press_key(machine, APPLY)
        expect(machine, (7, 38, 77, 1), f"Line {line} {message}")
        marked = [r for r in glyphs(machine, (5, 11, 79, 26)).splitlines() if r.startswith("!")]
        assert len(marked) == 1 and int(marked[0][1:5]) == line, marked

    replace(machine, "(defun wheel () :right)")
    press_key(machine, APPLY)
    expect(machine, (7, 38, 77, 1), "Your pilot needs a BOT")
    assert "!" not in glyphs(machine, (5, 11, 1, 26))

    # The cursor starts at the end, more than a screen away from the extra action.
    prefix = ["(defun bot ()", '  "A :wait in a string"', "  (if t :wait :left)"]
    prefix += ["  ; :wait is a comment"] * 28
    prefix += ["  (if t", "      :right", "      :forward"]
    bad = "      :wait))"
    replace(machine, "\n".join(prefix + [bad] + ["; end of draft"] * 35))
    press_key(machine, RUN)
    number = len(prefix) + 1
    expect(machine, (7, 38, 77, 1), f"Line {number} Write (if")

    def marked_row():
        rows = glyphs(machine, (5, 11, 79, 26)).splitlines()
        target = f"!{number:4} {bad}"
        assert target in rows, rows
        return 11 + rows.index(target)

    y = marked_row()
    cells = machine.tool("glyph_read", x=11, y=y, w=70, h=1)["cells"][0]
    assert (cells[6] & 0xfff) == ord(":") and ((cells[6] >> 20) & 255) == 37  # mint cursor
    assert ((cells[-1] >> 20) & 255) == 34  # highlight fills the row
    press_key(machine, MANUAL)
    expect(machine, (15, 10, 52, 1), "PILOT MANUAL")
    press_key(machine, MANUAL)
    expect(machine, (7, 38, 77, 1), f"Line {number} Write (if")
    assert marked_row() == y
    for _ in ":wait":
        press_key(machine, 76)  # Delete at the error cursor
    expect(machine, NOTICE, "check your changes")
    assert "!" not in glyphs(machine, (5, 11, 1, 26))
    press_key(machine, APPLY)
    expect(machine, NOTICE, "Pilot compiled / paused")


def repair_bot(machine):
    before = glyphs(machine, TICKS)
    edit(machine)
    errors = (
        ("; pilot\n(defun bot (", "Line 2 Missing closing parenthesis"),
        ("(defun bot () :right))", "Line 1 Unexpected )."),
        ('(defun bot () "hi)', "Unfinished string. Close the text with a double quote."),
        ("(defun bot () :)", "Give the colon a name, like :forward."),
        ("(defun bot () (if t :left :right :extra))", "Write (if test yes no)."),
        ("(defun bot () (let tile :forward))", "Put LET bindings in a list"),
        ("(defun bot () (setq turns))", "SETQ needs a value after each name"),
        ("(defun bot (n) :right)", "Give BOT an empty input list"),
        ("(defun wheel () :right)", "Your pilot needs a BOT function"),
        ("(defun bot () (let ((x 0) (x 2)) x))", "Each name in one LET must be different"),
        ("(defun bot () (quote 1 2))", "QUOTE takes one value"),
        ("(defun bot () (cond t :right))", "Each COND choice needs its own list"),
        ("(defun bot () (let ((:x 1)) :right))", "Use a variable name such as TILE"),
        ("(defun turn (x x) x)\n(defun bot () :left)", "Each function input needs a different name"),
        ("(scan 1 :left)", "Put actions inside a function"),
    )
    for source, message in errors:
        replace(machine, source)
        press_key(machine, APPLY)
        expect(machine, (7, 38, 77, 1), message)
        assert "Compile error" in glyphs(machine, EDITOR_DIAGNOSTIC)
        assert "LISP SOURCE EDITOR" in glyphs(machine, EDITOR)
    press_key(machine, MANUAL)
    click_cell(machine, 16, 22)
    expect(machine, MANUAL_PAGE, "Fix definitions")
    expect(machine, (42, 14, 70, 17), "(if t :left :right)")
    press_key(machine, MANUAL)
    expect(machine, (7, 38, 77, 1), "Put actions inside a function")
    machine.key("\x1b")
    expect(machine, NOTICE, "Edit cancelled")
    edit(machine)
    expect(machine, (11, 11, 70, 1), "(defun bot () (scan 3 :left) :wait)")
    for expression, message in (
        (":jump", "BOT must return :forward, :back, :left, :right or :wait"),
        ("forward", "This name has no value yet."),
        ("(sacn 1 :left)", "Unknown function. Check the first name"),
        ("(scan 1)", "A function call needs another input"),
        ("(scan 1 :lift)", "Try :ahead, :back, :left, :right"),
    ):
        replace(machine, f"(defun bot () {expression})")
        press_key(machine, RUN)
        expect(machine, NOTICE, message)
        assert glyphs(machine, TICKS) == before
        edit(machine)

    replace(machine, "(defun bot () (loop))")
    press_key(machine, RUN)
    expect(machine, NOTICE, "Pilot computing")
    machine.key("\x1b")
    expect(machine, NOTICE, "decision interrupted")
    assert glyphs(machine, TICKS) == before
    edit(machine)
    replace(machine, '(defun bot () (error "BENT AXLE"))')
    press_key(machine, RUN)
    expect(machine, NOTICE, "BENT AXLE", steps=150)
    assert "BOT PAUSED" in glyphs(machine, NOTICE).upper()
    expect(machine, MODE, "PAUSED")

    edit(machine)
    replace(machine, PROGRAM)
    press_key(machine, APPLY)
    new_run(machine, 217)
    for n in range(1, 4):
        tick(machine, n)
    expect(machine, POSITION, "POS      5, 2")
    expect(machine, (90, 26, 31, 1), "(scan 1 :ahead)")
    expect(machine, (90, 16, 30, 1), "01 / RELAY")


def save(machine):
    machine.key("s")
    expect(machine, NOTICE, "Game saved", steps=250, clocks=10_000_000)
    machine.key("q")
    machine.await_prompt("/>")


def second_game(machine):
    launch(machine)
    pick_mode(machine, "NEW GAME")
    enter_slot(machine, 2)
    new_run(machine, 90210)
    edit(machine)
    replace(machine, "(defun bot () :left)")
    press_key(machine, APPLY)
    expect(machine, NOTICE, "Pilot compiled / paused")
    tick(machine, 1)
    tick(machine, 2)
    expect(machine, (90, 14, 30, 1), "WEST")
    save(machine)


def keep_saved_game(machine):
    launch(machine)
    pick_mode(machine, "NEW GAME")
    expect(machine, (28, 27, 72, 1), "217")
    expect(machine, (28, 30, 72, 1), "90210")
    machine.key("1")
    expect(machine, MENU_NOTICE, "replace")
    expect(machine, (28, 39, 72, 1), "Y   Start new run")
    machine.key("n")
    expect(machine, PICKER, "SELECT SLOT")
    machine.key("1")
    expect(machine, MENU_NOTICE, "replace")
    machine.key("y")
    expect(machine, MODE, "PAUSED", steps=150, clocks=10_000_000)
    expect(machine, TICKS, "TICKS 0 ")
    assert "SEED  " in glyphs(machine, SEED)
    new_run(machine, 404)
    tick(machine, 1)
    machine.key("q")
    machine.await_prompt("/>")


def restore_second(machine):
    launch(machine)
    pick_mode(machine, "RESUME")
    enter_slot(machine, 2)
    expect(machine, SEED, "SEED  90210")
    expect(machine, TICKS, "TICKS 2 ")
    edit(machine)
    expect(machine, (11, 11, 70, 1), "(defun bot () :left)")
    machine.key("\x1b")
    tick(machine, 3)
    expect(machine, (90, 14, 30, 1), "SOUTH")
    machine.key("q")
    machine.await_prompt("/>")


def overwrite_second(machine):
    launch(machine)
    pick_mode(machine, "NEW GAME")
    machine.key("2")
    expect(machine, MENU_NOTICE, "replace")
    machine.key("y")
    expect(machine, MODE, "PAUSED", steps=150, clocks=10_000_000)
    new_run(machine, 31337)
    save(machine)


def restore(machine):
    launch(machine)
    pick_mode(machine, "RESUME")
    expect(machine, (28, 27, 72, 1), "SAVED RUN")
    enter_slot(machine, 1)
    expect(machine, SEED, "SEED  217")
    expect(machine, TICKS, "TICKS 3 ")
    expect(machine, POSITION, "POS      5, 2")

    edit(machine)
    expect(machine, (11, 11, 70, 10), "(defun repeatable ()")
    replace(machine, "(defun bot () :back)")
    machine.key("\x1b")
    # The fourth call must turn right. Reinstalling the program or resetting its
    # state would drive forwards; erroneously applying the cancelled edit reverses.
    tick(machine, 4)
    expect(machine, POSITION, "POS      5, 2")
    expect(machine, (90, 14, 30, 1), "SOUTH")
    expect(machine, (90, 32, 32, 1), "RIGHT")

    machine.key("t")
    expect(machine, EDITOR, "LISP SOURCE EDITOR", steps=250, clocks=10_000_000)
    source_box = (11, 11, 70, 4)
    expect(machine, source_box, "(evolved-bot)")
    candidate = glyphs(machine, source_box)
    assert "(defun bot" in candidate.lower(), candidate
    press_key(machine, APPLY)
    expect(machine, NOTICE, "Pilot compiled / paused")
    tick(machine, 5)
    expect(machine, (90, 26, 31, 1), "(scan ")
    edit(machine)
    expect(machine, source_box, "(evolved-bot)")
    assert glyphs(machine, source_box) == candidate
    machine.key("\x1b")
    machine.key("q")
    machine.await_prompt("/>")


def main(mcp, kernel, system):
    with tempfile.TemporaryDirectory() as scratch:
        image = Path(scratch) / "factory.img"
        shutil.copyfile(system, image)
        with Machine(mcp, kernel, image) as machine:
            empty_menu(machine)
            launch(machine)
            pick_mode(machine, "NEW GAME")
            enter_slot(machine, 1)
            new_run(machine, 81)
            presentation(machine)
            idle_motion(machine)
            field_guide(machine)
            drive_course(machine)
            manual_examples(machine)
            highlighted_errors(machine)
            scan_directions(machine)
            repair_bot(machine)
            save(machine)
            legacy = machine.tool("fs.stat", path="/WORK/ROBOMAZE.A")
            assert legacy["size"] > 0
            second_game(machine)
            keep_saved_game(machine)
            assert machine.tool("fs.stat", path="/WORK/ROBOMAZE.A") == legacy
            # A single-slot installation has world bands without a menu summary.
            machine.line("run rm /WORK/ROBOMAZE.INF")
            machine.await_prompt("/>")
        with Machine(mcp, kernel, image) as machine:
            restore(machine)
        with Machine(mcp, kernel, image) as machine:
            restore_second(machine)
            overwrite_second(machine)
        with Machine(mcp, kernel, image) as machine:
            launch(machine)
            pick_mode(machine, "RESUME")
            expect(machine, (28, 27, 72, 1), "SAVED RUN")
            expect(machine, (28, 30, 72, 1), "SEED 31337")
            enter_slot(machine, 2)
            expect(machine, SEED, "SEED  31337")
            tick(machine, 1)
            expect(machine, POSITION, "POS      3, 2")
    print("Robo Maze guest passed: menus, isolated saves, editor, courses, training and media")


if __name__ == "__main__":
    main(*sys.argv[1:])

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
