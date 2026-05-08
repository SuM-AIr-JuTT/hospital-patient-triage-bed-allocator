/* Group 07 | Section 4E
 * Members: M.Sumair (24F-0768), Rao Tabeed (24F-0503)
 */
#ifndef RECORD_LOG_H
#define RECORD_LOG_H

#include <time.h>

#define RECORD_FILE     "patient_records.dat"
#define MAX_RECORDS     200
#define RECORD_SIZE     128    /* bytes per record in mmap region */    /* bytes per record in mmap region */

/*
 * PatientLogEntry — fixed-size struct written into the mmap region.
 * Total size must fit in RECORD_SIZE bytes.
 */
typedef struct {
    int    patient_id;          /*  4 bytes */
    char   name[64];            /* 64 bytes */
    int    priority;            /*  4 bytes */
    time_t admission_time;      /*  8 bytes */
    int    start_time;          /*  4 bytes */
    int    discharge_time;      /*  4 bytes  (-1 = not yet discharged) */
    char   status[16];          /* 16 bytes  "ADMITTED" / "DISCHARGED" */
    char   _pad[24];            /* padding to reach 128 bytes        */            /* padding to reach RECORD_SIZE=128    */
} PatientLogEntry;              /* total = 4+64+4+8+4+4+16+28 = 132... */

/* ── Public API ─────────────────────────────────────────────── */
void init_record_log(void);
void write_record(int patient_id, const char *name, int priority,
                  time_t arrival, int start_time, int discharge_time);
void close_record_log(void);

/* Declared here so admissions.c can call it without warning */
const char *get_bed_type_str(int priority);

#endif /* RECORD_LOG_H */
