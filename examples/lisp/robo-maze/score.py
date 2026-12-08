# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

"""Compose the three eight-lane factory scores for the guest tracker and live SID bass."""
import sys

from kit import Pattern, write_mod


# The game voices the bass roots on its synth. Kit lanes carry percussion (0–3),
# chords (4), lead (5), counterpoint (6) and the opposite-side echo/transition (7).
def drums(p, bar, lane, sample, hits, pitch=60):
    for step, volume in hits:
        p.hit(bar * 16 + step, lane, sample, pitch, volume=volume)


def melody(p, bar, lane, sample, phrase, volume, echo=0):
    for step, note in phrase:
        row = bar * 16 + step
        p.hit(row, lane, sample, note, volume=volume)
        if echo and row + echo < 64:
            p.hit(row + echo, 7, sample, note, volume=volume // 3)


def transition(p, sample, pitch, volume, row=56):
    p.hit(row, 7, sample, pitch, volume=volume)


# Clockwork Courier. The metal/hat dialogue arrives just behind the kick and
# the hook answers it on the late sixteenths. Dm7 – G – Am7 – Cmaj7.
CLOCK_CALL = (
    ((2, 69), (5, 72), (10, 76), (14, 74)),
    ((1, 71), (6, 74), (10, 69)),
    ((2, 72), (5, 76), (10, 79), (14, 76)),
    ((1, 74), (6, 71), (11, 67), (14, 69)),
)
CLOCK_REPLY = (
    ((0, 77), (3, 76), (9, 72), (14, 69)),
    ((2, 74), (6, 71), (13, 69)),
    ((0, 76), (3, 79), (9, 76), (13, 72)),
    ((2, 71), (7, 74), (10, 72), (15, 67)),
)


def clockwork(section):
    p = Pattern()
    opening, quiet = section == 'pickup', section == 'power cut'
    drive = section in ('answer', 'clutch', 'double')
    for bar, root in enumerate((62, 67, 69, 60)):
        if quiet:
            kick = ((0, 23),) if bar == 3 else ()
        elif opening and bar < 2:
            kick = ((0, 28), (8, 22))
        else:
            kick = ((0, 32), (4, 27), (8, 31), (12, 28))
        drums(p, bar, 0, 'kick', kick)
        if not quiet and (not opening or bar >= 2):
            drums(p, bar, 1, 'clap', ((4, 19), (12, 23)))
        if drive and bar & 1:
            drums(p, bar, 1, 'rim', ((7, 10), (15, 12)), 64)
        for step in (2, 6, 10, 14):
            if quiet and step != 14:
                continue
            hat = 'openhat' if step == 14 and bar & 1 else 'hat'
            p.hit(bar * 16 + step, 2, hat, 62, volume=9 if step < 10 else 12)
        if not opening and not quiet:
            drums(p, bar, 3, 'metal', ((3, 9), (11, 13)), 66 - 2 * (bar & 1))
            p.fx(bar * 16 + 3, 3, 0xE, 0xD2)
        # Spell G and B separately to keep the Dorian seventh under the lead.
        chord = ('stab', 'bell', 'stab', 'major')[bar]
        for step in ((0, 10) if quiet else (2, 10)):
            pitch = root + 4 if bar == 1 and step == 10 else root
            p.hit(bar * 16 + step, 4, chord, pitch, volume=14 if quiet else 12)
        if opening and bar < 2:
            continue
        if quiet:
            melody(p, bar, 5, 'bell', CLOCK_CALL[bar][::2], 16, 5)
        else:
            phrase = CLOCK_REPLY if section in ('answer', 'double') else CLOCK_CALL
            melody(p, bar, 5, 'lead', phrase[bar], 19, 3 if drive else 0)
        if section in ('double', 'coast'):
            melody(p, bar, 6, 'bell', ((0, root + 7), (8, root + 12)), 11)
    if section in ('pickup', 'power cut'):
        transition(p, 'riser', 64, 14, 52)
    if section in ('answer', 'coast'):
        drums(p, 3, 3, 'rim', ((10, 9), (13, 14), (14, 16), (15, 18)), 67)
    if section == 'clutch':
        transition(p, 'crash', 62, 16, 0)
    return p


# Glass Relay. Half-time drums underneath a bell phrase grouped 3+3+2.
# Bm7 – Gmaj7 – Dmaj7 – Asus2. The last chord has no third.
GLASS_QUESTIONS = (
    ((0, 78), (6, 73), (12, 74)), ((3, 71), (9, 69), (14, 66)),
    ((0, 73), (6, 76), (12, 78)), ((3, 76), (9, 71), (14, 69)),
)
GLASS_ANSWERS = (
    ((2, 74), (5, 78), (11, 81)), ((1, 78), (7, 74), (13, 71)),
    ((2, 76), (5, 73), (11, 69)), ((1, 71), (7, 76), (13, 73)),
)


def glass(section):
    p = Pattern()
    quiet = section in ('condense', 'suspension')
    for bar, root in enumerate((59, 55, 62, 57)):
        if section == 'suspension':
            kick = ((0, 22),) if bar in (0, 3) else ()
        elif quiet:
            kick = ((0, 25), (11, 18)) if bar & 1 else ((0, 25),)
        else:
            kick = ((0, 30), (6, 21), (11, 27)) if bar & 1 else ((0, 30), (10, 27))
        drums(p, bar, 0, 'kick', kick, 59)
        if not quiet or (section == 'condense' and bar == 3):
            drums(p, bar, 1, 'snare', ((8, 22),), 58)
            drums(p, bar, 2, 'hat', ((2, 10), (5, 6), (10, 9), (15, 7)), 64)
            if bar & 1:
                drums(p, bar, 3, 'openhat', ((7, 10), (13, 9)), 57)
        elif bar & 1:
            drums(p, bar, 3, 'metal', ((13, 6),), 71)
        if bar != 3:
            p.hit(bar * 16, 4, 'stab' if bar == 0 else 'major', root, volume=16)
            if section in ('refraction', 'cascade'):
                p.hit(bar * 16 + 10, 4, 'bell', root + 14, volume=11)
        else:
            melody(p, bar, 4, 'bell', ((0, 64), (6, 71), (12, 69)), 15)
        phrase = GLASS_ANSWERS if section in ('refraction', 'cascade') else GLASS_QUESTIONS
        notes = phrase[bar][::2] if section == 'condense' else phrase[bar]
        melody(p, bar, 5, 'bell', notes, 19 if quiet else 22, 3)
        if section in ('refraction', 'cascade', 'disperse'):
            octave = (71, 67, 74, 69)[bar]
            melody(p, bar, 6, 'lead', ((4, octave), (12, octave + 2)), 12)
    if section in ('suspension', 'disperse'):
        transition(p, 'riser', 55, 12, 54)
        drums(p, 3, 3, 'rim', ((8, 8), (11, 11), (14, 14)), 69)
    if section == 'cascade':
        transition(p, 'crash', 57, 15, 0)
        drums(p, 3, 1, 'snare', ((13, 12), (15, 15)), 64)
    return p


# Arc Furnace. E/F semitone friction, a short-short-long hammer figure,
# then an eight-bar return with the lead and metal patterns interlocked.
ARC_RIFF = (
    ((0, 64), (3, 65), (6, 71), (11, 67)), ((0, 65), (3, 69), (6, 72), (14, 71)),
    ((0, 64), (3, 67), (6, 71), (11, 77)), ((0, 69), (3, 65), (8, 62), (14, 65)),
)
ARC_ANSWER = (
    ((0, 76), (5, 71), (9, 67), (12, 65)), ((0, 72), (5, 69), (9, 65), (15, 67)),
    ((0, 76), (5, 79), (9, 77), (12, 71)), ((0, 74), (5, 69), (9, 65), (15, 62)),
)


def furnace(section):
    p = Pattern()
    quiet = section in ('ignition', 'slag')
    for bar, root in enumerate((64, 65, 64, 62)):
        if section == 'slag':
            kick = () if bar < 2 else ((0, 25), (8, 20))
        elif section == 'ignition' and bar < 2:
            kick = ((0, 30), (8, 27))
        else:
            kick = ((0, 34), (4, 29), (8, 33), (12, 30))
        drums(p, bar, 0, 'kick', kick, 61)
        if not quiet or bar >= 2:
            drums(p, bar, 1, 'snare', ((4, 22), (12, 25)), 63)
        for step in ((2, 10) if quiet else (2, 6, 10, 14)):
            p.hit(bar * 16 + step, 2, 'openhat' if step == 14 else 'hat', 66,
                  volume=13 if step == 14 else 10)
        if not quiet:
            hits = ((1, 8), (6, 12), (9, 8), (13, 15)) if bar & 1 else ((3, 10), (7, 13), (11, 9))
            drums(p, bar, 3, 'metal', hits, 57 + bar)
        for step in ((0,) if quiet else (0, 7, 13)):
            p.hit(bar * 16 + step, 4, 'major' if bar == 1 else 'stab', root,
                  volume=15 if step == 0 else 11)
        riff = ARC_ANSWER if section in ('forge', 'strike', 'anneal') else ARC_RIFF
        phrase = riff[bar][::2] if quiet else riff[bar]
        melody(p, bar, 5, 'bell' if quiet else 'lead', phrase, 18 if quiet else 21,
               2 if section in ('strike', 'white heat') else 0)
        if section in ('white heat', 'strike', 'quench'):
            melody(p, bar, 6, 'bell', ((2, root + 12), (10, root + 7)), 12)
    if section in ('ignition', 'slag'):
        transition(p, 'riser', 62, 16)
    if section in ('white heat', 'strike'):
        drums(p, 3, 1, 'snare', ((11, 12), (13, 14), (14, 17), (15, 20)), 65)
    if section in ('forge', 'quench'):
        transition(p, 'crash', 64, 19, 0)
    if section == 'anneal':
        drums(p, 3, 3, 'metal', ((9, 13), (12, 15), (14, 18)), 71)
        p.fx(62, 3, 0xE, 0x93)
    return p


TRACKS = {
    'RMCLOCK': ('Clockwork Courier', 128, clockwork,
                ('pickup', 'mesh', 'answer', 'power cut', 'clutch', 'double', 'coast')),
    'RMGLASS': ('Glass Relay', 109, glass,
                ('condense', 'refraction', 'suspension', 'cascade', 'signal', 'disperse')),
    'RMARC': ('Arc Furnace', 146, furnace,
              ('ignition', 'press', 'forge', 'white heat', 'slag', 'quench', 'strike', 'anneal')),
}


if __name__ == '__main__':
    if len(sys.argv) != 3 or sys.argv[1] not in TRACKS:
        raise SystemExit('usage: score.py RMCLOCK|RMGLASS|RMARC OUTPUT')
    title, bpm, compose, sections = TRACKS[sys.argv[1]]
    patterns = [compose(section) for section in sections]
    write_mod(sys.argv[2], title, patterns, list(range(len(patterns))), bpm=bpm)

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
