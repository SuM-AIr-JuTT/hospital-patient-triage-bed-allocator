/* Group 07 | Section 4E
 * Members: M.Sumair (24F-0768), Rao Tabeed (24F-0503)
 */
#ifndef COMMON_H
#define COMMON_H

#include <time.h>

/* ── IPC constants ─────────────────────────────────────────── */
#define SHM_KEY          0xBEDF00D        /* shared memory key  */
#define TRIAGE_FIFO      "/tmp/triage_fifo"
#define DISCHARGE_FIFO   "/tmp/discharge_fifo"

/* ── Ward sizing ────────────────────────────────────────────── */
#define MAX_BEDS         20               /* total beds          */
#define ICU_START        0
#define ICU_END          4               /* beds 0-3            */
#define ISO_START        4
#define ISO_END          8               /* beds 4-7            */
#define GEN_START        8
#define GEN_END          MAX_BEDS        /* beds 8-19           */

#define ICU_CAPACITY     4
#define ISO_CAPACITY     4

#define MAX_PATIENTS     100

/* ── Triage priority → care units mapping ───────────────────── */
/* priority 1-2 → ICU  (3 care units)                          */
/* priority 3   → ISO  (2 care units)                          */
/* priority 4-5 → GEN  (1 care unit)                           */

/*
 * PatientRecord — passed via IPC pipe and used throughout system.
 * arrival_time uses time_t as required by rubric.
 */
typedef struct {
    int    patient_id;
    char   name[64];
    int    age;
    int    severity;        /* 1-10 raw severity from triage    */
    int    priority;        /* 1-5  computed triage priority    */
    int    care_units;      /* memory units required            */
    time_t arrival_time;    /* wall-clock arrival               */
    int    start_time;      /* logical clock start              */
    int    end_time;        /* logical clock end (estimated)    */
    int    bed_id;
} PatientRecord;

/*
 * BedPartition — single bed slot in the ward memory model.
 */
typedef struct {
    int  partition_id;
    int  start_unit;        /* index in ward array              */
    int  size;              /* number of care units             */
    int  is_free;           /* 1 = FREE, 0 = OCCUPIED           */
    int  patient_id;        /* -1 if free                       */
    char bed_type[16];      /* "ICU", "GENERAL", "ISOLATION"    */
} BedPartition;

/*
 * SharedMemory — lives in SHM segment; accessed by admissions
 * and all patient processes.
 */
typedef struct {
    int beds[MAX_BEDS];             /* 0 = free, 1 = occupied   */
    int bed_patient[MAX_BEDS];      /* patient_id or -1         */
} SharedMemory;

#endif /* COMMON_H */
