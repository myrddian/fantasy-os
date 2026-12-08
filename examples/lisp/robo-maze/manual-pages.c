/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "manual-pages.h"

const ManualPage rm_manual_pages[] = {
    {"Your first shift",
     "Reach the amber relay, then the star lift. Your robot starts\n"
     "facing east. Every time the factory asks BOT what to do,\n"
     "it takes one action. This is a whole working pilot.",
     "(defun bot ()\n  :forward)",
     "E opens the editor. F2 applies your code. Press N on the board\n"
     "to see one decision, or Space to keep going. R retries a floor.\n"
     "G chooses a seed, T trains a pilot, and S saves to your slot.\n"
     "Choose Resume at the title to continue a saved shift. Q quits."},
    {"Reading Lisp",
     "Read a Lisp call from the opening parenthesis. The first word\n"
     "names the job. The words after it are its inputs. A nested call\n"
     "gives its answer to the call around it.",
     "(scan 2 :left)\n\n(eq (scan 2 :left) :wall)",
     "SCAN reads a tile two squares to your left. EQ asks whether\n"
     "that tile is a wall. A colon starts a name such as :wall.\n"
     "A semicolon starts a comment that lasts to the end of the line."},
    {"Making choices",
     "IF starts with a question. A true answer picks the first result.\n"
     "NIL means false and picks the other result. Use EQ for names\n"
     "like :wall and = for numbers. OR accepts either test.",
     "(if (or (eq (scan 1 :ahead) :wall)\n"
     "        (eq (scan 1 :ahead) :pit))\n"
     "    :right\n    :forward)",
     "Try replacing :right with :left. For more choices, use COND.\n"
     "Write each choice as (test result). The first true test wins.\n"
     "A final (t :wait) gives a default action."},
    {"Names and memory",
     "DEFUN defines a function. Its input names go in parentheses.\n"
     "LET gives a value a local name, so you can read a sensor once.\n"
     "DEFVAR gives your pilot a memory. SETQ changes its value.",
     "(defun blocked (tile)\n  (or (eq tile :wall) (eq tile :pit)))\n\n"
     "(defun bot ()\n  (let ((ahead (scan 1 :ahead)))\n"
     "    (if (blocked ahead) :left :forward)))",
     "A helper can take inputs. The factory calls BOT with none.\n"
     "See Counting turns for a robot that remembers between ticks."},
    {"Sensing and moving",
     "Read any tile up to two squares from your wheels on either axis.\n"
     "Directions turn with the robot. Two distance/direction pairs\n"
     "reach a corner. Click a tile or use the arrows on the Scan card.",
     "(scan 0 :centre)     ; under your wheels\n(scan 2 :left)       ; two squares left\n"
     "(scan 2 :ahead 1 :right)\n(target)             ; :relay, then :lift\n"
     "(heading)            ; 0 north, 1 east, 2 south, 3 west",
     "Return :forward, :back, :left, :right or :wait. A belt pushes\n"
     "once, a gear turns you clockwise, and a pit reboots you.\n"
     "Outside the factory the sensor reads :wall."},
    {"Fix punctuation",
     "A compile error keeps your draft open. Look for the ! beside\n"
     "the highlighted line. The cursor shows where to start fixing it.\n"
     "For a missing ), check the opening parenthesis on that line.",
     "(defun bot () :forward     ; missing closing parenthesis\n"
     "(defun bot () :forward)    ; repaired\n\n"
     "(defun bot () :left))      ; extra closing parenthesis\n"
     "(defun bot () :left)       ; repaired",
     "Unfinished string? Close the text with a double quote.\n"
     "A colon needs a name after it, like :forward. Press F2 to retry.\n"
     "Esc discards the draft and keeps your applied pilot."},
    {"Fix definitions",
     "Read the message at the foot of the editor. An IF needs a test,\n"
     "a yes result and optionally a no result. Put LET bindings inside\n"
     "one outer list. Give SETQ a name followed by a value.",
     "(if t :left :right :wait)   ; too many results\n"
     "(if t :left :right)         ; repaired\n\n"
     "(let tile :deck)            ; missing binding list\n"
     "(let ((tile :deck)) tile)   ; repaired\n\n"
     "(setq turns)                ; missing value\n(setq turns 0)              ; repaired",
     "Missing BOT or an input in BOT's list? Start with\n"
     "(defun bot () :forward) and edit the action inside."},
    {"Fix names and lists",
     "A name holds one value at a time. Give each input to a helper\n"
     "its own name. In a LET, give each local name its own job.",
     "(let ((x 1) (x 2)) x)      ; two names both called x\n"
     "(let ((x 1) (y 2)) x)      ; repaired\n\n"
     "(cond t :right)            ; a choice needs parentheses\n"
     "(cond (t :right))          ; repaired\n\n"
     "(quote red blue)           ; QUOTE takes one value\n"
     "(quote (red blue))         ; one list containing both names",
     "Use a plain name like tile for a variable. The colon in :tile\n"
     "makes it a keyword. Use keywords for actions and sensor answers."},
    {"When a bot stops",
     "Some mistakes appear on the first step. The board pauses and\n"
     "shows the reason. Read the drive log, then press E to repair\n"
     "your pilot and F2 to apply the change.",
     "(scan 3 :left)       ; too far away\n(scan 2 :left)       ; within reach\n\n"
     "(defun bot () :jump) ; the motor cannot do this\n(defun bot () :back) ; a supported action",
     "A name with no value? Use :forward for an action, or give the\n"
     "variable a value. Unknown function? Check the first word after\n"
     "the opening parenthesis. (sacn 1 :left) should be (scan 1 :left).\n"
     "If a call needs another input, check the example in the API.\n"
     "Esc interrupts a long decision."},
    {"Dispatch courier",
     "A first pilot for Dispatch Bay. Its only job is to go straight.\n"
     "Copy it, apply it with F2, then press N a few times.",
     "(defun bot ()\n  :forward)",
     "Watch the relay change your target to the lift. What happens\n"
     "when this pilot meets a wall on the next floor?"},
    {"Careful scout",
     "Take one reading ahead. Turn left at a wall or a pit. Otherwise\n"
     "drive forward. Reading the sensor once also makes the log\n"
     "easier to follow.",
     "(defun bot ()\n  (let ((tile (scan 1 :ahead)))\n"
     "    (if (or (eq tile :wall) (eq tile :pit))\n"
     "        :left\n        :forward)))",
     "Try turning right instead. Use the same seed and R to compare\n"
     "where the two versions go."},
    {"Counting turns",
     "Give the robot a counter. Go forward on the first two calls,\n"
     "then turn right on the third. MOD gives the remainder after\n"
     "division. Every multiple of three has remainder zero.",
     "(defparameter *steps* 0)\n\n(defun bot ()\n"
     "  (setq *steps* (1+ *steps*))\n  (if (= (mod *steps* 3) 0)\n"
     "      :right\n      :forward))",
     "Change 3 to 4. Applying this DEFPARAMETER starts the count at\n"
     "zero again. Can you predict the next turn before pressing N?"},
};

const int rm_manual_count = sizeof(rm_manual_pages) / sizeof(rm_manual_pages[0]);

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
