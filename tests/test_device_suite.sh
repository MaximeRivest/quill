#!/bin/sh
set -eu

cd "$(dirname "$0")/.."
SUPERVISOR=${PANEL_SUPERVISOR_BIN:-build/tests/panel-supervisor}
case "$SUPERVISOR" in
    /*) ;;
    *) SUPERVISOR="$(pwd -P)/$SUPERVISOR" ;;
esac

TEST_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/quill-suite-native.XXXXXX")
cleanup() {
    case "$TEST_ROOT" in
        "${TMPDIR:-/tmp}"/quill-suite-native.*) rm -rf "$TEST_ROOT" ;;
    esac
}
trap cleanup EXIT HUP INT TERM

fail() { echo "device-suite test: $*" >&2; exit 1; }
assert_contains() { grep -F "$2" "$1" >/dev/null || fail "$3"; }

DEPLOY="$TEST_ROOT/deploy"
mkdir -p "$DEPLOY"
cp "$SUPERVISOR" "$DEPLOY/panel-supervisor"
cp scripts/takeover.sh scripts/panel-recover.sh scripts/device-suite.sh "$DEPLOY/"
chmod +x "$DEPLOY"/*

cat > "$DEPLOY/systemctl" <<'MOCK_SYSTEMCTL'
#!/bin/sh
case "$1" in
    is-active) cat "$QUILL_TEST_SERVICE"; [ "$(cat "$QUILL_TEST_SERVICE")" = active ] ;;
    stop) printf 'inactive\n' > "$QUILL_TEST_SERVICE" ;;
    reset-failed) ;;
    start) printf 'active\n' > "$QUILL_TEST_SERVICE" ;;
    *) exit 2 ;;
esac
MOCK_SYSTEMCTL

cat > "$DEPLOY/device_acceptance_probe" <<'ACCEPTANCE'
#!/bin/sh
[ ! -e "$QUILL_TEST_CASE/fail-acceptance" ]
ACCEPTANCE

cat > "$DEPLOY/device_term_probe" <<'TERM_PROBE'
#!/bin/sh
[ ! -e "$QUILL_TEST_CASE/early-term" ] || exit 0
trap 'exit 0' TERM
while :; do :; done
TERM_PROBE

cat > "$DEPLOY/scribble" <<'SCRIBBLE'
#!/bin/sh
if [ -e "$QUILL_TEST_CASE/stubborn-scribble" ]; then
    trap '' TERM
else
    trap 'exit 0' TERM
fi
while :; do :; done
SCRIBBLE

cat > "$DEPLOY/device_init_probe" <<'INIT_PROBE'
#!/bin/sh
printf '%s\n' 'binding _ZN6QImageC1EPhiiiNS_6FormatEPFvPvES2_ to libquill' \
    > "${LD_DEBUG_OUTPUT}.fixture"
exit 0
INIT_PROBE
chmod +x "$DEPLOY"/*

run_case() {
    name=$1
    CASE_DIR="$TEST_ROOT/$name"
    mkdir -p "$CASE_DIR/locks"
    SERVICE="$CASE_DIR/service"
    LOG="$CASE_DIR/suite.log"
    printf 'active\n' > "$SERVICE"
    : > "$CASE_DIR/wake-lock"
    : > "$CASE_DIR/wake-unlock"
    export QUILL_TEST_CASE="$CASE_DIR"
    export QUILL_TEST_SERVICE="$SERVICE"
    export QUILL_PANEL_SYSTEMCTL="$DEPLOY/systemctl"
    export QUILL_PANEL_STATE_FILE="$CASE_DIR/owner"
    export QUILL_PANEL_LOCK_DIR="$CASE_DIR/locks"
    export QUILL_PANEL_WAKE_LOCK="$CASE_DIR/wake-lock"
    export QUILL_PANEL_WAKE_UNLOCK="$CASE_DIR/wake-unlock"
    export QUILL_PANEL_START_DELAY_MS=0
    export QUILL_PANEL_TERM_TIMEOUT_MS=100
    export QUILL_SUITE_TERM_DELAY=1
    export QUILL_SUITE_SCRIBBLE_DELAY=1
    export QUILL_SUITE_TERM_ATTEMPTS=2
    export QUILL_SUITE_TERM_INTERVAL=0.01
    export QUILL_LDBIND_PREFIX="$CASE_DIR/ldbind"
}

run_suite() {
    set +e
    "$DEPLOY/device-suite.sh" "$DEPLOY" > "$LOG" 2>&1
    SUITE_STATUS=$?
    set -e
    [ "$(cat "$SERVICE")" = active ] || fail "suite did not restore xochitl"
    [ ! -e "$CASE_DIR/owner" ] || fail "suite retained panel ownership"
}

run_case green
run_suite
if [ "$SUITE_STATUS" -ne 0 ]; then
    sed -n '1,160p' "$LOG" >&2
    fail "green suite returned $SUITE_STATUS"
fi
assert_contains "$LOG" acceptance_code=0 "acceptance did not pass"
assert_contains "$LOG" term_code=0 "termination probe did not pass"
assert_contains "$LOG" scribble_code=0 "scribble did not pass"
assert_contains "$LOG" ldprobe_code=0 "linker probe did not pass"

run_case early
: > "$CASE_DIR/early-term"
run_suite
[ "$SUITE_STATUS" -eq 1 ] || fail "early-exit suite returned $SUITE_STATUS"
assert_contains "$LOG" term_code=125 "early exit was not detected"

run_case stubborn
: > "$CASE_DIR/stubborn-scribble"
run_suite
[ "$SUITE_STATUS" -eq 1 ] || fail "stubborn suite returned $SUITE_STATUS"
assert_contains "$LOG" scribble_code=124 "stubborn child was not bounded"

printf 'device-suite tests passed\n'
