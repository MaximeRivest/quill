#!/bin/sh
# Run a Quill app while the native supervisor owns and restores the panel.

TAKEOVER_DIR=$(CDPATH='' cd -P "$(dirname "$0")" 2>/dev/null && pwd)
SUPERVISOR="$TAKEOVER_DIR/panel-supervisor"

if [ -z "$TAKEOVER_DIR" ] || [ ! -x "$SUPERVISOR" ]; then
    echo "takeover: cannot find executable panel-supervisor next to takeover.sh" >&2
    exit 127
fi

QUILL_RUNTIME_DIR=${QUILL_RUNTIME_DIR:-$TAKEOVER_DIR}
LD_LIBRARY_PATH="$QUILL_RUNTIME_DIR:/usr/lib/plugins/scenegraph${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QUILL_RUNTIME_DIR LD_LIBRARY_PATH

exec "$SUPERVISOR" takeover "$@"
