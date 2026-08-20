#!/bin/sh
# Explicitly recover a stale native panel-supervisor session.

RECOVER_DIR=$(CDPATH='' cd -P "$(dirname "$0")" 2>/dev/null && pwd)
SUPERVISOR="$RECOVER_DIR/panel-supervisor"

if [ -z "$RECOVER_DIR" ] || [ ! -x "$SUPERVISOR" ]; then
    echo "panel-recover: cannot find executable panel-supervisor next to panel-recover.sh" >&2
    exit 127
fi

exec "$SUPERVISOR" recover "$@"
