<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# Robo-Soccer policy primitives

A policy tree is an action symbol or a list of the form
`(predicate true-branch false-branch)`. For example,
`(NEAR-SIDEWALL KICK INTERCEPT)` means to use `KICK` when
`abs(ball.y) >= 500 mm`, and `INTERCEPT` otherwise. Native evaluation reads
the predicate, follows one branch, and returns the single action at its leaf.

In the match viewer, **P** expands both programs. **E** opens the primitive
view at the mint robot's latest action. **[** and **]** move through the other
actions, predicates, and simulator routines.

## Expand CHASE

`CHASE` uses the ball position as a movement target. It leaves the powered kick disabled. The native engine does the following on the current simulation tick.

1. **Read** the current ball coordinates `(ball.x, ball.y)`.
2. **Clamp** the target to the space legal for the robot's center. The center
   stays a radius away from walls, including the chamfered corners and goal
   recess. The radius is 110 mm and the pitch is 2,000 × 1,400 mm.
3. **Subtract** the robot position from the clamped target to get `dx, dy`.
   Estimate range as `max(abs(dx), abs(dy)) + floor(min(abs(dx), abs(dy)) / 3)`.
4. **Scale and add** the movement. When range is over 10 mm, use
   `(dx * 10 / range, dy * 10 / range)` mm as the step. Otherwise use the
   remaining delta. Add that step to the robot's position. The engine updates
   its heading from the scaled vector when the range is nonzero.
5. **Resolve contact** after both robots move and the ball advances. If the
   robot and ball centers are less than 147 mm apart, separate the overlap
   along their normal. Compute forward approach as
   `dot(step, normal) / floor(length(normal))`. If that is positive, the
   robot can add enough outward ball speed to reach the approach speed.
   Subtract existing outward velocity before adding only a positive
   difference. `KICK` instead targets 18 mm per tick when approach exceeds
   5 mm per tick. Zero separation uses the robot's attack direction so that
   normalization has a nonzero divisor.

All coordinates use 16 integer units per millimeter. The movement and contact
primitives are integer loads, adds, subtracts, multiplies, divides, comparisons,
and clamps. The ball remains its own body. Each tick contains it within the
pitch and multiplies its velocity by `61 / 64`. The referee then checks
goal-wall contact, stalled play, and time. Both selected policies read the current simulation state for every decision.

[Native target selection](policy.c) · [Native physics and contact solver](physics.c) ·
[Referee](referee.c)

## All eight action leaves

The actions choose a target. The same drive and contact primitives apply to all
of them. The attack direction is `+1` or `-1` toward the opposing goal.

| Symbol | Target and effect |
| --- | --- |
| `WAIT` | Current robot position. Produces no drive step while the robot is within legal bounds. |
| `CHASE` | Ball position. Can push the ball on contact. |
| `LINE-UP` | Point 177 mm behind the ball along its approximate line to the opposing goal. Clamp the target at the home end. If the robot is less than 55 mm behind the ball and within 170 mm laterally, offset the target 230 mm away from the ball's nearer sideline. |
| `KICK` | Ball position. Adds the powered impulse after a sufficiently direct contact. |
| `GUARD` | 210 mm out from the home goal line. Follow ball Y within ±275 mm. |
| `INTERCEPT` | Ball position plus ten ticks of current ball velocity. |
| `WING-UP` | 110 mm behind the ball in attack coordinates and 195 mm toward the top sideline. |
| `WING-DOWN` | 110 mm behind the ball in attack coordinates and 195 mm toward the bottom sideline. |

## All nine predicates

| Symbol | True when |
| --- | --- |
| `BALL-NEAR` | Approximate robot-to-ball range is at most 235 mm. |
| `BEHIND-BALL` | The ball is more than 30 mm ahead of this robot in attack coordinates. |
| `DANGER` | Ball X projected 12 ticks forward is below −270 mm in attack coordinates. |
| `BALL-AHEAD` | Ball X exceeds 100 mm in attack coordinates. |
| `ALIGNED` | Absolute difference between robot Y and ball Y is less than 105 mm. |
| `CROWDED` | Approximate opponent-to-ball range is less than 250 mm. |
| `NEAR-SIDEWALL` | Absolute ball Y is at least 500 mm. |
| `BALL-UP` | Ball Y is less than robot Y, toward the top of the screen. |
| `RACING-HOME` | The ball moves toward the home goal faster than 3 mm per tick along X. |

The genetic program can choose, repeat, swap, and nest these symbols. Sensor
thresholds, movement arithmetic, impulses, and referee rules stay fixed by the
simulator. The maximum evolved tree has 31 nodes and depth four.

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
