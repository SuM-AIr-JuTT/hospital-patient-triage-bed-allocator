# Hospital Patient Triage & Bed Allocator

**CL2006 – Operating Systems Lab | Spring 2026**  
**FAST-NUCES, Chiniot-Faisalabad Campus**  
**Group 05 | M.Sumair (24F-0768) | Rao Tabeed (24F-0503)**  
**Section 4E**  
**Members: M. Sumair (24F-0768), Rao Tabeed (24F-0503)**

---

## Project Overview

A fully functional system-level C simulation of hospital emergency-room operations,
demonstrating:

- **Process Management** – `fork()` / `execv()` per patient, `SIGCHLD` zombie reaping
- **IPC** – Anonymous pipe mode for triage-to-admissions demo, named FIFOs for live triage/discharge, and shared memory bed bitmap
- **CPU Scheduling** – Priority queue (min-heap by triage level), FCFS simulation, SJF simulation, average waiting/turnaround metrics
- **Threads & Synchronisation** – Receptionist, Scheduler, 3 Nurse threads; `pthread_mutex_t`, `pthread_cond_t`, `sem_t`
- **Memory Management** – Best-Fit / First-Fit / Worst-Fit, coalescing, external fragmentation, paging

---
## Project Repository

GitHub Link: https://github.com/RaoTabeed/hospital-patient-triage-bed-allocator
## Blog Availbe at this Repository with name Blog.md
## Directory Structure

```
.
├── src/
│   ├── admissions.c        # Central manager – threads, IPC, scheduling
│   ├── patient_simulator.c # Per-patient child process
│   ├── memory_manager.c    # Memory allocator + fragmentation
│   ├── memory_manager.h
│   └── common.h            # Shared structs and constants
├── scripts/
│   ├── triage.sh           # Submit a patient
│   ├── start_hospital.sh   # Start the system
│   ├── stop_hospital.sh    # Stop and summarise
│   └── stress_test.sh      # 20-patient concurrent test
├── Makefile
└── README.md
```

---

## Dependencies

- GCC with POSIX thread support (`-lpthread`)
- Linux (tested on Arch Linux / Ubuntu 22.04)
- Standard: `make`, `bash`, `ipcrm`

---

## Build

```bash
make all
```

Compiles with `gcc -Wall -Wextra -pthread`. Zero warnings expected.

---

## Run

### Start the hospital

```bash
# Default strategy (Best-Fit)
bash scripts/start_hospital.sh

# Choose a strategy: best | first | worst
bash scripts/start_hospital.sh first
bash scripts/start_hospital.sh worst
```

### Admit a patient

```bash
./scripts/triage.sh <name> <age> <severity 1-10>

# Examples
./scripts/triage.sh Ahmed 30 9    # priority 1 → ICU Critical
./scripts/triage.sh Sara  45 5    # priority 3 → Isolation
./scripts/triage.sh Ali   22 2    # priority 5 → General Minor
```

### Stress test (20 concurrent patients)

```bash
make test
```

### Anonymous Pipe Demo

This command connects triage.sh output to admissions input using the shell pipe operator:

```bash
make pipe-test
# Equivalent to:
./scripts/triage.sh Ali 22 9 --pipe | ./admissions --pipe-mode --strategy best
```

The shell `|` operator creates the anonymous pipe. `triage.sh` prints the
record to **stdout**; `admissions --pipe-mode` reads it from **stdin**.

### Stop the hospital

```bash
bash scripts/stop_hospital.sh
```

---

## Triage Priority Mapping

| Severity | Priority | Ward           |
|----------|----------|----------------|
| 9 – 10   | 1        | ICU Critical   |
| 7 – 8    | 2        | ICU Severe     |
| 5 – 6    | 3        | Isolation      |
| 3 – 4    | 4        | General Mild   |
| 1 – 2    | 5        | General Minor  |

---

## Memory Allocation Strategy

Select at runtime via `--strategy best|first|worst`:

- **Best-Fit** (default) – smallest partition ≥ required units
- **First-Fit** – first partition ≥ required units
- **Worst-Fit** – largest partition ≥ required units

Coalescing merges adjacent free partitions on every discharge.  
Fragmentation stats logged to `memory_log.txt`.

---

## OS Concepts Demonstrated

| Concept | Location |
|---|---|
| `fork()` / `execv()` | `admissions.c` → `scheduler_thread` |
| `SIGCHLD` / `waitpid(WNOHANG)` | `admissions.c` → `sigchld_handler` |
| **Anonymous Pipe** | `triage.sh` stdout → `admissions` stdin via shell `\|` operator in `--pipe-mode` (`make pipe-test`) |
| **Triage FIFO** (named) | Used only in live background mode: `triage.sh` → `/tmp/triage_fifo` → `receptionist_thread` |
| **Discharge FIFO** (named) | `patient_simulator` → `/tmp/discharge_fifo` → `dispatcher_thread` |
| **Shared Memory** (`shmget`/`shmat`) | `admissions.c` creates segment; `patient_simulator.c` attaches read-only to verify bed bitmap |
| Priority Queue | `admissions.c` `dequeue_priority()` |
| `pthread_mutex_t` | `bed_mutex`, `queue_mutex` |
| `pthread_cond_t` | `bed_freed`, `patient_added` |
| `sem_t` | `sem_icu`, `sem_isolation`, `sem_queue` |
| Best-Fit / First-Fit / Worst-Fit | `memory_manager.c` |
| Coalescing | `free_memory()` in `memory_manager.c` |
| Paging / Internal Fragmentation | `paging_report()` |
| 
| 
