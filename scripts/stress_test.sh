#!/bin/bash
# Group 07 | Section 4E
# Members: M.Sumair (24F-0768), Rao Tabeed (24F-0503)

TRIAGE="./scripts/triage.sh"

echo "====================================="
echo "     STRESS TEST: 20 PATIENTS        "
echo "====================================="

if [ ! -p /tmp/triage_fifo ]; then
    echo "ERROR: Hospital not running. Start with ./scripts/start_hospital.sh first."
    exit 1
fi

# Patient data arrays
NAMES=("Alice" "Bob" "Carol" "Dave" "Eve"
       "Frank" "Grace" "Hank" "Iris" "Jack"
       "Karen" "Leo" "Mia" "Ned" "Olivia"
       "Paul" "Quinn" "Rose" "Sam" "Tina")
AGES=(34 56 22 78 45 30 67 19 55 41
      29 72 38 50 61 44 25 80 35 48)

for i in $(seq 0 19); do
    sev=$(( ( RANDOM % 10 ) + 1 ))
    echo "Sending patient $((i+1))/20: ${NAMES[$i]} age=${AGES[$i]} sev=$sev"
    bash "$TRIAGE" "${NAMES[$i]}" "${AGES[$i]}" "$sev" &
    sleep 0.3
done

wait
echo ""
echo "All 20 patients dispatched. Monitor admissions output."
