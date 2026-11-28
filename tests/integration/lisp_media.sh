#!/bin/sh
# Exercise the public Lisp modules installed on the standard v5.1 disk.
set -eu

mcp=$1
kernel=$2
disk=$3
system_img=$4
mode=${5:-seed}
here=$(dirname "$0")
scratch=$(mktemp -d)
pid=
cleanup() {
    if [ -n "$pid" ]; then
        kill "$pid" 2>/dev/null || :
        wait "$pid" 2>/dev/null || :
    fi
    rm -rf "$scratch"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

fail() {
    echo "Lisp media: $*" >&2
    exit 1
}

request() {
    id=$((id + 1))
    printf '{"jsonrpc":"2.0","id":%s,"method":"%s","params":%s}\n' "$id" "$1" "$2" >&3
    IFS= read -r response <&4 || fail "MCP closed during $1"
    printf '%s\n' "$response" | jq -e '.error == null and (.result.isError // false) == false' >/dev/null ||
        fail "$1 $2: $response"
}

tool() {
    arguments=${2-'{}'}
    request tools/call "{\"name\":\"$1\",\"arguments\":$arguments}"
}

advance() {
    tool run_until "{\"clocks\":${1:-10000000}}"
}

console() {
    tool console_read
    screen=$(printf '%s\n' "$response" | jq -r '.result.structuredContent.lines[] | select(length > 0)')
}

# Await the completed command instead of feeding later input while its evaluation is still busy.
form() {
    typed=$1
    prompt=$2
    remaining=${3:-25}
    jq -cn --arg text "$typed" 'range(0; ($text | length); 24) as $i | {text: $text[$i:$i+24]}' >"$scratch/keys"
    while IFS= read -r part; do
        tool console_type "$part"
        advance 400000
    done <"$scratch/keys"
    tool console_type '{"text":"\n"}'
    while [ "$remaining" -gt 0 ]; do
        advance
        console
        transcript=$(printf '%s\n' "$screen" | awk -v cmd="$typed" '
            ($0 == "LISP> " cmd || $0 == "/> " cmd) { seen=1; output=""; next }
            seen { output=output $0 "\n" }
            END { printf "%s", output }')
        if printf '%s\n' "$transcript" | grep -q '^Error: '; then
            fail "$typed: $transcript"
        fi
        if [ -n "$transcript" ] && [ "$(printf '%s\n' "$transcript" | tail -n 1)" = "$prompt" ]; then
            return
        fi
        remaining=$((remaining - 1))
    done
    fail "expected $prompt after $typed, console was:
$screen"
}

expect_text() {
    printf '%s\n' "$transcript" | grep -Fqx -- "$1" || fail "$typed: expected $1, got $transcript"
}

run_lisp() {
    advance 50000000
    if [ "$mode" = native ]; then
        form 'run lisp /LISP/GFX.LSP /LISP/SND.LSP /LISP/CONTROL.LSP /LISP/C.LSP' 'LISP>' 65
        expect_text 'CONS-32 Lisp native REPL. Type :quit to leave.'
    else
        form 'run lisp --seed' 'LISP>'
        expect_text 'CONS-32 Lisp bootstrap REPL. Type :quit to leave.'
    fi
}

test_native() {
    form ':compile /LISP/MEDIA-CLIENT.LSP' 'LISP>' 150
    form '(gfx-open :buffered-640 :text-overlay)' 'LISP>'
    form '(gfx-palette-set 12 16711680)' 'LISP>'
    form '(media-native-client)' 'LISP>'
    expect_text '(16711680 167392)'
    form '(gfx-close)' 'LISP>'
    echo 'Lisp media: real guest-compiled client used both installed modules'
}

observe() {
    tool "$@"
    printf '%s\n' "$response" >>"$scratch/observations"
}

test_seed() {
    form ':load /LISP/GFX.LSP' 'LISP>'
    form ':load /LISP/SND.LSP' 'LISP>'
    form ':load /LISP/TESTGFX.LSP' 'LISP>'
    form ':load /LISP/TESTSND.LSP' 'LISP>'
    observe video_inspect
    observe sound_measure '{"clocks":1000000}'
    form '(gfx-open)' 'LISP>'
    form '(gfx-present)' 'LISP>'
    observe video_inspect
    form '(gfx-close)' 'LISP>'
    form '(media-gfx-draw)' 'LISP>'
    expect_text '65280'
    form "(%join (%spawn #'media-gfx-peer-rejected))" 'LISP>'
    expect_text '-6'
    form '(media-snd-start)' 'LISP>'
    for attempt in 1 2 3 4 5; do
        advance 20000000
        form '*media-snd-ready*' 'LISP>'
        if printf '%s\n' "$transcript" | grep -Fxq T; then break; fi
    done
    expect_text 'T'
    form '(media-snd-busy)' 'LISP>'
    expect_text ':SOUND-BUSY'
    observe video_inspect
    observe sound_measure '{"clocks":1600000}'
    form '(+ 19 23)' 'LISP>'
    expect_text '42'
    form '(media-snd-stop)' 'LISP>'
    expect_text ':SOUND-CLOSED'
    observe sound_measure '{"clocks":1600000}'
    form '(gfx-close)' 'LISP>'
    form '(media-gfx-cleanup)' 'LISP>'
    expect_text '42'
    form '(media-gfx-reopen)' 'LISP>'
    expect_text '42'
    form '(media-snd-probe)' 'LISP>'
    expect_text '(:GAIN-REJECTED :UNWOUND :RANGE-REJECTED 3 167392 65536)'
    jq -e -s '
        map(.result.structuredContent) as $r |
        ($r[0] | (.raster_640.active or .raster_1024.active) | not) and
        ($r[1].nonsilent_frames == 0) and
        ($r[2] | .width == 1024 and .height == 768 and .raster_1024.active) and
        ($r[3] | .raster_640.active and .raster_640.flips > 0) and
        ($r[4] | .frames == 4410 and .nonsilent_frames > 4000 and .peak_left > 0 and .peak_right > 0) and
        ($r[5] | .frames == 4410 and .nonsilent_frames == 0)
    ' "$scratch/observations" >/dev/null || fail "unexpected video or audio: $(cat "$scratch/observations")"
    echo 'Lisp media: packaged modules, default raster, peer ownership, concurrent stereo and cleanup passed'
}

cp "$system_img" "$scratch/media.img"
if [ "$mode" = native ]; then
    # Use the installed compiler bytes under a shorter path to fit the guest shell input limit.
    "$disk" "$scratch/media.img" get /LISP/COMPILER.LSP "$scratch/compiler.lsp"
    "$disk" "$scratch/media.img" put "$scratch/compiler.lsp" /LISP/C.LSP
    printf '%s\n' '(defun media-native-client () (list (gfx-palette-get 12) (snd-note-frequency 69)))' \
        >"$scratch/native.lsp"
    "$disk" "$scratch/media.img" put "$scratch/native.lsp" /LISP/MEDIA-CLIENT.LSP
else
    "$disk" "$scratch/media.img" put "$here/lisp/media-gfx.lsp" /LISP/TESTGFX.LSP
    "$disk" "$scratch/media.img" put "$here/lisp/media-snd.lsp" /LISP/TESTSND.LSP
fi
mkfifo "$scratch/in" "$scratch/out"
"$mcp" "$kernel" --disk "$scratch/media.img" <"$scratch/in" >"$scratch/out" &
pid=$!
exec 3>"$scratch/in" 4<"$scratch/out"
id=0
request initialize '{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"lisp-media","version":"1"}}'
printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}' >&3
run_lisp
if [ "$mode" = native ]; then
    test_native
else
    test_seed
fi
form ':quit' '/>'
expect_text 'exit 0'
exec 3>&- 4<&-
wait "$pid"
pid=
