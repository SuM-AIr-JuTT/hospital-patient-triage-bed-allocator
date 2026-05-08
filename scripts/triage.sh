#!/bin/bash
# Group 07 | Section 4E
# Members: M.Sumair (24F-0768), Rao Tabeed (24F-0503)

PIPE_MODE=0
NAME_ARG=""
AGE_ARG=""
SEV_ARG=""

# Parse arguments — allow --pipe flag anywhere in argv
for arg in "$@"; do
    case "$arg" in
        --pipe) PIPE_MODE=1 ;;
        *)
            if   [ -z "$NAME_ARG" ]; then NAME_ARG="$arg"
            elif [ -z "$AGE_ARG"  ]; then AGE_ARG="$arg"
            elif [ -z "$SEV_ARG"  ]; then SEV_ARG="$arg"
            fi
            ;;
    esac
done

if [ -z "$NAME_ARG" ] || [ -z "$AGE_ARG" ] || [ -z "$SEV_ARG" ]; then
    echo "Usage: $0 <name> <age> <severity 1-10> [--pipe]"
    exit 1
fi

name="$NAME_ARG"
age="$AGE_ARG"
severity="$SEV_ARG"

# ── Input validation ──────────────────────────────────────

if [ -z "$name" ]; then
    echo "ERROR: Patient name cannot be empty"
    exit 1
fi

if ! [[ "$age" =~ ^[0-9]+$ ]]; then
    echo "ERROR: Age must be a positive integer, got: '$age'"
    exit 1
fi

if ! [[ "$severity" =~ ^[0-9]+$ ]]; then
    echo "ERROR: Severity must be a numeric value, got: '$severity'"
    exit 1
fi

if [ "$severity" -lt 1 ] || [ "$severity" -gt 10 ]; then
    echo "ERROR: Severity must be 1-10, got: $severity"
    exit 1
fi

if [ "$age" -lt 0 ] || [ "$age" -gt 120 ]; then
    echo "ERROR: Age must be 0-120, got: $age"
    exit 1
fi

# ── Priority mapping ──────────────────────────────────────
# Severity  9-10 → Priority 1  → ICU       (Critical)
# Severity  7-8  → Priority 2  → ICU       (Severe)
# Severity  5-6  → Priority 3  → Isolation (Moderate)
# Severity  3-4  → Priority 4  → General   (Mild)
# Severity  1-2  → Priority 5  → General   (Minor)

if [ "$severity" -ge 9 ]; then
    priority=1
    ward="ICU      (Critical)"
elif [ "$severity" -ge 7 ]; then
    priority=2
    ward="ICU      (Severe)"
elif [ "$severity" -ge 5 ]; then
    priority=3
    ward="ISOLATION (Moderate)"
elif [ "$severity" -ge 3 ]; then
    priority=4
    ward="GENERAL   (Mild)"
else
    priority=5
    ward="GENERAL   (Minor)"
fi

# ── Print info to stderr so it does not pollute the pipe ──
echo "==============================" >&2
echo "  Patient  : $name"             >&2
echo "  Age      : $age"              >&2
echo "  Severity : $severity/10"      >&2
echo "  Priority : $priority → $ward" >&2
echo "==============================" >&2

# ── Record: pipe-delimited, same format for both modes ────
# Format: "name|age|severity|priority"
RECORD=$(printf "%s|%s|%s|%s" "$name" "$age" "$severity" "$priority")

if [ "$PIPE_MODE" -eq 1 ]; then
    # ── PIPE MODE: print record to stdout ─────────────────
    # Shell's | operator connects our stdout to admissions stdin.
    # This is the anonymous/ordinary pipe required by the manual.
    printf "%s" "$RECORD"
    echo "  [PIPE] $name → admissions via anonymous pipe (stdout)" >&2
else
    # ── LIVE MODE: send to named FIFO (background admissions) ──
    if [ ! -p /tmp/triage_fifo ]; then
        echo "ERROR: /tmp/triage_fifo not found. Is the hospital running?" >&2
        exit 1
    fi
    # Use pipe-delimited record format; admissions parses with sscanf "%63[^|]|%d|%d|%d".
    printf "%s" "$RECORD" > /tmp/triage_fifo
    echo "  [OK] $name sent to admissions via FIFO (priority=$priority)" >&2
fi
