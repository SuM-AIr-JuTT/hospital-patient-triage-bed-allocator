/* Group 07 | Section 4E
 * Members: M.Sumair (24F-0768), Rao Tabeed (24F-0503)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <pthread.h>
#include "record_log.h"

/* ── Internal state ─────────────────────────────────────────── */
static int               rec_fd     = -1;
static char             *rec_map    = NULL;
static size_t            rec_size   = 0;
static int               rec_count  = 0;
static pthread_mutex_t   rec_mutex  = PTHREAD_MUTEX_INITIALIZER;

/* ═══════════════════════════════════════════════════════════
 *  init_record_log
 *  Creates / truncates patient_records.dat and maps it into
 *  virtual memory.  Total size = MAX_RECORDS * RECORD_SIZE.
 * ═══════════════════════════════════════════════════════════ */
void init_record_log(void)
{
    rec_size = (size_t)MAX_RECORDS * RECORD_SIZE;

    rec_fd = open(RECORD_FILE, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (rec_fd < 0) {
        perror("[MMAP] open patient_records.dat");
        return;
    }

    /* Extend file to required size */
    if (ftruncate(rec_fd, (off_t)rec_size) < 0) {
        perror("[MMAP] ftruncate");
        close(rec_fd);
        rec_fd = -1;
        return;
    }

    rec_map = (char *)mmap(NULL, rec_size,
                           PROT_READ | PROT_WRITE,
                           MAP_SHARED, rec_fd, 0);
    if (rec_map == MAP_FAILED) {
        perror("[MMAP] mmap");
        close(rec_fd);
        rec_fd  = -1;
        rec_map = NULL;
        return;
    }

    memset(rec_map, 0, rec_size);
    printf("[MMAP] patient_records.dat mapped (%zu bytes)\n", rec_size);
}

/* ═══════════════════════════════════════════════════════════
 *  write_record
 *  Called on admission (discharge_time = -1) and discharge.
 *  On discharge, finds the existing record by patient_id
 *  and updates it in-place.
 * ═══════════════════════════════════════════════════════════ */
void write_record(int patient_id, const char *name, int priority,
                  time_t arrival, int start_time, int discharge_time)
{
    if (!rec_map) return;

    pthread_mutex_lock(&rec_mutex);

    if (discharge_time >= 0) {
        /* Update existing record on discharge */
        for (int i = 0; i < rec_count; i++) {
            PatientLogEntry *e =
                (PatientLogEntry *)(rec_map + (size_t)i * RECORD_SIZE);
            if (e->patient_id == patient_id) {
                e->discharge_time = discharge_time;
                strncpy(e->status, "DISCHARGED", sizeof(e->status) - 1);
                break;
            }
        }
    } else {
        /* New admission record */
        if (rec_count >= MAX_RECORDS) {
            fprintf(stderr, "[MMAP] Record log full\n");
            pthread_mutex_unlock(&rec_mutex);
            return;
        }

        PatientLogEntry *e =
            (PatientLogEntry *)(rec_map + (size_t)rec_count * RECORD_SIZE);

        e->patient_id     = patient_id;
        e->priority       = priority;
        e->admission_time = arrival;
        e->start_time     = start_time;
        e->discharge_time = -1;
        strncpy(e->status, "ADMITTED", sizeof(e->status) - 1);

        if (name)
            strncpy(e->name, name, sizeof(e->name) - 1);

        rec_count++;
    }

    pthread_mutex_unlock(&rec_mutex);
}

/* ═══════════════════════════════════════════════════════════
 *  close_record_log
 *  msync() flushes changes to disk, munmap() releases mapping.
 * ═══════════════════════════════════════════════════════════ */
void close_record_log(void)
{
    if (rec_map && rec_map != MAP_FAILED) {
        if (msync(rec_map, rec_size, MS_SYNC) < 0)
            perror("[MMAP] msync");
        if (munmap(rec_map, rec_size) < 0)
            perror("[MMAP] munmap");
        rec_map = NULL;
    }
    if (rec_fd >= 0) {
        close(rec_fd);
        rec_fd = -1;
    }
    printf("[MMAP] patient_records.dat synced and unmapped\n");
}
