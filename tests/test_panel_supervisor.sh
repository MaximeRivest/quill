#!/bin/sh
set -eu

cd "$(dirname "$0")/.."
SUPERVISOR=${PANEL_SUPERVISOR_BIN:-build/tests/panel-supervisor}
case "$SUPERVISOR" in
    /*) ;;
    *) SUPERVISOR="$(pwd -P)/$SUPERVISOR" ;;
esac
[ -x "$SUPERVISOR" ] || { echo "panel test: missing $SUPERVISOR" >&2; exit 1; }

TEST_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/quill-panel-native.XXXXXX")
cleanup() {
    trap '' HUP INT TERM
    case "$TEST_ROOT" in
        "${TMPDIR:-/tmp}"/quill-panel-native.*) rm -rf "$TEST_ROOT" ;;
    esac
}
trap cleanup EXIT HUP INT TERM

fail() { echo "panel test: $*" >&2; exit 1; }
assert_eq() { [ "$1" = "$2" ] || fail "$3 (got '$1', expected '$2')"; }
assert_absent() { [ ! -e "$1" ] || fail "$2"; }
assert_contains() { grep -F "$2" "$1" >/dev/null || fail "$3"; }
assert_lacks() { ! grep -F "$2" "$1" >/dev/null || fail "$3"; }

FIXTURES="$TEST_ROOT/fixtures"
mkdir -p "$FIXTURES"

cat > "$FIXTURES/systemctl" <<'MOCK_SYSTEMCTL'
#!/bin/sh
verb=$1
printf '%s\n' "$verb" >> "$QUILL_TEST_EVENTS"
case "$verb" in
    is-active)
        if [ -e "$QUILL_TEST_CASE/is-active-killed" ]; then
            printf 'active\n'
            kill -KILL "$$"
        fi
        state=$(cat "$QUILL_TEST_SERVICE_STATE")
        printf '%s\n' "$state"
        [ "$state" = active ]
        ;;
    stop)
        if [ -e "$QUILL_TEST_CASE/stop-block" ]; then
            : > "$QUILL_TEST_CASE/stop-entered"
            while [ -e "$QUILL_TEST_CASE/stop-block" ]; do sleep 0.01; done
        fi
        : > "$QUILL_TEST_CASE/stop-completed"
        [ -e "$QUILL_TEST_CASE/stop-unchanged" ] || printf 'inactive\n' > "$QUILL_TEST_SERVICE_STATE"
        [ ! -e "$QUILL_TEST_CASE/stop-fail" ]
        ;;
    reset-failed) ;;
    start)
        if [ -e "$QUILL_TEST_CASE/start-block" ]; then
            : > "$QUILL_TEST_CASE/start-entered"
            while [ -e "$QUILL_TEST_CASE/start-block" ]; do sleep 0.01; done
        fi
        [ ! -e "$QUILL_TEST_CASE/start-fail" ] || exit 1
        printf 'active\n' > "$QUILL_TEST_SERVICE_STATE"
        ;;
    *) exit 2 ;;
esac
MOCK_SYSTEMCTL

cat > "$FIXTURES/exit-app" <<'EXIT_APP'
#!/bin/sh
exit "${1:-0}"
EXIT_APP

cat > "$FIXTURES/hold-app" <<'HOLD_APP'
#!/bin/sh
printf '%s\n' "$$" > "$QUILL_TEST_READY"
trap 'exit 0' HUP INT TERM
while :; do sleep 1; done
HOLD_APP

cat > "$FIXTURES/descendants" <<'DESCENDANTS'
#!/bin/sh
(
    trap '' TERM
    while :; do sleep 1; done
) &
printf '%s\n' "$!" > "$QUILL_TEST_READY"
exit 0
DESCENDANTS
cat > "$FIXTURES/short-descendant" <<'SHORT_DESCENDANT'
#!/bin/sh
(exit 0) &
exit 0
SHORT_DESCENDANT
chmod +x "$FIXTURES/systemctl" "$FIXTURES/exit-app" \
    "$FIXTURES/hold-app" "$FIXTURES/descendants" "$FIXTURES/short-descendant"

new_case() {
    name=$1
    original=$2
    CASE_DIR="$TEST_ROOT/$name"
    mkdir -p "$CASE_DIR/locks"
    SERVICE_STATE="$CASE_DIR/service-state"
    EVENTS="$CASE_DIR/events"
    STATE_FILE="$CASE_DIR/owner"
    STATE_TEMP="$STATE_FILE.tmp"
    READY_FILE="$CASE_DIR/ready"
    WAKE_LOCK="$CASE_DIR/wake-lock"
    WAKE_UNLOCK="$CASE_DIR/wake-unlock"
    printf '%s\n' "$original" > "$SERVICE_STATE"
    : > "$EVENTS"
    : > "$WAKE_LOCK"
    : > "$WAKE_UNLOCK"
    : > "$CASE_DIR/locks/epd.lock"
    : > "$CASE_DIR/locks/epframebuffer.lock"
    export QUILL_TEST_CASE="$CASE_DIR"
    export QUILL_TEST_SERVICE_STATE="$SERVICE_STATE"
    export QUILL_TEST_EVENTS="$EVENTS"
    export QUILL_TEST_READY="$READY_FILE"
    export QUILL_PANEL_SYSTEMCTL="$FIXTURES/systemctl"
    export QUILL_PANEL_STATE_FILE="$STATE_FILE"
    export QUILL_PANEL_LOCK_DIR="$CASE_DIR/locks"
    export QUILL_PANEL_WAKE_LOCK="$WAKE_LOCK"
    export QUILL_PANEL_WAKE_UNLOCK="$WAKE_UNLOCK"
    export QUILL_PANEL_START_DELAY_MS=0
    export QUILL_PANEL_TERM_TIMEOUT_MS=100
}

run_status() {
    set +e
    "$@"
    RUN_STATUS=$?
    set -e
}

wait_for() {
    description=$1
    shift
    attempt=0
    until "$@"; do
        attempt=$((attempt + 1))
        [ "$attempt" -lt 300 ] || fail "timed out waiting for $description"
        sleep 0.01
    done
}

file_ready() { [ -s "$1" ]; }
file_exists() { [ -e "$1" ]; }
record_running() { grep -F '|running|' "$1" >/dev/null 2>&1; }
cleanup_paused() {
    pid=$1
    grep -Fx start "$EVENTS" >/dev/null 2>&1 &&
        [ "$(cat "$SERVICE_STATE")" = active ] &&
        [ ! -e "$STATE_FILE" ] &&
        kill -0 "$pid" 2>/dev/null
}
process_stopped() {
    pid=$1
    if ! kill -0 "$pid" 2>/dev/null; then return 0; fi
    [ -r "/proc/$pid/stat" ] || return 1
    state=$(sed -n 's/^[^)]*) \([^ ]\).*/\1/p' "/proc/$pid/stat")
    [ "$state" = Z ] || [ "$state" = X ] || [ "$state" = x ]
}
process_group_live() { kill -0 "-$1" 2>/dev/null; }

test_service_matrix() {
    new_case active-matrix active
    run_status "$SUPERVISOR" takeover "$FIXTURES/exit-app" 7
    assert_eq "$RUN_STATUS" 7 "app status was not preserved"
    assert_eq "$(cat "$SERVICE_STATE")" active "active xochitl was not restored"
    assert_contains "$EVENTS" stop "active xochitl was not stopped"
    assert_contains "$EVENTS" start "active xochitl was not restarted"
    assert_absent "$STATE_FILE" "successful takeover retained ownership"
    assert_absent "$CASE_DIR/locks/epd.lock" "vendor lock was not cleared"
    assert_contains "$WAKE_UNLOCK" quill-panel-supervisor "wakelock was not released"

    for original in inactive failed; do
        new_case "${original}-matrix" "$original"
        run_status "$SUPERVISOR" takeover "$FIXTURES/exit-app" 0
        assert_eq "$RUN_STATUS" 0 "$original takeover failed"
        assert_eq "$(cat "$SERVICE_STATE")" "$original" "$original state changed"
        assert_lacks "$EVENTS" stop "$original xochitl was stopped"
        assert_lacks "$EVENTS" start "$original xochitl was started"
        assert_absent "$STATE_FILE" "$original takeover retained ownership"
    done
}

test_acquisition_failures() {
    new_case killed-query active
    : > "$CASE_DIR/is-active-killed"
    run_status "$SUPERVISOR" takeover "$FIXTURES/hold-app"
    assert_eq "$RUN_STATUS" 1 "failed is-active output was trusted"
    assert_absent "$READY_FILE" "app launched after failed service query"
    assert_absent "$STATE_FILE" "failed service query retained ownership"

    new_case unknown-state unknown
    run_status "$SUPERVISOR" takeover "$FIXTURES/hold-app"
    assert_eq "$RUN_STATUS" 1 "unknown service state was accepted"
    assert_absent "$READY_FILE" "app launched with unknown service state"
    assert_absent "$STATE_FILE" "side-effect-free refusal retained ownership"

    new_case failed-stop-unchanged active
    : > "$CASE_DIR/stop-fail"
    : > "$CASE_DIR/stop-unchanged"
    run_status "$SUPERVISOR" takeover "$FIXTURES/hold-app"
    assert_eq "$RUN_STATUS" 1 "failed stop was accepted"
    assert_eq "$(cat "$SERVICE_STATE")" active "unchanged stop altered state"
    assert_absent "$READY_FILE" "app launched after failed stop"
    assert_absent "$STATE_FILE" "failed unchanged stop retained ownership"

    new_case failed-stop-transition active
    : > "$CASE_DIR/stop-fail"
    run_status "$SUPERVISOR" takeover "$FIXTURES/hold-app"
    assert_eq "$RUN_STATUS" 1 "failed transitioning stop was accepted"
    assert_eq "$(cat "$SERVICE_STATE")" active "transitioning stop was not restored"
    assert_contains "$EVENTS" start "transitioning stop did not create restore intent"
    assert_absent "$READY_FILE" "app launched after failed transitioning stop"

    new_case signalled-stop active
    : > "$CASE_DIR/stop-block"
    "$SUPERVISOR" takeover "$FIXTURES/hold-app" &
    owner=$!
    wait_for stop-started file_exists "$CASE_DIR/stop-entered"
    kill -TERM "$owner"
    rm "$CASE_DIR/stop-block"
    set +e
    wait "$owner"
    owner_status=$?
    set -e
    assert_eq "$owner_status" 143 "stop-phase TERM was swallowed"
    assert_eq "$(cat "$SERVICE_STATE")" active "stop-phase signal left xochitl stopped"
    assert_absent "$READY_FILE" "app launched after stop-phase signal"
    assert_absent "$STATE_FILE" "stop-phase signal retained ownership"

    if [ "$(uname -s)" = Linux ]; then
        new_case foreground-int active
        : > "$CASE_DIR/stop-block"
        setsid "$SUPERVISOR" takeover "$FIXTURES/hold-app" &
        owner=$!
        wait_for foreground-stop file_exists "$CASE_DIR/stop-entered"
        kill -INT "-$owner"
        rm "$CASE_DIR/stop-block"
        set +e
        wait "$owner"
        owner_status=$?
        set -e
        assert_eq "$owner_status" 130 "foreground SIGINT status changed"
        file_exists "$CASE_DIR/stop-completed" || \
            fail "foreground SIGINT cancelled the systemctl critical section"
        assert_eq "$(cat "$SERVICE_STATE")" active "foreground SIGINT left xochitl stopped"
        assert_absent "$STATE_FILE" "foreground SIGINT retained ownership"
    fi
}

test_launch_handshake_failures() {
    new_case stopped-before-ready active
    export QUILL_PANEL_TEST_STOP_BEFORE_READY=1
    run_status "$SUPERVISOR" takeover "$FIXTURES/exit-app" 0
    unset QUILL_PANEL_TEST_STOP_BEFORE_READY
    assert_eq "$RUN_STATUS" 125 "stopped pre-exec child was not bounded"
    assert_eq "$(cat "$SERVICE_STATE")" active "pre-exec timeout did not restore xochitl"
    assert_absent "$STATE_FILE" "pre-exec timeout retained ownership"

    new_case exit-after-ready active
    export QUILL_PANEL_TEST_EXIT_AFTER_READY=1
    run_status "$SUPERVISOR" takeover "$FIXTURES/exit-app" 0
    unset QUILL_PANEL_TEST_EXIT_AFTER_READY
    assert_eq "$RUN_STATUS" 125 "release-pipe child loss was not reported"
    assert_eq "$(cat "$SERVICE_STATE")" active "release-pipe loss did not restore xochitl"
    assert_absent "$STATE_FILE" "release-pipe loss retained ownership"
}

test_concurrency_and_signals() {
    for signal_name in HUP INT TERM; do
        case "$signal_name" in
            HUP) expected=129 ;;
            INT) expected=130 ;;
            TERM) expected=143 ;;
        esac
        new_case "signal-$signal_name" active
        "$SUPERVISOR" takeover "$FIXTURES/hold-app" &
        owner=$!
        wait_for app-ready file_ready "$READY_FILE"
        wait_for running-record record_running "$STATE_FILE"
        event_count=$(wc -l < "$EVENTS" | tr -d ' ')
        run_status "$SUPERVISOR" takeover "$FIXTURES/exit-app" 0
        assert_eq "$RUN_STATUS" 1 "concurrent takeover succeeded"
        assert_eq "$(wc -l < "$EVENTS" | tr -d ' ')" "$event_count" \
            "contender touched xochitl"
        kill -"$signal_name" "$owner"
        set +e
        wait "$owner"
        owner_status=$?
        set -e
        assert_eq "$owner_status" "$expected" "$signal_name exit status changed"
        assert_eq "$(cat "$SERVICE_STATE")" active "$signal_name did not restore xochitl"
        assert_absent "$STATE_FILE" "$signal_name retained ownership"
    done
}

test_restore_failure_and_recovery() {
    new_case restore-failure active
    : > "$CASE_DIR/start-fail"
    run_status "$SUPERVISOR" takeover "$FIXTURES/exit-app" 0
    assert_eq "$RUN_STATUS" 1 "restore failure reported success"
    [ -f "$STATE_FILE" ] || fail "restore failure discarded durable ownership"
    assert_eq "$(cat "$SERVICE_STATE")" inactive "failed start unexpectedly restored service"

    event_count=$(wc -l < "$EVENTS" | tr -d ' ')
    run_status "$SUPERVISOR" takeover "$FIXTURES/exit-app" 0
    assert_eq "$RUN_STATUS" 1 "normal takeover reclaimed stale state"
    assert_eq "$(wc -l < "$EVENTS" | tr -d ' ')" "$event_count" \
        "normal takeover touched stale state"

    rm "$CASE_DIR/start-fail"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 0 "explicit recovery failed"
    assert_eq "$(cat "$SERVICE_STATE")" active "recovery did not restore xochitl"
    assert_absent "$STATE_FILE" "recovery retained stale ownership"

    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 0 "recovery without ownership was not a no-op"
}

test_signal_during_restore() {
    new_case restore-signal active
    : > "$CASE_DIR/start-block"
    "$SUPERVISOR" takeover "$FIXTURES/exit-app" 0 &
    owner=$!
    wait_for restore-started file_exists "$CASE_DIR/start-entered"
    kill -HUP "$owner"
    rm "$CASE_DIR/start-block"
    set +e
    wait "$owner"
    owner_status=$?
    set -e
    assert_eq "$owner_status" 129 "restore-phase HUP was swallowed"
    assert_eq "$(cat "$SERVICE_STATE")" active "restore-phase signal left xochitl stopped"
    assert_absent "$STATE_FILE" "restore-phase signal retained ownership"
}

test_recovery_refusals_and_locking() {
    new_case empty-legacy-directory active
    mkdir "$STATE_FILE"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 0 "empty legacy ownership directory was not migrated"
    assert_absent "$STATE_FILE" "empty legacy ownership directory remains"
    assert_eq "$(wc -l < "$EVENTS" | tr -d ' ')" 0 \
        "legacy ownership migration touched xochitl"

    new_case nonempty-legacy-directory active
    mkdir "$STATE_FILE"
    printf 'legacy evidence\n' > "$STATE_FILE/state"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 1 "nonempty legacy ownership directory was discarded"
    [ -f "$STATE_FILE/state" ] || fail "legacy ownership evidence was removed"
    assert_eq "$(wc -l < "$EVENTS" | tr -d ' ')" 0 \
        "nonempty legacy ownership recovery touched xochitl"

    new_case corrupt-recovery active
    printf 'corrupt\n' > "$STATE_FILE"
    printf 'partial record\n' > "$STATE_TEMP"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 1 "corrupt recovery was accepted"
    [ -f "$STATE_FILE" ] || fail "corrupt recovery discarded evidence"
    assert_absent "$STATE_TEMP" "corrupt recovery retained known temporary state"
    assert_eq "$(wc -l < "$EVENTS" | tr -d ' ')" 0 "corrupt recovery touched xochitl"

    new_case ambiguous-recovery active
    printf '2|2147483647|starting|active|0|0\n' > "$STATE_FILE"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 1 "ambiguous launch was recovered"
    assert_eq "$(wc -l < "$EVENTS" | tr -d ' ')" 0 "ambiguous recovery touched xochitl"

    new_case claimed-recovery active
    printf '2|2147483647|claimed|unknown|0|0\n' > "$STATE_FILE"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 0 "side-effect-free claimed state was not discarded"
    assert_eq "$(wc -l < "$EVENTS" | tr -d ' ')" 0 "claimed recovery touched xochitl"

    new_case known-temp-recovery active
    printf '2|2147483647|claimed|unknown|0|0\n' > "$STATE_FILE"
    printf 'partial record\n' > "$STATE_TEMP"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 0 "known temporary state was not cleaned"
    assert_absent "$STATE_FILE" "known temporary state retained ownership"
    assert_absent "$STATE_TEMP" "known temporary state residue remains"
    assert_eq "$(wc -l < "$EVENTS" | tr -d ' ')" 0 \
        "known temporary cleanup touched xochitl"

    new_case orphan-temp-recovery active
    printf 'partial record\n' > "$STATE_TEMP"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 0 "orphan temporary state was not cleaned"
    assert_absent "$STATE_FILE" "orphan temporary cleanup created ownership"
    assert_absent "$STATE_TEMP" "orphan temporary state remains"
    assert_eq "$(wc -l < "$EVENTS" | tr -d ' ')" 0 \
        "orphan temporary cleanup touched xochitl"

    new_case unrelated-sibling-recovery active
    printf '2|2147483647|claimed|unknown|0|0\n' > "$STATE_FILE"
    printf 'unrelated\n' > "$STATE_FILE.tmp.12345"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 0 "unrelated sibling blocked recovery"
    assert_absent "$STATE_FILE" "unrelated sibling recovery retained ownership"
    [ -f "$STATE_FILE.tmp.12345" ] || fail "recovery removed an unrelated sibling"
    assert_eq "$(wc -l < "$EVENTS" | tr -d ' ')" 0 \
        "unrelated sibling recovery touched xochitl"

    new_case acquiring-recovery active
    printf '2|2147483647|acquiring|active|1|0\n' > "$STATE_FILE"
    printf 'inactive\n' > "$SERVICE_STATE"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 0 "typed acquiring state was not replayed"
    assert_eq "$(cat "$SERVICE_STATE")" active "acquiring recovery did not restore xochitl"
    assert_contains "$WAKE_UNLOCK" quill-panel-supervisor \
        "acquiring recovery did not release its recorded wakelock"

    new_case acquiring-active-recovery active
    printf '2|2147483647|acquiring|active|0|0\n' > "$STATE_FILE"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 0 "active acquiring state was not replayed"
    assert_contains "$EVENTS" start "ambiguous stop transaction was not superseded"

    new_case serialized-recovery active
    printf '2|2147483647|ready|active|0|0\n' > "$STATE_FILE"
    printf 'inactive\n' > "$SERVICE_STATE"
    : > "$CASE_DIR/start-block"
    "$SUPERVISOR" recover &
    recovery=$!
    wait_for recovery-started file_exists "$CASE_DIR/start-entered"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 1 "concurrent recovery acquired the kernel lock"
    rm "$CASE_DIR/start-block"
    wait "$recovery"
    assert_absent "$STATE_FILE" "serialized recovery retained ownership"

    new_case interrupted-retirement active
    printf '2|2147483647|ready|active|0|0\n' > "$STATE_FILE"
    printf 'inactive\n' > "$SERVICE_STATE"
    export QUILL_PANEL_TEST_STOP_AFTER_STATE_UNLINK=1
    "$SUPERVISOR" recover &
    recovery=$!
    wait_for interrupted-retirement cleanup_paused "$recovery"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 1 "concurrent recovery bypassed the kernel guard"
    kill -KILL "$recovery"
    set +e
    wait "$recovery"
    set -e
    unset QUILL_PANEL_TEST_STOP_AFTER_STATE_UNLINK
    event_count=$(wc -l < "$EVENTS" | tr -d ' ')
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 0 "interrupted retirement required filesystem repair"
    assert_absent "$STATE_FILE" "interrupted retirement recreated ownership"
    assert_absent "$STATE_TEMP" "interrupted retirement retained temporary state"
    assert_eq "$(wc -l < "$EVENTS" | tr -d ' ')" "$event_count" \
        "post-interruption recovery touched restored display state"
    run_status "$SUPERVISOR" takeover "$FIXTURES/exit-app" 0
    assert_eq "$RUN_STATUS" 0 "takeover failed after interrupted retirement"

    if [ "$(uname -s)" = Linux ]; then
        new_case truncated-proc active
        setsid sh -c 'while :; do sleep 1; done' &
        group=$!
        wait_for process-group-live process_group_live "$group"
        fake_proc="$CASE_DIR/proc"
        mkdir -p "$fake_proc/$group"
        printf '%s (x) Z 1 %s' "$group" "$group" > "$fake_proc/$group/stat"
        printf '2|2147483647|running|active|0|%s\n' "$group" > "$STATE_FILE"
        export QUILL_PANEL_PROC_ROOT="$fake_proc"
        run_status "$SUPERVISOR" recover
        unset QUILL_PANEL_PROC_ROOT
        assert_eq "$RUN_STATUS" 1 "truncated proc stat made a live group recoverable"
        kill -TERM "-$group" 2>/dev/null || true
        wait "$group" 2>/dev/null || true
    fi
}

test_sigkill_and_descendants() {
    new_case sigkill active
    "$SUPERVISOR" takeover "$FIXTURES/hold-app" &
    owner=$!
    wait_for app-ready file_ready "$READY_FILE"
    wait_for running-record record_running "$STATE_FILE"
    app=$(cat "$READY_FILE")
    event_count=$(wc -l < "$EVENTS" | tr -d ' ')
    kill -KILL "$owner"
    set +e
    wait "$owner"
    set -e
    run_status "$SUPERVISOR" takeover "$FIXTURES/exit-app" 0
    assert_eq "$RUN_STATUS" 1 "normal takeover reclaimed SIGKILL state"
    assert_eq "$(wc -l < "$EVENTS" | tr -d ' ')" "$event_count" \
        "SIGKILL contender touched xochitl"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 1 "recovery ignored the live recorded group"
    kill -0 "$app" 2>/dev/null || fail "recovery signalled the stale group"
    kill -TERM "$app" 2>/dev/null || true
    wait_for orphan-stopped process_stopped "$app"
    run_status "$SUPERVISOR" recover
    assert_eq "$RUN_STATUS" 0 "recovery rejected a zombie-only recorded group"
    assert_eq "$(cat "$SERVICE_STATE")" active "SIGKILL recovery did not restore xochitl"
    assert_absent "$STATE_FILE" "SIGKILL recovery retained ownership"

    new_case descendants active
    run_status "$SUPERVISOR" takeover "$FIXTURES/descendants"
    assert_eq "$RUN_STATUS" 124 "stubborn descendant did not report forced cleanup"
    assert_eq "$(cat "$SERVICE_STATE")" active "descendant cleanup restored too early"
    assert_absent "$STATE_FILE" "descendant cleanup retained ownership"

    if [ "$(uname -s)" = Linux ]; then
        new_case short-descendant active
        run_status "$SUPERVISOR" takeover "$FIXTURES/short-descendant"
        assert_eq "$RUN_STATUS" 0 "short adopted descendant was not reaped"
        assert_absent "$STATE_FILE" "short adopted descendant retained ownership"
    fi
}

test_service_matrix
test_acquisition_failures
test_launch_handshake_failures
test_concurrency_and_signals
test_restore_failure_and_recovery
test_signal_during_restore
test_recovery_refusals_and_locking
test_sigkill_and_descendants

printf 'panel-supervisor tests passed\n'
