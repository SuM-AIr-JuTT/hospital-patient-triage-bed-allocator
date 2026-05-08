/* Group 07 | Section 4E
 * Members: M.Sumair (24F-0768), Rao Tabeed (24F-0503)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include "common.h"

/* ── Safe integer parse with full error checking ─────────── */
static int safe_atoi(const char *s, const char *name, int *out)
{
    if (!s || *s == '\0') {
        fprintf(stderr, "[patient] Missing argument: %s\n", name);
        return -1;
    }
    char *end;
    errno     = 0;
    long val  = strtol(s, &end, 10);
    if (errno != 0 || *end != '\0') {
        fprintf(stderr,
                "[patient] Invalid %s: '%s' (not a number or overflow)\n",
                name, s);
        return -1;
    }
    *out = (int)val;
    return 0;
}

int main(int argc, char *argv[])
{
    /* ── Argument count ──────────────────────────────────── */
    if (argc < 5) {
        fprintf(stderr,
                "[patient] Usage: %s <id> <priority> <bed_id> <care_units>\n",
                argv[0]);
        return 1;
    }

    int id = 0, priority = 0, bed_id = 0, care_units = 0;

    /* Validate integer input safely using strtol with full error checking */
    if (safe_atoi(argv[1], "id",         &id)         < 0) return 1;
    if (safe_atoi(argv[2], "priority",   &priority)   < 0) return 1;
    if (safe_atoi(argv[3], "bed_id",     &bed_id)     < 0) return 1;
    if (safe_atoi(argv[4], "care_units", &care_units) < 0) return 1;

    /* ── Range validation ────────────────────────────────── */
    if (id <= 0) {
        fprintf(stderr, "[patient] id must be > 0, got %d\n", id);
        return 1;
    }
    if (priority < 1 || priority > 5) {
        fprintf(stderr,
                "[patient-%d] priority must be 1-5, got %d\n", id, priority);
        return 1;
    }
    if (bed_id < 0) {
        fprintf(stderr,
                "[patient-%d] bed_id must be >= 0, got %d\n", id, bed_id);
        return 1;
    }

    /* ── Determine bed type and treatment duration range ─── */
    const char *bed_type;
    int lo, hi;

    if (priority <= 2)      { bed_type = "ICU";       lo = 5; hi = 15; }
    else if (priority == 3) { bed_type = "ISOLATION";  lo = 3; hi = 10; }
    else                    { bed_type = "GENERAL";    lo = 2; hi =  8; }

    /* ── Lifecycle messages ──────────────────────────────── */
    printf("[PATIENT-%d] Arrived | bed=%d type=%s\n", id, bed_id, bed_type);
    fflush(stdout);

    /* ── Attach shared memory (read-only) ────────────────── */
    /*
     * Patient reads the shared bitmap to confirm its own bed is
     * recorded.  It NEVER modifies the segment — only admissions
     * and nurse threads write to it — so no race condition arises.
     */
    int shmid = shmget(SHM_KEY, sizeof(SharedMemory), 0666);
    SharedMemory *ward = NULL;
    if (shmid < 0) {
        fprintf(stderr, "[PATIENT-%d] shmget failed: %s\n",
                id, strerror(errno));
    } else {
        ward = (SharedMemory *)shmat(shmid, NULL, SHM_RDONLY);
        if (ward == (void *)-1) {
            fprintf(stderr, "[PATIENT-%d] shmat failed: %s\n",
                    id, strerror(errno));
            ward = NULL;
        } else {
            /* Read and verify our bed in the shared bitmap */
            printf("[PATIENT-%d] SharedMem: bed[%d]=%d occupied_by=P%d\n",
                   id, bed_id,
                   ward->beds[bed_id],
                   ward->bed_patient[bed_id]);
            fflush(stdout);
        }
    }

    /* Seed with id for reproducible-per-patient randomness */
    srand((unsigned int)(time(NULL)) ^ ((unsigned int)id * 2654435761u));
    int duration = lo + rand() % (hi - lo + 1);

    printf("[PATIENT-%d] Treatment started | duration=%ds\n", id, duration);
    fflush(stdout);

    sleep((unsigned int)duration);

    printf("[PATIENT-%d] Discharged\n", id);
    fflush(stdout);

    /* ── Detach shared memory ────────────────────────────── */
    if (ward != NULL) {
        shmdt(ward);
        ward = NULL;
    }

    /* ── Notify admissions via discharge FIFO ────────────── */
    /*
     * Open with O_NONBLOCK and retry so the process does not hang
     * indefinitely if the admissions manager is not yet ready.
     */
    int fd      = -1;
    int retries = 20;

    while (retries-- > 0) {
        fd = open(DISCHARGE_FIFO, O_WRONLY | O_NONBLOCK);
        if (fd >= 0) break;

        if (errno == ENXIO) {
            /* Retry until admissions is ready. */
            struct timespec ts = {0, 200000000L};  /* 200 ms */
            nanosleep(&ts, NULL);
        } else {
            perror("[PATIENT] open discharge FIFO");
            return 1;
        }
    }

    if (fd < 0) {
        fprintf(stderr,
                "[PATIENT-%d] ERROR: discharge FIFO unavailable after "
                "retries — admissions may have exited\n", id);
        return 1;
    }

    ssize_t w = write(fd, &id, sizeof(int));
    if (w != (ssize_t)sizeof(int)) {
        perror("[PATIENT] write to discharge FIFO");
        close(fd);
        return 1;
    }

    close(fd);
    return 0;
}
