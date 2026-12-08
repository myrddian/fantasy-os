<!--
Copyright (c) 2026 Enzo Reyes.
Licensed under the GNU General Public License, version 3 or any later version.
Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
See LICENSE for the terms governing use, modification, and redistribution.
-->

# CONS-32 Robo-Soccer plan

Start with a deterministic 1v1 simulator and evolve the players in Lisp. Use the
2026 RoboCupJunior Soccer Entry Infrared League rules for the first match
profile. The Entry rules are published for regional and super-regional play.
[Official RoboCupJunior Soccer Entry Rules](https://robocup-junior.github.io/soccer-rules-entry/master/rules.html)

## Match rules

| Rule | CONS-32 design |
| --- | --- |
| One autonomous robot per side | Use equal circular bodies with a 220 mm footprint. Each robot acts on observations in its own frame of reference. The viewer controls playback and leaves both policies autonomous during the match. |
| Walled pitch and recessed goals | Use a 2,000 × 1,400 mm playing area, approximately 140 mm corner chamfers, centered 500 mm goal mouths with 74 mm recesses, and a 74 mm ball. These pitch dimensions are choices within the Entry ranges. |
| Kickoff and halftime | Place the ball at center, keep both robots in their own halves and outside the goal recesses, and keep the defender at least 300 mm from the ball. Start both on the referee signal. Switch ends and opening kickoff at halftime. |
| Goal and restart | Award a goal when the ball touches the back wall of the goal. The end of the pitch determines the scoring team, so own goals count. Give the next kickoff to the team that conceded. |
| Ball remains contestable | Keep the ball as a separate physics body. The first version uses a contact kick and has no dribbler. Calibrate maximum kick impulse using the rulebook's test from inside a goal, where the ball must stop before entering the opposing half. |
| Lack of progress | After a scheduled referee count, move a stuck ball to the nearest free neutral spot. Use the five published spot locations. Fix the simulation threshold and tie order in the match profile so the call can be replayed. |
| Match clock and result | Use two 10-minute halves and a five-minute halftime break in the rules profile. Trim the final recorded goal margin to ten. The training profile uses shorter halves with the same referee and scoring rules. Skip the halftime break during training and let the demo viewer shorten it during playback. |

Rules adopted from the Entry book's gameplay, field, robot dimensions, and
kicker test sections. The plan covers simulated gameplay. Physical inspection
and tournament procedures belong to the competition.
[Official RoboCupJunior Soccer Entry Rules](https://robocup-junior.github.io/soccer-rules-entry/master/rules.html)

## Implementation sequence

1. **Physics and referee.** Run fixed-point movement and collisions in guest C
   at 60 ticks per simulated second. Make the referee own kickoffs, half changes,
   goals, and stalled-ball resets. Run bouts headlessly and record the seed,
   match profile, policy IDs, and referee events. A replay must reproduce the
   same scores and event ticks.
2. **Evolvable policies.** Reuse the maze program trees, tournaments, subtree
   crossover, mutation, and elitism. Add comparisons and conditionals. Score
   drive and turn actions plus a contact kick using local observations such as
   the ball's bearing and range, goal bearings, and nearby walls and opponent.
   Give Lisp control of breeding and run the bounded policy evaluator and match
   batches in native guest code. Compare native tree scores with a Lisp reference.
3. **Training and evaluation.** Start with fixed chase, defend, and shoot bots.
   Cycle in a frozen pool of earlier champions. Rank by match points, then
   rule-capped goal difference. Use paired starts with both sides and kickoff
   assignments swapped. Keep separate seeds and opponents for the final evaluation.
4. **Show the tactics.** Reuse Star Seeker's tile and sprite workflow for the
   pitch, robots, and ball. Use LIBSND for referee and goal cues. Show the current
   generation, match results, and winning Lisp expression. Replay an early player
   and the champion against the same opponent and kickoff so changes in play are visible.

## First milestone

Verify kickoff spacing, side switching, goal-back-wall contact, own goals,
neutral-spot placement, calibrated kick reach, and the final score cap with
deterministic fixtures. Finish with an evolved player that wins more often than
it loses against the fixed bots on held-out paired matches. Report wins, draws,
losses, and goal difference per opponent, then demonstrate a replay on CONS-32.

Add 2v2 after 1v1. Use the separate international Soccer rulebook for the
2v2 match profile and evaluate passing and positioning within that profile.
[Official 2026 RoboCupJunior Soccer Rules](https://robocup-junior.github.io/soccer-rules/master/rules.html)

<!--
SPDX-FileCopyrightText: 2026 Enzo Reyes
SPDX-License-Identifier: GPL-3.0-or-later
-->
