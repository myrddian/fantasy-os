# Copyright (c) 2026 Enzo Reyes.
# Licensed under the GNU General Public License, version 3 or any later version.
# Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
# See LICENSE for the terms governing use, modification, and redistribution.

import json
from pathlib import Path
import subprocess
import sys

if len(sys.argv) != 2:
    raise SystemExit("Usage: python3 tests/benchmarks/sequencer-mod.py BASELINE_ROOT")
baseline = Path(sys.argv[1]).resolve() / "build"
selected = Path.cwd() / 'build'

def measure(build):
    with subprocess.Popen([build / 'cons32-mcp', '--disk', build / 'system.img',
                           build / 'kernel.c32n'], text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as server:
        def send(method, params, ident=None):
            request = {'jsonrpc': '2.0', 'method': method, 'params': params}
            if ident is not None:
                request['id'] = ident
            server.stdin.write(json.dumps(request) + '\n')
            server.stdin.flush()
            if ident is not None:
                return json.loads(server.stdout.readline())

        def call(tool, **arguments):
            reply = send('tools/call', {'name': tool, 'arguments': arguments}, 2)
            assert not reply['result']['isError'], reply
            return reply['result']['structuredContent']

        def advance(clocks):
            run = call('run_until', clocks=clocks)
            assert run['stop'] == 'Budget' and run['clocks'] == clocks, run
            return run

        send('initialize', {'protocolVersion': '2025-11-25', 'capabilities': {},
                            'clientInfo': {'name': 'mod-control', 'version': '1'}}, 1)
        send('notifications/initialized', {})
        advance(45000000)
        call('console_type', text='run modplay\r')
        advance(22500000)
        assert 'MOD path [/MUSIC/TEST.MOD]:' in call('console_read')['lines']
        call('console_type', text='\r')
        call('profile_start')
        for chunks in range(301):
            voices = call('sound_inspect')['channels'][:4]
            if all(voice['control'] == 1 for voice in voices):
                assert [v['rate'] for v in voices] == [12315, 24630, 16471, 18494]
                break
            advance(80000)
        else:
            raise AssertionError('MOD did not play the expected first row')
        preparation = call('profile_stop')
        call('profile_start')
        audio = call('sound_measure', clocks=16000000)
        playback = call('profile_stop')
        assert audio['frames'] == 44100 and audio['nonsilent_frames'] > 40000
        result = {'preparation_dispatches': preparation['dispatches'],
                  'preparation_edges': chunks * 80000, 'playback': audio,
                  'playback_dispatches': playback['dispatches']}
        if build == selected:
            state = call('sequencer_state')
            assert state['available'] and all(c['generation'] == 0 for c in state['channels'])
            result['sequencer_generations'] = [c['generation'] for c in state['channels']]
        server.stdin.close()
        assert server.wait(timeout=10) == 0
        return result

for name, build in [('baseline', baseline), ('packaged', selected)]:
    print(json.dumps({'path': name, **measure(build)}, sort_keys=True), flush=True)

# SPDX-FileCopyrightText: 2026 Enzo Reyes
# SPDX-License-Identifier: GPL-3.0-or-later
