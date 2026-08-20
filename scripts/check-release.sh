#!/bin/sh
set -eu
cd "$(dirname "$0")/.."

fail() { echo "release check: $*" >&2; exit 1; }
warn() { echo "release check: warning: $*" >&2; }

strict=${QUILL_RELEASE_STRICT:-0}
case "$strict" in
    0|1) ;;
    *) fail "QUILL_RELEASE_STRICT must be 0 or 1" ;;
esac

[ -f LICENSE ] || fail "LICENSE is missing"
[ ! -e src/epfb.cpp ] || fail "prohibited historical implementation is present"
[ ! -e src/epframebuffer.h ] || fail "prohibited historical header is present"
if git ls-files | grep -Eq '(^|/)libqsgepaper\.so([.]|$)'; then
    fail "a proprietary vendor library is tracked"
fi

if [ "$strict" -eq 1 ] &&
   [ -n "$(git status --porcelain --untracked-files=all)" ]; then
    fail "strict release checks require a clean worktree"
fi

if [ -f build/libquill.so ]; then
    required='quill_init quill_width quill_height quill_stride quill_format quill_buffer quill_get_surface quill_supports_color quill_swap_ex quill_swap quill_swap_mono_fast quill_swap_mono_quality quill_swap_color quill_swap_color_full quill_process_events'
    exports=$(nm -D --defined-only build/libquill.so)
    for symbol in $required; do
        printf '%s\n' "$exports" | grep -Eq "[[:space:]]${symbol}$" || \
            fail "missing export $symbol"
    done
    for constructor in C1 C2; do
        printf '%s\n' "$exports" | grep -Eq \
            "_ZN6QImage${constructor}EPhiiiNS_6FormatEPFvPvES2_$|_ZN6QImage${constructor}EPhiixNS_6FormatEPFvPvES2_$" || \
            fail "missing QImage $constructor constructor interposition export"
    done
elif [ "$strict" -eq 1 ]; then
    fail "build/libquill.so is required for a strict release check"
else
    warn "build/libquill.so is absent; binary ABI checks were skipped"
fi

git diff --check HEAD --
echo "release checks passed"
