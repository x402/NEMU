#!/bin/bash
set -e

SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
NEMU_HOME=${NEMU_HOME:-$(cd "$SCRIPT_DIR/../.." && pwd)}
NEMU_BIN="$NEMU_HOME/build/riscv64-nemu-interpreter"

show_list() {
    echo "================================================================================"
    echo "                    Smmtt Extension Test Suite - Modules List"
    echo "================================================================================"
    printf " %-14s | %-26s | %-33s\n" "Module ID" "Source File" "Description"
    echo "---------------+----------------------------+-----------------------------------"
    for f in "$SCRIPT_DIR"/tests/test_*.c; do
        if [ -f "$f" ]; then
            filename=$(basename "$f")
            mod_id=$(echo "$filename" | sed -E 's/test_([^.]+)\.c/\1/')
            # Extract description from head comments (e.g. "// Description: ...")
            desc=$(grep -E '^//[[:space:]]*Description:[[:space:]]*' "$f" | sed -E 's/^\/\/[[:space:]]*Description:[[:space:]]*//' | head -n 1)
            if [ -z "$desc" ]; then
                desc="No description provided"
            fi
            printf " %-14s | %-26s | %-33s\n" "$mod_id" "tests/$filename" "$desc"
        fi
    done
    echo "================================================================================"
    echo "Usage:"
    echo "  $0 <Module ID>     (e.g., $0 mpt_perm)"
    echo "  $0 all             (Runs all test modules linked together)"
    echo "  $0 -l / --list     (Display this module list)"
    exit 0
}

if [ $# -ne 1 ]; then
    show_list
fi

ARG=$(echo "$1" | tr '[:upper:]' '[:lower:]')

if [ "$ARG" = "-l" ] || [ "$ARG" = "--list" ]; then
    show_list
fi

if [ "$ARG" = "all" ]; then
    MODULE="all"
else
    # Check dynamically if tests/test_$ARG.c exists
    if [ -f "$SCRIPT_DIR/tests/test_$ARG.c" ]; then
        MODULE="$ARG"
    else
        echo "Error: Unknown module: $1"
        echo "Use '$0 --list' to view available modules."
        exit 1
    fi
fi

# Build target
echo "Building test module: $MODULE"
make -C "$SCRIPT_DIR" "$MODULE"

TEST_BIN="$SCRIPT_DIR/build/smmtt-$MODULE.bin"

if [ ! -f "$TEST_BIN" ]; then
    echo "Error: Test binary not found: $TEST_BIN"
    exit 1
fi

if [ ! -f "$NEMU_BIN" ]; then
    echo "Error: NEMU binary not found: $NEMU_BIN"
    echo "Please build NEMU first: make -j\$(nproc)"
    exit 1
fi

# The instruction cap bounds a case that never returns: the case after the
# last reported one did not finish. NEMU exits with 0 when the cap is hit,
# so the summary marker decides as well as the exit status.
MAX_INSTS=${SMMTT_MAX_INSTS:-200000000}
case "$MAX_INSTS" in
    ''|*[!0-9]*|0) echo "Error: SMMTT_MAX_INSTS must be a positive integer, got '$MAX_INSTS'"; exit 1 ;;
esac
echo "Running: $NEMU_BIN -b $TEST_BIN -I $MAX_INSTS"
# The output streams on and goes to a log copy as well, so an interrupted
# run keeps what was printed so far. The branch log NEMU prints at exit is
# not test output.
LOG=$(mktemp)
trap 'rm -f "$LOG"' EXIT
set +e
"$NEMU_BIN" -b "$TEST_BIN" -I "$MAX_INSTS" 2>&1 | tee "$LOG" | sed '/^======== branch log/,$d'
NEMU_RC=${PIPESTATUS[0]}
set -e
# test_main() leaves its verdict in a0, which is NEMU's exit status.
if [ "$NEMU_RC" -ne 0 ] || ! grep -q '^ALL TESTS PASSED' "$LOG"; then
    echo "Error: smmtt suite FAILED (nemu exit code $NEMU_RC)"
    exit 1
fi
