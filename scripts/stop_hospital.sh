#!/bin/bash
# Group 07 | Section 4E
# Members: M.Sumair (24F-0768), Rao Tabeed (24F-0503)

echo "====================================="
echo "      STOPPING HOSPITAL SYSTEM       "
echo "====================================="

# ── Send SIGTERM to admissions ────────────────────────────
if [ -f /tmp/admissions.pid ]; then
    ADM_PID=$(cat /tmp/admissions.pid)
    if kill -0 "$ADM_PID" 2>/dev/null; then
        echo "Sending SIGTERM to admissions (PID=$ADM_PID)..."
        kill -SIGTERM "$ADM_PID"
        sleep 5
        if kill -0 "$ADM_PID" 2>/dev/null; then
            echo "Admissions did not exit in time; cleaning background process..."
            kill -9 "$ADM_PID"
        fi
    fi
    rm -f /tmp/admissions.pid
else
    pkill -SIGTERM admissions 2>/dev/null
fi

# ── Kill remaining patient processes ──────────────────────
pkill -SIGTERM patient 2>/dev/null
sleep 1

# ── Force-kill anything still running ─────────────────────
pkill -9 admissions 2>/dev/null
pkill -9 patient    2>/dev/null

# ── Clean up FIFOs and shared memory ──────────────────────
rm -f /tmp/triage_fifo
rm -f /tmp/discharge_fifo
ipcrm -M 0xBEDF00D 2>/dev/null || true
ipcrm -M 0x9999    2>/dev/null || true

echo "IPC resources cleaned up."
echo ""

# ── Print final summary ───────────────────────────────────
echo "====================================="
echo "          FINAL SUMMARY              "
echo "====================================="

if [ -f schedule_log.txt ]; then
    total=$(grep -c '^[0-9]' schedule_log.txt 2>/dev/null || echo 0)
    echo "Total patients served : $total"
    echo ""
    echo "--- Schedule Log ---"
    cat schedule_log.txt
else
    echo "No schedule log found."
fi

if [ -f memory_log.txt ]; then
    echo ""
    echo "--- Memory Log ---"
    cat memory_log.txt
else
    echo "No memory log found."
fi

echo ""
echo "System stopped."
