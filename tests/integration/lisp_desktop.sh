#!/bin/sh
# Start an SDL desktop, save a guest-native world, and boot its exported disk through the same MCP bridge.
set -eu

desktop=$1
mcp=$2
kernel=$3
symbols=$4
microcode=$5
disk_tool=$6
source_disk=$7
band_disk=${8:-}
scratch=$(mktemp -d /tmp/cons32-lisp.XXXXXX)
socket="$scratch/live.sock"
desktop_pid=
bridge_pid=
id=0

cleanup() {
    if [ -n "$bridge_pid" ]; then
        kill "$bridge_pid" 2>/dev/null || true
        wait "$bridge_pid" 2>/dev/null || true
    fi
    if [ -n "$desktop_pid" ]; then
        kill "$desktop_pid" 2>/dev/null || true
        wait "$desktop_pid" 2>/dev/null || true
    fi
    rm -rf "$scratch"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

fail() {
    printf 'lisp desktop: %s\n' "$*" >&2
    if [ -s "$scratch/desktop.log" ]; then
        cat "$scratch/desktop.log" >&2
    fi
    exit 1
}

request() {
    id=$((id + 1))
    printf '{"jsonrpc":"2.0","id":%s,"method":"%s","params":%s}\n' "$id" "$1" "$2" >&3
    reply_attempt=0
    while [ "$reply_attempt" -lt 100 ]; do
        if jq -ces --argjson id "$id" '.[] | select(.id == $id)' "$scratch/replies" \
            >"$scratch/reply" 2>/dev/null; then
            return
        fi
        kill -0 "$bridge_pid" 2>/dev/null || break
        reply_attempt=$((reply_attempt + 1))
        sleep 0.05
    done
    fail "no MCP reply for $1 ($id). Last response: $(tail -n 1 "$scratch/replies")"
}

expect() {
    jq -e "$1" "$scratch/reply" >/dev/null || fail "unexpected MCP reply: $(cat "$scratch/reply")"
}

tool() {
    arguments=${2:-'{}'}
    request tools/call "$(printf '{"name":"%s","arguments":%s}' "$1" "$arguments")"
    expect '.error == null and .result.isError == false'
}

start_desktop() {
    "$desktop" --listen "$socket" --disk "$1" --disk-out "$2" --frame "$scratch/screen.ppm" \
        --ram-mib 16 --symbols "$symbols" "$kernel" >"$scratch/desktop.log" 2>&1 &
    desktop_pid=$!
    start_attempt=0
    while [ "$start_attempt" -lt 100 ]; do
        if [ -S "$socket" ]; then
            return
        fi
        kill -0 "$desktop_pid" 2>/dev/null || break
        start_attempt=$((start_attempt + 1))
        sleep 0.05
    done
    fail 'the desktop did not open its socket'
}

stop_desktop() {
    # SDL handles SIGTERM as a quit event, which writes the frame and medium.
    kill -TERM "$desktop_pid"
    wait "$desktop_pid" || fail 'the desktop did not exit cleanly'
    desktop_pid=
    [ ! -e "$socket" ] || fail 'the desktop left its socket behind'
    [ "$(wc -c < "$scratch/screen.ppm" | tr -d '[:space:]')" = 921615 ] || fail 'missing desktop frame'
    [ "$(wc -c < "$1" | tr -d '[:space:]')" = 33554432 ] || fail 'incomplete desktop disk export'
}

# Wait for the response to this input. A prompt left on screen by the previous command is stale.
wait_console() {
    deadline=$(($(date +%s) + 120))
    while [ "$(date +%s)" -lt "$deadline" ]; do
        tool console_read
        if jq -er --arg echo "$1" --arg prompt "$2" '
            [.result.structuredContent.lines[] | select(length > 0)] |
            select(last == $prompt) |
            if $echo == "" then .[]
            else (rindex($echo) // length) as $n |
                select($n < length - 1) | .[$n:][]
            end
        ' "$scratch/reply" >"$scratch/console"; then
            return
        fi
        if jq -e --arg echo "$1" '
            [.result.structuredContent.lines[] | select(length > 0)] |
            (rindex($echo) // length) as $n |
            any(.[$n:][]; startswith("Error: ")) and last == "/>"
        ' "$scratch/reply" >/dev/null; then
            fail "guest command failed: $(jq -r '.result.structuredContent.lines[]' "$scratch/reply")"
        fi
        sleep 0.1
    done
    fail "expected $1 followed by $2: $(jq -r '.result.structuredContent.lines[]' "$scratch/reply")"
}

line_in_console() {
    grep -Fqx "$1" "$scratch/console" || fail "missing '$1': $(cat "$scratch/console")"
}

# command INPUT-PROMPT TEXT NEXT-PROMPT [EXACT-OUTPUT...]
command() {
    input_prompt=$1
    input=$2
    next_prompt=$3
    shift 3
    tool console_type "$(printf '%s\n' "$input" | jq -Rsc '{text: .}')"
    expect ".result.structuredContent.queued == $((${#input} + 1))"
    wait_console "$input_prompt $input" "$next_prompt"
    for expected do
        line_in_console "$expected"
    done
    cat "$scratch/console"
}

measure_pool() {
    tool machine_pause
    expect '.result.structuredContent.paused'
    pause_clock=$(jq -er '.result.structuredContent.clocks' "$scratch/reply")
    tool memory_read '{"address":4096,"count":14}'
    expect '.result.structuredContent.values |
        .[0] == 1261581123 and .[1] == 2 and .[12] == 16777216 and
        .[10] % 4096 == 0 and .[11] % 4096 == 0 and .[10] < .[11] and .[11] < .[12]'
    pool_pages=$(jq -er '.result.structuredContent.values | (.[11] - .[10]) / 4096' "$scratch/reply")
    map_words=$(((pool_pages + 31) / 32))
    tool symbol_lookup '{"name":"page_map"}'
    map_address=$(jq -er '.result.structuredContent | select(.shim == 0 and .target > 0) | .target' "$scratch/reply")
    tool memory_read "{\"address\":$map_address,\"count\":$map_words}"
    pool_used=$(jq -r '.result.structuredContent.values[]' "$scratch/reply" |
        awk -v pages="$pool_pages" '{
            word = $1
            for (i = 0; i < 32 && n < pages; i++) {
                used += word % 2
                word = int(word / 2)
                n++
            }
        } END { if (n != pages || used == 0 || used >= pages) exit 1; print used }')
    tool machine_status
    expect ".result.structuredContent | .paused and .clocks == $pause_clock"
    tool machine_resume
    expect '.result.structuredContent.paused == false'
    printf '16 MiB %s: %s/%s pool pages allocated (%s bytes)\n' \
        "$1" "$pool_used" "$pool_pages" "$((pool_used * 4096))"
}

# Check the headers and count the assembled words other than HALT, and dispatch entries other than UNSET.
image_header() {
    od -An -tx1 -N 8 "$1" | tr -d '[:space:]'
}
[ "$(image_header "$kernel")" = 4333324e06000000 ] || fail 'the cold kernel image is not C32N v6'
[ "$(image_header "$microcode")" = 4333325503000000 ] || fail 'the microstore image is not C32U v3'
microstore=$(od -An -v -tu1 -j 8 "$microcode" | awk '
    { for (i = 1; i <= NF; i++) {
        if (byte < 32768) {
            pos = byte % 8
            if ($i != (pos == 7 ? 96 : 0)) word_set = 1
            if (pos == 7 && word_set) { count++; last = int(byte / 8); word_set = 0 }
        } else if ($i != (byte % 2 == 0 ? 0 : 16)) {
            dispatch_set = 1
        }
        if (byte >= 32768 && byte % 2 == 1 && dispatch_set) { entries++; dispatch_set = 0 }
        byte++
    } }
    END {
        if (byte != 34816) exit 1
        printf "C32N v6 boot, C32U v3: %d non-HALT microwords through 0x%03X, %d dispatch entries\n",
               count, last, entries
    }') || fail 'the native microstore image has the wrong size'
build/cons32-microasm microcode/native/stack-v6.uasm > "$scratch/stack-v6.c32u"
cmp -s "$microcode" "$scratch/stack-v6.c32u" || fail 'the native microstore differs from the packed v6 build'
printf '%s\n' "$microstore"

cp "$source_disk" "$scratch/session.img"
printf '(defun answer () 41)\n(defun late () (answer))\n' >"$scratch/before.lsp"
printf '(defun answer () 42)\n' >"$scratch/after.lsp"
"$disk_tool" "$scratch/session.img" put "$scratch/before.lsp" /LISP/BEFORE.LSP
"$disk_tool" "$scratch/session.img" put "$scratch/after.lsp" /LISP/AFTER.LSP
start_desktop "$scratch/session.img" "$scratch/saved.img"
mkfifo "$scratch/requests"
"$mcp" --attach "$socket" <"$scratch/requests" >"$scratch/replies" &
bridge_pid=$!
exec 3>"$scratch/requests"
request initialize '{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"lisp-desktop-test","version":"1"}}'
expect '.result.serverInfo.name == "cons32-live"'
printf '%s\n' '{"jsonrpc":"2.0","method":"notifications/initialized"}' >&3

wait_console '' '/>'
line_in_console 'CONS-32 kernel 2'
measure_pool shell
shell_pages=$pool_used
if [ -n "$band_disk" ]; then
    command '/>' 'run lisp --seed' 'LISP>' 'CONS-32 Lisp bootstrap REPL. Type :quit to leave.'
    command 'LISP>' ':load /LISP/PRELUDE.LSP' 'LISP>'
    command 'LISP>' ':load /LISP/CONTROL.LSP' 'LISP>'
    command 'LISP>' ':load /LISP/COMPILER.LSP' 'LISP>'
else
    command '/>' 'run lisp' 'LISP>' 'CONS-32 Lisp native REPL. Type :quit to leave.'
    if grep -q '^Lisp compiler' "$scratch/console"; then fail 'cached boot rebuilt the compiler'; fi
fi
command 'LISP>' ':compile /LISP/BEFORE.LSP' 'LISP>'
command 'LISP>' "(setq old #'answer)" 'LISP>' '#<FUNCTION>'
command 'LISP>' ':compile /LISP/AFTER.LSP' 'LISP>'
command 'LISP>' '(late)' 'LISP>' '42'
command 'LISP>' '(funcall old)' 'LISP>' '41'
measure_pool 'REPL with native code'
[ "$pool_used" -gt "$shell_pages" ] || fail 'Lisp pages are missing from the pool measurement'
command 'LISP>' '(car 5)' 'DEBUG>' 'Error: type-error: expected a cons or NIL' 'Restarts: ABORT USE-VALUE'
command 'DEBUG>' 'USE-VALUE (42)' 'LISP>' '42'
command 'LISP>' '(/ 84 0)' 'DEBUG>' 'Error: division-by-zero' 'Restarts: ABORT USE-VALUE'
command 'DEBUG>' 'USE-VALUE 2' 'LISP>' '42'

tool task_list
lisp_task=$(jq -er '.result.structuredContent.tasks[] | select(.name == "LISP") | .id' "$scratch/reply")
command 'LISP>' '(%native-divide 84 0)' 'DEBUG>' 'Error: division-by-zero' 'Restarts: ABORT USE-VALUE'
grep -Eq "^Native divide recovered in task $lisp_task at [0-9a-f]{8} \\(reason 9\\)\\.$" "$scratch/console" ||
    fail 'guarded native divide did not recover'
command 'DEBUG>' 'USE-VALUE 2' 'LISP>' '42'
tool task_list
expect ".result.structuredContent.tasks | any(.name == \"LISP\" and .id == $lisp_task)"
tool crash_report
expect '.result.structuredContent | .kernel and (.stopped | not) and .crash == null'

if [ -z "$band_disk" ]; then
    command 'LISP>' ':save LATE' 'LISP>' 'Lisp band saved: /SYS/LISP/WORLD.A generation 1'
    band_disk=$scratch/saved.img
    slot=A
    generation=1
else
    slot=B
    generation=2
    "$disk_tool" "$band_disk" get /SYS/LISP/WORLD.A "$scratch/previous"
fi
command 'LISP>' ':quit' '/>' 'exit 0'
measure_pool 'shell after Lisp exit'
[ "$pool_used" -eq "$shell_pages" ] || fail 'Lisp retained pool pages after exit'
command '/>' 'run /BIN/TST/BADPTR' '/>' 'exit -1'
tool crash_report
expect '.result.structuredContent | .kernel and (.stopped | not) and
    (.crash | .sequence == 1 and .name == "BADPTR" and .reason == 12 and
        .fault_address == 16777216 and (.backtrace[0].symbol | startswith("BADPTR+")))'
stop_desktop "$scratch/saved.img"

cp "$band_disk" "$scratch/warm.img"
"$disk_tool" "$scratch/warm.img" get "/SYS/LISP/WORLD.$slot" "$scratch/band"
[ -s "$scratch/band" ] || fail 'the exported FAT disk is missing the guest band'
"$disk_tool" "$scratch/warm.img" rename /LISP /OFFLINE
printf 'SESSION=/BIN/LISP\n' >"$scratch/boot.cfg"
"$disk_tool" "$scratch/warm.img" write "$scratch/boot.cfg" /SYS/BOOT.CFG
rm "$scratch/screen.ppm"
start_desktop "$scratch/warm.img" "$scratch/warm-out.img"
wait_console '' 'LISP>'
line_in_console "Lisp band restored: /SYS/LISP/WORLD.$slot generation $generation"
line_in_console 'CONS-32 Lisp warm REPL. Type :quit to leave.'
if grep -q '^Lisp compiler' "$scratch/console"; then fail 'warm boot attempted a rebuild'; fi
cat "$scratch/console"
if [ "$slot" = A ]; then
    command 'LISP>' '(late)' 'LISP>' '42'
    command 'LISP>' '(funcall old)' 'LISP>' '41'
else
    command 'LISP>' '(band-answer)' 'LISP>' '73'
    command 'LISP>' '(funcall *old-answer*)' 'LISP>' '42'
    command 'LISP>' '(eq (cdr *left*) *right*)' 'LISP>' 'T'
    command 'LISP>' ':save BAND-ENTRY' 'LISP>' 'Lisp band saved: /SYS/LISP/WORLD.A generation 3'
fi
measure_pool 'warm native REPL'
tool video_inspect
expect '.result.structuredContent | .width == 640 and .height == 480 and .frame > 0'
stop_desktop "$scratch/warm-out.img"
exec 3>&-
wait "$bridge_pid" || fail 'the MCP bridge did not exit cleanly'
bridge_pid=
if [ "$slot" = B ]; then
    "$disk_tool" "$scratch/warm-out.img" get /SYS/LISP/WORLD.A "$scratch/resaved"
    cmp -s "$scratch/resaved" "$scratch/previous" && fail 'warm save left the old generation'
    "$disk_tool" "$scratch/warm-out.img" get /SYS/LISP/WORLD.B "$scratch/still-current"
    cmp "$scratch/band" "$scratch/still-current"
fi
echo 'Lisp desktop: native redefinition, guarded recovery and warm disk boot passed'
