"""Play, edit, debug and resume Robo Maze through its own graphical controls."""

from pathlib import Path
import shutil
import sys
import tempfile

from lisp_demos import Machine


MODE = (90, 7, 30, 1)
NOTICE = (5, 47, 118, 1)
EDITOR = (7, 9, 65, 1)
EDITOR_DIAGNOSTIC = (7, 34, 75, 1)
TICKS = (90, 37, 32, 1)
POSITION = (90, 12, 30, 1)
SEED = (45, 3, 38, 1)
FLOOR = (90, 3, 30, 1)
TRACK = (89, 41, 33, 1)
APPLY = 59  # SDL scancode F2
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
    expect(machine, (7, 10, 72, 1), "ROBO MAZE / FIELD MANUAL")
    expect(machine, (7, 24, 74, 1), "(scan forward right)")
    machine.key("\x1b")


def drive_course(machine):
    new_run(machine, 217)
    for n in range(1, 13):
        tick(machine, n)
        if n == 3:
            expect(machine, (90, 16, 30, 1), "02 / LIFT")
        elif n == 6:
            expect(machine, (90, 34, 32, 1), "BELT TRANSFER")
    expect(machine, FLOOR, "FLOOR  2")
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


def repair_bot(machine):
    edit(machine)
    replace(machine, "(defun bot (")
    press_key(machine, APPLY)
    expect(machine, EDITOR_DIAGNOSTIC, "Compile error")
    assert "LISP SOURCE EDITOR" in glyphs(machine, EDITOR)
    expect(machine, (7, 35, 75, 1), "reader-error")
    replace(machine, "(defun bot () (if t :left :right :extra))")
    press_key(machine, APPLY)
    expect(machine, (7, 35, 75, 1), "program-error")

    before = glyphs(machine, TICKS)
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
    expect(machine, (90, 27, 31, 1), "SCAN(1,0)")
    expect(machine, (90, 16, 30, 1), "02 / LIFT")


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
    expect(machine, SEED, "SEED  81")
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
    expect(machine, (90, 27, 31, 1), "SCAN(")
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
            presentation(machine)
            drive_course(machine)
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
