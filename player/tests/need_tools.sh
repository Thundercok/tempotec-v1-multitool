# shellcheck shell=sh
# Sourced by the run_*.sh checks: stops with the missing tool's name instead
# of a bare "exit 127" (lame's error went to /dev/null).
need_tools() {
    missing=
    for t in "$@"; do
        command -v "$t" >/dev/null 2>&1 || missing="$missing $t"
    done
    if [ -n "$missing" ]; then
        echo "$(basename "$0"): missing tools:$missing" >&2
        echo "  Debian/Ubuntu: sudo apt-get install ffmpeg lame python3" >&2
        echo "  macOS:         brew install ffmpeg lame python3" >&2
        exit 2
    fi
}
