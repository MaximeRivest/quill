#!/bin/sh
# On-device acceptance suite for the quill adapter. Deploy libquill.so, the
# device_* probes, scribble, panel-supervisor, takeover.sh, panel-recover.sh,
# and this script into one directory on the tablet, then launch it DETACHED so
# a dropped SSH connection cannot interrupt cleanup:
#
#   ssh rm 'nohup sh /home/root/quill/device-suite.sh \
#       > /home/root/quill/suite.log 2>&1 &'
#
SCRIPT_DIR=$(CDPATH='' cd -P "$(dirname "$0")" 2>/dev/null && pwd)
if [ -z "$SCRIPT_DIR" ]; then
    echo "suite: cannot resolve its script directory" >&2
    exit 127
fi

DIR=${1:-$SCRIPT_DIR}
case "$DIR" in
    /*) ;;
    *) DIR=$(CDPATH='' cd -P "$DIR" 2>/dev/null && pwd) ;;
esac
if [ -z "$DIR" ] || [ ! -d "$DIR" ]; then
    echo "suite: probe directory does not exist: ${1:-$SCRIPT_DIR}" >&2
    exit 1
fi

if [ ! -x "$SCRIPT_DIR/panel-supervisor" ]; then
    echo "suite: cannot find executable panel-supervisor next to device-suite.sh" >&2
    exit 127
fi
# takeover.sh is the sole display owner. Re-exec through it unless this is the
# worker process that takeover already launched.
if [ "${QUILL_PANEL_ACTIVE:-0}" != 1 ]; then
    exec "$SCRIPT_DIR/takeover.sh" "$SCRIPT_DIR/device-suite.sh" "$DIR"
fi

case "${QUILL_PANEL_SUPERVISOR_PID:-}" in
    ''|0|*[!0-9]*) owner_matches=0 ;;
    *)
        if [ "$PPID" = "$QUILL_PANEL_SUPERVISOR_PID" ]; then
            owner_matches=1
        else
            owner_matches=0
        fi
        ;;
esac
if [ "$owner_matches" -ne 1 ]; then
    echo "suite: active native supervisor ownership could not be verified" >&2
    exit 1
fi

if ! cd "$DIR"; then
    echo "suite: cannot enter probe directory: $DIR" >&2
    exit 1
fi
DIR=$(pwd -P)

suite_status=0
LDBIND_PREFIX=${QUILL_LDBIND_PREFIX:-/tmp/quill-ldbind}
active_child=
term_attempts=${QUILL_SUITE_TERM_ATTEMPTS:-20}
term_interval=${QUILL_SUITE_TERM_INTERVAL:-0.25}
term_delay=${QUILL_SUITE_TERM_DELAY:-2}
scribble_delay=${QUILL_SUITE_SCRIBBLE_DELAY:-4}
forced_marker=${TMPDIR:-/tmp}/quill-suite-forced.$$
delivered_marker=${TMPDIR:-/tmp}/quill-suite-delivered.$$

# shellcheck disable=SC2329
child_is_live() {
    [ -n "$active_child" ] && kill -0 "$active_child" 2>/dev/null
}

wait_child() {
    wait "$active_child" 2>/dev/null
    child_status=$?
    active_child=
    return "$child_status"
}

# shellcheck disable=SC2329
stop_child() {
    requirement=${1:-optional}
    if ! child_is_live; then
        [ -z "$active_child" ] || wait_child || true
        if [ "$requirement" = required ]; then return 125; fi
        return 0
    fi
    if ! kill -TERM "$active_child" 2>/dev/null; then
        wait_child || true
        if [ "$requirement" = required ]; then return 125; fi
        return 0
    fi

    rm -f "$forced_marker"
    (
        attempt=0
        while [ "$attempt" -lt "$term_attempts" ]; do
            sleep "$term_interval"
            attempt=$((attempt + 1))
        done
        if kill -KILL "$active_child" 2>/dev/null; then
            : > "$forced_marker"
        fi
    ) &
    watchdog=$!
    wait_child
    child_status=$?
    kill "$watchdog" 2>/dev/null || true
    wait "$watchdog" 2>/dev/null || true
    if [ -e "$forced_marker" ]; then
        rm -f "$forced_marker"
        return 124
    fi
    return "$child_status"
}

# shellcheck disable=SC2329
on_signal() {
    signal_status=$1
    trap '' HUP INT TERM
    stop_child optional || true
    rm -f "$forced_marker" "$delivered_marker"
    exit "$signal_status"
}

trap 'on_signal 129' HUP
trap 'on_signal 130' INT
trap 'on_signal 143' TERM

clear_panel_locks() {
    lock_dir=${QUILL_PANEL_LOCK_DIR:-/tmp}
    rm -f "$lock_dir/epd.lock" "$lock_dir/epframebuffer.lock"
}

run_command() {
    "$@" &
    active_child=$!
    wait_child
}

run_with_term() {
    delay=$1
    shift
    "$@" &
    active_child=$!
    rm -f "$forced_marker" "$delivered_marker"
    (
        sleep "$delay"
        if ! kill -TERM "$active_child" 2>/dev/null; then
            exit 0
        fi
        : > "$delivered_marker"
        attempt=0
        while [ "$attempt" -lt "$term_attempts" ]; do
            sleep "$term_interval"
            attempt=$((attempt + 1))
        done
        if kill -KILL "$active_child" 2>/dev/null; then
            : > "$forced_marker"
        fi
    ) &
    watchdog=$!
    wait_child
    child_status=$?
    kill "$watchdog" 2>/dev/null || true
    wait "$watchdog" 2>/dev/null || true
    if [ ! -e "$delivered_marker" ]; then
        rm -f "$forced_marker" "$delivered_marker"
        return 125
    fi
    if [ -e "$forced_marker" ]; then
        rm -f "$forced_marker" "$delivered_marker"
        return 124
    fi
    rm -f "$delivered_marker"
    return "$child_status"
}

record_status() {
    label=$1
    code=$2
    echo "${label}_code=$code"
    if [ "$code" -ne 0 ]; then suite_status=1; fi
}

export LD_LIBRARY_PATH="$DIR:/usr/lib/plugins/scenegraph"

echo "=== acceptance probe ==="
run_command ./device_acceptance_probe
record_status acceptance $?
clear_panel_locks

echo "=== term probe: SIGTERM 2s after init ==="
run_with_term "$term_delay" ./device_term_probe
record_status term $?
clear_panel_locks

echo "=== scribble: SIGTERM 4s after start ==="
run_with_term "$scribble_delay" ./scribble
record_status scribble $?
clear_panel_locks

echo "=== dynamic-linker binding evidence ==="
rm -f "$LDBIND_PREFIX".*
run_command env LD_DEBUG=bindings LD_DEBUG_OUTPUT="$LDBIND_PREFIX" ./device_init_probe >/dev/null 2>&1
record_status ldprobe $?
echo "--- C1 bindings resolved to libquill:"
c1_bindings=$(grep -h -E "_ZN6QImageC1EPhiiiNS_6FormatEPFvPvES2_|_ZN6QImageC1EPhiixNS_6FormatEPFvPvES2_" "$LDBIND_PREFIX".* 2>/dev/null | grep libquill | head -n 4)
if [ -n "$c1_bindings" ]; then
    printf '%s\n' "$c1_bindings"
else
    echo "suite: no C1 binding to libquill observed" >&2
    suite_status=1
fi
echo "--- C2 bindings resolved to libquill:"
c2_bindings=$(grep -h -E "_ZN6QImageC2EPhiiiNS_6FormatEPFvPvES2_|_ZN6QImageC2EPhiixNS_6FormatEPFvPvES2_" "$LDBIND_PREFIX".* 2>/dev/null | grep libquill | head -n 4)
if [ -n "$c2_bindings" ]; then
    printf '%s\n' "$c2_bindings"
else
    echo "(not exercised by this Qt build)"
fi
rm -f "$LDBIND_PREFIX".*

echo "=== suite complete ==="
exit "$suite_status"
