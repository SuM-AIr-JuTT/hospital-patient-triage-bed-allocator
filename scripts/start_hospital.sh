#!/bin/bash
# Group 07 | Section 4E
# Members: M.Sumair (24F-0768), Rao Tabeed (24F-0503)

echo "====================================="
echo "    HOSPITAL PATIENT TRIAGE SYSTEM   "
echo "====================================="

# ── Strategy selection ────────────────────────────────────
# Start admissions with selected memory strategy.
STRATEGY="${1:-best}"

case "$STRATEGY" in
    best|first|worst) ;;
    *)
        echo "WARNING: Unknown strategy '$STRATEGY', defaulting to 'best'"
        STRATEGY="best"
        ;;
esac

# ── Clean up any leftover IPC from previous run ───────────
rm -f /tmp/triage_fifo /tmp/discharge_fifo
ipcrm -M 0xBEDF00D 2>/dev/null || true
ipcrm -M 0x9999    2>/dev/null || true   # backward compat

# ── Create FIFOs ──────────────────────────────────────────
mkfifo /tmp/triage_fifo    2>/dev/null
mkfifo /tmp/discharge_fifo 2>/dev/null

echo "FIFOs created: /tmp/triage_fifo  /tmp/discharge_fifo"

# ── Build project ─────────────────────────────────────────
make -C "$(dirname "$0")/.." all
if [ $? -ne 0 ]; then
    echo "ERROR: Build failed. Aborting."
    exit 1
fi

# ── Launch admissions manager ─────────────────────────────
./admissions --strategy "$STRATEGY" &

ADM_PID=$!
echo "Admissions PID: $ADM_PID"
echo "$ADM_PID" > /tmp/admissions.pid

sleep 0.5

echo ""
echo "Ward Configuration:"
echo "  ICU       : 4 beds (beds 0-3)  | care units = 3 | priority 1-2"
echo "  Isolation : 4 beds (beds 4-7)  | care units = 2 | priority 3"
echo "  General   : 12 beds (beds 8-19)| care units = 1 | priority 4-5"
echo "  Total care units : 32"
echo "  Memory strategy  : $STRATEGY"
echo ""
echo "System Ready. Use:  ./scripts/triage.sh <name> <age> <severity>"
