/* Group 07 | Section 4E
 * Members: M.Sumair (24F-0768), Rao Tabeed (24F-0503)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <signal.h>
#include <errno.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <time.h>
#include <pthread.h>
#include <semaphore.h>
#include "common.h"
#include "memory_manager.h"
#include "record_log.h"

/* ── Shared memory ───────────────────────────────────────── */
static SharedMemory *shm    = NULL;
static int           shm_id = -1;

/* ── Schedule log ────────────────────────────────────────── */
static FILE *log_file = NULL;

/* ── Forward declarations ────────────────────────────────── */
static void simulate_fcfs(void);
static void simulate_sjf(void);

/*
 * Monotonic start reference — wall-clock time at process start.
 * All scheduling metrics are computed as offsets from this value
 * so that waiting/turnaround times are in human-readable seconds.
 */
static time_t start_ref = 0;

/* ── Priority queue ──────────────────────────────────────── */
typedef struct {
    PatientRecord arr[MAX_PATIENTS];
    int           size;
} PQueue;

static PQueue pq   = { .size = 0 };  /* live priority queue  */
static PQueue fcfs = { .size = 0 };  /* arrival-order (FCFS) */

/* ── Logical clock and ID counter ────────────────────────── */
static int time_now   = 0;
static int id_counter = 0;

/* ── Running flag ────────────────────────────────────────── */
static volatile sig_atomic_t running = 1;

/* ── Pipe mode flag ──────────────────────────────────────── */
static int pipe_mode = 0;   /* 1 = --pipe-mode: read one record from stdin */

/* ── Synchronisation ─────────────────────────────────────── */
/*
 * bed_mutex protects both the shared-memory bitmap and bed table.
 * (shm->beds / shm->bed_patient) AND the ward struct inside
 * memory_manager.c.  allocate_memory() / free_memory() are always
 * called while bed_mutex is held, so no separate ward mutex is needed.
 */
static pthread_mutex_t bed_mutex     = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t queue_mutex   = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  bed_freed     = PTHREAD_COND_INITIALIZER;
static pthread_cond_t  patient_added = PTHREAD_COND_INITIALIZER;

static sem_t sem_icu;        /* counting: free ICU slots        */
static sem_t sem_isolation;  /* counting: free Isolation slots  */
static sem_t sem_queue;      /* bounded producer-consumer queue */

/*
 * Per-zone anonymous pipes for the nurse dispatcher.
 * [0] = read end (nurse reads from here)
 * [1] = write end (dispatcher writes to here)
 * The dispatcher owns the single DISCHARGE_FIFO fd and routes
 * each patient_id to the correct nurse pipe based on bed location.
 */
static int icu_pipe[2];
static int iso_pipe[2];
static int gen_pipe[2];

/* ═══════════════════════════════════════════════════════════
 *  SIGNAL HANDLERS
 * ═══════════════════════════════════════════════════════════ */
static void sigchld_handler(int sig)
{
    (void)sig;
    while (waitpid(-1, NULL, WNOHANG) > 0);
}

static void sigterm_handler(int sig)
{
    (void)sig;
    running = 0;
    pthread_cond_broadcast(&patient_added);
    pthread_cond_broadcast(&bed_freed);
    /* Write scheduling summaries during shutdown. */
    if (log_file && fcfs.size > 0) {
        simulate_fcfs();
        simulate_sjf();
        fflush(log_file);
    }
}

/* ═══════════════════════════════════════════════════════════
 *  HELPERS
 * ═══════════════════════════════════════════════════════════ */
const char *get_bed_type_str(int priority)
{
    if (priority <= 2) return "ICU";
    if (priority == 3) return "ISOLATION";
    return "GENERAL";
}

static int get_care_units(int priority)
{
    if (priority <= 2) return 3;
    if (priority == 3) return 2;
    return 1;
}

static int get_burst(int priority)
{
    if (priority <= 2) return 10;
    if (priority == 3) return  6;
    return 4;
}

/* ═══════════════════════════════════════════════════════════
 *  PRIORITY QUEUE  (must hold queue_mutex)
 * ═══════════════════════════════════════════════════════════ */
static void enqueue(PQueue *q, PatientRecord p)
{
    if (q->size < MAX_PATIENTS)
        q->arr[q->size++] = p;
    else
        fprintf(stderr, "[ADM] Queue full, patient %d dropped\n",
                p.patient_id);
}

/* Remove and return lowest-priority-number record from pq */
static PatientRecord dequeue_priority(void)
{
    int best = 0;
    for (int i = 1; i < pq.size; i++)
        if (pq.arr[i].priority < pq.arr[best].priority)
            best = i;
    PatientRecord p = pq.arr[best];
    for (int i = best; i < pq.size - 1; i++)
        pq.arr[i] = pq.arr[i + 1];
    pq.size--;
    return p;
}

/* ═══════════════════════════════════════════════════════════
 *  SCHEDULING SIMULATIONS  — run after all patients admitted
 * ═══════════════════════════════════════════════════════════ */

static void simulate_fcfs(void)
{
    if (!log_file || fcfs.size == 0) return;

    fprintf(log_file, "\n=== FCFS SIMULATION ===\n");

    /* Gantt chart */
    fprintf(log_file, "Gantt Chart:\n| ");
    for (int i = 0; i < fcfs.size; i++)
        fprintf(log_file, "P%-2d | ", fcfs.arr[i].patient_id);
    fprintf(log_file, "\n\n");

    /* Table header */
    fprintf(log_file, "%-8s %-15s %-8s %-8s %-8s %-8s %-12s\n",
            "Patient","Name","Arrival","Burst","Start","Finish",
            "Waiting  Turnaround");
    fprintf(log_file,
            "----------------------------------------------------------------------\n");

    int clock = 0;
    double total_wait = 0, total_turn = 0;

    for (int i = 0; i < fcfs.size; i++) {
        PatientRecord *p = &fcfs.arr[i];
        int arrive       = (int)(p->arrival_time - start_ref);
        if (clock < arrive) clock = arrive;

        int wait   = clock - arrive;
        int burst  = get_burst(p->priority);
        int finish = clock + burst;
        int turn   = finish - arrive;

        fprintf(log_file, "P%-7d %-15s %-8d %-8d %-8d %-8d %-8d %d\n",
                p->patient_id, p->name,
                arrive, burst, clock, finish, wait, turn);

        total_wait += wait;
        total_turn += turn;
        clock = finish;
    }

    fprintf(log_file, "\nAverage Waiting Time:     %.2f sec\n",
            total_wait / fcfs.size);
    fprintf(log_file, "Average Turnaround Time:  %.2f sec\n",
            total_turn / fcfs.size);
    fflush(log_file);
}

static int cmp_sjf(const void *a, const void *b)
{
    return ((const PatientRecord *)a)->care_units
         - ((const PatientRecord *)b)->care_units;
}

static void simulate_sjf(void)
{
    if (!log_file || fcfs.size == 0) return;

    PatientRecord sorted[MAX_PATIENTS];
    int n = fcfs.size;
    memcpy(sorted, fcfs.arr, (size_t)n * sizeof(PatientRecord));
    qsort(sorted, (size_t)n, sizeof(PatientRecord), cmp_sjf);

    fprintf(log_file, "\n=== SJF SIMULATION ===\n");

    /* Gantt chart */
    fprintf(log_file, "Gantt Chart:\n| ");
    for (int i = 0; i < n; i++)
        fprintf(log_file, "P%-2d | ", sorted[i].patient_id);
    fprintf(log_file, "\n\n");

    /* Table header */
    fprintf(log_file, "%-8s %-15s %-8s %-8s %-8s %-8s %-12s\n",
            "Patient","Name","Arrival","Burst","Start","Finish",
            "Waiting  Turnaround");
    fprintf(log_file,
            "----------------------------------------------------------------------\n");

    int clock = 0;
    double total_wait = 0, total_turn = 0;

    for (int i = 0; i < n; i++) {
        PatientRecord *p = &sorted[i];
        int arrive       = (int)(p->arrival_time - start_ref);
        if (clock < arrive) clock = arrive;

        int wait   = clock - arrive;
        int burst  = get_burst(p->priority);
        int finish = clock + burst;
        int turn   = finish - arrive;

        fprintf(log_file, "P%-7d %-15s %-8d %-8d %-8d %-8d %-8d %d\n",
                p->patient_id, p->name,
                arrive, burst, clock, finish, wait, turn);

        total_wait += wait;
        total_turn += turn;
        clock = finish;
    }

    fprintf(log_file, "\nAverage Waiting Time:     %.2f sec\n",
            total_wait / n);
    fprintf(log_file, "Average Turnaround Time:  %.2f sec\n",
            total_turn / n);
    fflush(log_file);
}

/* ═══════════════════════════════════════════════════════════
 *  BED ALLOCATOR  (must hold bed_mutex)
 * ═══════════════════════════════════════════════════════════ */
static int allocate_bed(int priority)
{
    int start, end;
    if      (priority <= 2) { start = ICU_START; end = ICU_END; }
    else if (priority == 3) { start = ISO_START; end = ISO_END; }
    else                    { start = GEN_START; end = GEN_END; }

    for (int i = start; i < end; i++)
        if (shm->beds[i] == 0) { shm->beds[i] = 1; return i; }

    for (int i = 0; i < MAX_BEDS; i++)
        if (shm->beds[i] == 0) { shm->beds[i] = 1; return i; }

    return -1;
}

static void free_bed(int bed_id)
{
    if (bed_id >= 0 && bed_id < MAX_BEDS) {
        shm->beds[bed_id]        = 0;
        shm->bed_patient[bed_id] = -1;
    }
}

/* ═══════════════════════════════════════════════════════════
 *  THREAD 1: RECEPTIONIST
 * ═══════════════════════════════════════════════════════════ */
static void *receptionist_thread(void *arg)
{
    (void)arg;
    int triage_fd = open(TRIAGE_FIFO, O_RDWR | O_NONBLOCK);

    if (triage_fd < 0) { perror("[RECEP] open triage_fifo"); return NULL; }

    char buf[256];
    while (running) {
        ssize_t n = read(triage_fd, buf, sizeof(buf) - 1);
        if (n <= 0) {
            struct timespec ts = {0, 50000000L};
            nanosleep(&ts, NULL);
            continue;
        }
        buf[n] = '\0';

        PatientRecord p;
        memset(&p, 0, sizeof(p));

        /*
         * '|' delimiter so names with spaces work correctly.
         * triage.sh sends: "name|age|severity|priority"
         */
        if (sscanf(buf, "%63[^|]|%d|%d|%d",
                   p.name, &p.age, &p.severity, &p.priority) != 4) {
            fprintf(stderr, "[RECEP] Malformed record: %s\n", buf);
            continue;
        }
        if (p.priority < 1 || p.priority > 5) {
            fprintf(stderr, "[RECEP] Invalid priority %d\n", p.priority);
            continue;
        }

        p.arrival_time = time(NULL);
        p.care_units   = get_care_units(p.priority);

        /* Block until queue slot available OR shutdown signalled */
        while (running) {
            if (sem_trywait(&sem_queue) == 0) break;
            struct timespec ts = {0, 20000000L};
            nanosleep(&ts, NULL);
        }
        if (!running) break;

        pthread_mutex_lock(&queue_mutex);
        p.patient_id = ++id_counter;
        enqueue(&pq,   p);
        enqueue(&fcfs, p);
        printf("[RECEPTIONIST] %s age=%d sev=%d pri=%d type=%s\n",
               p.name, p.age, p.severity, p.priority,
               get_bed_type_str(p.priority));
        printf("[PRODUCER] Patient %s (id=%d) enqueued\n",
               p.name, p.patient_id);
        pthread_cond_signal(&patient_added);
        pthread_mutex_unlock(&queue_mutex);
    }

    close(triage_fd);
    return NULL;
}

/* ═══════════════════════════════════════════════════════════
 *  THREAD 2: SCHEDULER
 * ═══════════════════════════════════════════════════════════ */
static void *scheduler_thread(void *arg)
{
    (void)arg;

    while (running) {
        pthread_mutex_lock(&queue_mutex);
        while (pq.size == 0 && running)
            pthread_cond_wait(&patient_added, &queue_mutex);
        if (!running) { pthread_mutex_unlock(&queue_mutex); break; }

        /* Remove next patient while holding the queue lock */
        PatientRecord p = dequeue_priority();
        sem_post(&sem_queue);
        printf("[CONSUMER] Patient %s (id=%d) dequeued for scheduling\n",
               p.name, p.patient_id);
        pthread_mutex_unlock(&queue_mutex);

        /* Wait for zone capacity OR shutdown */
        if (p.priority <= 2) {
            while (running) {
                if (sem_trywait(&sem_icu) == 0) break;
                printf("[SEMAPHORE] ICU full, %s waiting\n", p.name);
                struct timespec ts = {0, 20000000L};
                nanosleep(&ts, NULL);
            }
            printf("[SEMAPHORE] ICU slot acquired for %s\n", p.name);
        } else if (p.priority == 3) {
            while (running) {
                if (sem_trywait(&sem_isolation) == 0) break;
                printf("[SEMAPHORE] Isolation full, %s waiting\n", p.name);
                struct timespec ts = {0, 20000000L};
                nanosleep(&ts, NULL);
            }
            printf("[SEMAPHORE] Isolation slot acquired for %s\n", p.name);
        }
        if (!running) break;

        pthread_mutex_lock(&bed_mutex);
        int bed = allocate_bed(p.priority);
        while (bed == -1) {
            printf("[SCHEDULER] No suitable bed available; waiting on bed_freed\n");
            pthread_cond_wait(&bed_freed, &bed_mutex);
            printf("[SCHEDULER] Woke up; retrying bed allocation\n");
            bed = allocate_bed(p.priority);
        }

        p.bed_id     = bed;
        p.start_time = time_now;
        shm->bed_patient[bed] = p.patient_id;
        allocate_memory(p.patient_id, p.care_units,
                        get_bed_type_str(p.priority));
        pthread_mutex_unlock(&bed_mutex);

        /* Compute relative arrival and wait times for scheduling metrics */
        int arrive_mono = (int)(p.arrival_time - start_ref);
        int wait        = p.start_time - arrive_mono;
        if (wait < 0) wait = 0;
        int finish      = p.start_time + get_burst(p.priority);

        /* Priority scheduling log entry */
        if (log_file) {
            fprintf(log_file,
                    "%-5d %-15s %-8d %-8d %-8d %-8d %-10s\n",
                    p.patient_id, p.name,
                    arrive_mono, p.start_time, finish,
                    wait, get_bed_type_str(p.priority));
            fflush(log_file);
        }

        /* mmap record */
        write_record(p.patient_id, p.name, p.priority,
                     p.arrival_time, p.start_time, -1);

        printf("[SCHEDULER] %s (P%d) -> bed %d (%s) wait=%ds\n",
               p.name, p.patient_id, bed,
               get_bed_type_str(p.priority), wait);

        /* Fork + exec */
        pid_t pid = fork();
        if (pid < 0) {
            perror("[SCHEDULER] fork");
            pthread_mutex_lock(&bed_mutex);
            free_bed(bed);
            free_memory(p.patient_id);
            if      (p.priority <= 2) sem_post(&sem_icu);
            else if (p.priority == 3) sem_post(&sem_isolation);
            pthread_cond_broadcast(&bed_freed);
            pthread_mutex_unlock(&bed_mutex);
            continue;
        }
        if (pid == 0) {
            char id_s[12], pri_s[12], bed_s[12], cu_s[12];
            snprintf(id_s,  sizeof(id_s),  "%d", p.patient_id);
            snprintf(pri_s, sizeof(pri_s), "%d", p.priority);
            snprintf(bed_s, sizeof(bed_s), "%d", p.bed_id);
            snprintf(cu_s,  sizeof(cu_s),  "%d", p.care_units);
            char *args[] = {"./patient", id_s, pri_s, bed_s, cu_s, NULL};
            execv("./patient", args);
            perror("[CHILD] execv ./patient failed");
            _exit(1);
        }

        time_now++;
    }
    return NULL;
}

/* ═══════════════════════════════════════════════════════════
 *  THREAD 3: DISCHARGE DISPATCHER
 *  Single owner of DISCHARGE_FIFO read-fd.
 *  Routes each patient_id to the correct nurse's anonymous pipe.
 *  Single owner of the DISCHARGE_FIFO read-fd prevents cross-zone reads.
 * ═══════════════════════════════════════════════════════════ */
static void *dispatcher_thread(void *arg)
{
    (void)arg;
    int fd = open(DISCHARGE_FIFO, O_RDWR | O_NONBLOCK);
    if (fd < 0) { perror("[DISPATCHER] open"); return NULL; }

    while (running) {
        int patient_id = -1;
        ssize_t n = read(fd, &patient_id, sizeof(int));

        if (n == sizeof(int) && patient_id > 0) {
            int routed = 0;
            pthread_mutex_lock(&bed_mutex);
            for (int i = 0; i < MAX_BEDS && !routed; i++) {
                if (shm->bed_patient[i] == patient_id) {
                    int *wp = (i < ICU_END) ? &icu_pipe[1]
                            : (i < ISO_END) ? &iso_pipe[1]
                            :                 &gen_pipe[1];
                    if (write(*wp, &patient_id, sizeof(int)) < 0)
                        perror("[DISPATCHER] pipe write");
                    routed = 1;
                }
            }
            pthread_mutex_unlock(&bed_mutex);
            if (!routed)
                fprintf(stderr, "[DISPATCHER] P%d not in any bed\n",
                        patient_id);
        } else {
            struct timespec ts = {0, 50000000L};
            nanosleep(&ts, NULL);
        }
    }
    close(fd);
    return NULL;
}

/* ═══════════════════════════════════════════════════════════
 *  THREADS 4-6: NURSE  (one per zone, reads own pipe)
 * ═══════════════════════════════════════════════════════════ */
typedef struct {
    int  bed_start;
    int  bed_end;
    int  read_fd;
    char type[16];
} NurseArg;

static void *nurse_thread(void *arg)
{
    NurseArg *na = (NurseArg *)arg;

    while (running) {
        int discharged_id = -1;
        ssize_t n = read(na->read_fd, &discharged_id, sizeof(int));

        if (n == sizeof(int) && discharged_id > 0) {
            pthread_mutex_lock(&bed_mutex);
            int found = 0;
            for (int i = na->bed_start; i < na->bed_end; i++) {
                if (shm->bed_patient[i] == discharged_id) {
                    free_bed(i);
                    free_memory(discharged_id);
                    write_record(discharged_id, NULL, 0, 0, 0, time_now);
                    printf("[NURSE-%s] P%d -> bed %d freed\n",
                           na->type, discharged_id, i);
                    if      (strcmp(na->type, "ICU")       == 0) {
                        sem_post(&sem_icu);
                        printf("[SEMAPHORE] ICU slot released by nurse\n");
                    } else if (strcmp(na->type, "ISOLATION") == 0) {
                        sem_post(&sem_isolation);
                        printf("[SEMAPHORE] Isolation slot released by nurse\n");
                    }
                    printf("[NURSE-%s] Broadcasting bed_freed signal\n", na->type);
                    pthread_cond_broadcast(&bed_freed);
                    found = 1;
                    break;
                }
            }
            if (!found)
                fprintf(stderr, "[NURSE-%s] bed not found for P%d\n",
                        na->type, discharged_id);
            pthread_mutex_unlock(&bed_mutex);
        } else {
            struct timespec ts = {0, 50000000L};
            nanosleep(&ts, NULL);
        }
    }
    return NULL;
}

/* ═══════════════════════════════════════════════════════════
 *  PIPE MODE  — reads ONE patient record from stdin,
 *  admits the patient (fork+exec+wait), writes schedule logs.
 *
 *  Invoked as:
 *    ./scripts/triage.sh Ali 22 9 --pipe | ./admissions --pipe-mode --strategy best
 *
 *  The shell | operator creates an anonymous pipe connecting triage.sh
 *  stdout directly to admissions stdin.
 * ═══════════════════════════════════════════════════════════ */
static int pipe_mode_run(void)
{
    /* ── Shared memory ───────────────────────────────── */
    shm_id = shmget(SHM_KEY, sizeof(SharedMemory), 0666 | IPC_CREAT);
    if (shm_id < 0) { perror("[PIPE] shmget"); return 1; }
    shm = (SharedMemory *)shmat(shm_id, NULL, 0);
    if (shm == (void *)-1) { perror("[PIPE] shmat"); return 1; }
    /* initialise bitmap only if segment is freshly created */
    for (int i = 0; i < MAX_BEDS; i++) {
        if (shm->beds[i] > 1) shm->beds[i] = 0;
        if (shm->bed_patient[i] == 0) shm->bed_patient[i] = -1;
    }

    init_ward();
    init_record_log();

    /* ── Open schedule log ───────────────────────────── */
    log_file = fopen("schedule_log.txt", "a");
    if (log_file) {
        fprintf(log_file,
                "\n=== PIPE MODE ADMISSION ===\n"
                "%-5s %-15s %-8s %-8s %-8s %-8s %-10s\n"
                "-----------------------------------------------------------\n",
                "PID","Name","Arrive","Start","End","Wait","BedType");
        fflush(log_file);
    }

    /* ── Read record from stdin (anonymous pipe) ─────── */
    char buf[256];
    ssize_t n = read(STDIN_FILENO, buf, sizeof(buf) - 1);
    if (n <= 0) {
        fprintf(stderr, "[PIPE] No input received on stdin\n");
        return 1;
    }
    buf[n] = '\0';
    /* strip trailing newline */
    if (n > 0 && buf[n-1] == '\n') buf[--n] = '\0';

    PatientRecord p;
    memset(&p, 0, sizeof(p));

    if (sscanf(buf, "%63[^|]|%d|%d|%d",
               p.name, &p.age, &p.severity, &p.priority) != 4) {
        fprintf(stderr, "[PIPE] Malformed record: '%s'\n", buf);
        return 1;
    }
    if (p.priority < 1 || p.priority > 5) {
        fprintf(stderr, "[PIPE] Invalid priority %d\n", p.priority);
        return 1;
    }

    p.patient_id   = 1;
    p.arrival_time = time(NULL);
    p.care_units   = get_care_units(p.priority);
    p.start_time   = 0;

    printf("[PIPE-RECEPTIONIST] Received: %s age=%d sev=%d pri=%d type=%s\n",
           p.name, p.age, p.severity, p.priority,
           get_bed_type_str(p.priority));

    /* ── Allocate bed ────────────────────────────────── */
    int bed = allocate_bed(p.priority);
    if (bed < 0) {
        fprintf(stderr, "[PIPE] No bed available for priority %d\n", p.priority);
        return 1;
    }
    p.bed_id = bed;
    shm->beds[bed]        = 1;
    shm->bed_patient[bed] = p.patient_id;
    allocate_memory(p.patient_id, p.care_units, get_bed_type_str(p.priority));

    printf("[PIPE-SCHEDULER] %s (P%d) → bed %d (%s)\n",
           p.name, p.patient_id, bed, get_bed_type_str(p.priority));

    /* ── Schedule log entry ──────────────────────────── */
    if (log_file) {
        int burst  = get_burst(p.priority);
        int finish = burst;
        fprintf(log_file,
                "%-5d %-15s %-8d %-8d %-8d %-8d %-10s\n",
                p.patient_id, p.name,
                0, 0, finish, 0,
                get_bed_type_str(p.priority));
        fflush(log_file);
    }

    /* ── mmap record ─────────────────────────────────── */
    write_record(p.patient_id, p.name, p.priority,
                 p.arrival_time, p.arrival_time, -1);

    /* ── fork() + execv() ────────────────────────────── */
    /* Open FIFO in read-write mode for stable dispatcher operation. */
    mkfifo(DISCHARGE_FIFO, 0666);
    int disc_fd = open(DISCHARGE_FIFO, O_RDWR);
    if (disc_fd < 0)
        fprintf(stderr, "[PIPE] Warning: could not open discharge FIFO: %s\n",
                strerror(errno));

    pid_t pid = fork();
    if (pid < 0) {
        perror("[PIPE] fork");
        return 1;
    }
    if (pid == 0) {
        /* child: execv patient_simulator */
        char id_s[12], pri_s[12], bed_s[12], cu_s[12];
        snprintf(id_s,  sizeof(id_s),  "%d", p.patient_id);
        snprintf(pri_s, sizeof(pri_s), "%d", p.priority);
        snprintf(bed_s, sizeof(bed_s), "%d", p.bed_id);
        snprintf(cu_s,  sizeof(cu_s),  "%d", p.care_units);
        char *args[] = {"./patient", id_s, pri_s, bed_s, cu_s, NULL};
        execv("./patient", args);
        perror("[PIPE-CHILD] execv ./patient failed");
        _exit(1);
    }

    printf("[PIPE-SCHEDULER] child PID=%d forked for patient %d\n",
           pid, p.patient_id);

    /* ── Wait for child using WNOHANG polling loop ──────────
     * Non-blocking waitpid is called repeatedly with a short sleep
     * so the parent remains responsive while the patient is treated. */
    int status;
    pid_t wpid;
    do {
        wpid = waitpid(pid, &status, WNOHANG);
        if (wpid == 0) sleep(1);   /* not done yet */
    } while (wpid == 0);

    printf("[PIPE-SCHEDULER] patient %d treatment complete\n", p.patient_id);

    /* drain the discharge FIFO (patient wrote its id there) */
    if (disc_fd >= 0) {
        int tmp;
        read(disc_fd, &tmp, sizeof(int));
        close(disc_fd);
    }

    /* ── Free bed ────────────────────────────────────── */
    free_bed(bed);
    free_memory(p.patient_id);
    write_record(p.patient_id, NULL, 0, 0, 0, 1);

    /* ── FCFS + SJF simulations ──────────────────────── */
    /* populate fcfs queue with this single patient so simulations run */
    fcfs.arr[0] = p;
    fcfs.size   = 1;
    simulate_fcfs();
    simulate_sjf();

    /* ── Cleanup ─────────────────────────────────────── */
    shmdt(shm);
    shmctl(shm_id, IPC_RMID, NULL);
    close_memory_log();
    close_record_log();
    if (log_file) {
        fprintf(log_file, "\n[PIPE MODE] Admission complete.\n");
        fclose(log_file);
    }

    printf("[PIPE] Pipe-mode admission complete for %s\n", p.name);
    return 0;
}

/* ═══════════════════════════════════════════════════════════
 *  MAIN
 * ═══════════════════════════════════════════════════════════ */
int main(int argc, char *argv[])
{
    start_ref = time(NULL);

    /* ── Strategy + pipe-mode ───────────────────────────── */
    strategy = BEST_FIT;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--strategy") == 0 && i + 1 < argc) {
            i++;
            if      (strcmp(argv[i], "first") == 0) strategy = FIRST_FIT;
            else if (strcmp(argv[i], "worst") == 0) strategy = WORST_FIT;
            else                                     strategy = BEST_FIT;
        } else if (strcmp(argv[i], "--pipe-mode") == 0) {
            pipe_mode = 1;
        }
    }
    const char *snames[] = {"BEST_FIT", "FIRST_FIT", "WORST_FIT"};
    printf("Memory strategy: %s%s\n", snames[strategy],
           pipe_mode ? " [PIPE MODE]" : "");

    /* ── Signals (needed in both modes) ─────────────────── */
    struct sigaction sa_chld = {.sa_handler = sigchld_handler,
                                .sa_flags   = SA_RESTART};
    struct sigaction sa_term = {.sa_handler = sigterm_handler,
                                .sa_flags   = 0};
    sigemptyset(&sa_chld.sa_mask);
    sigemptyset(&sa_term.sa_mask);
    sigaction(SIGCHLD, &sa_chld, NULL);
    sigaction(SIGTERM, &sa_term, NULL);
    sigaction(SIGINT,  &sa_term, NULL);

    /* ── Pipe mode: single-patient anonymous-pipe admission ─ */
    if (pipe_mode) {
        return pipe_mode_run();
    }

    /* ── Ward + mmap ────────────────────────────────────── */
    init_ward();
    init_record_log();

    /* ── Shared memory ──────────────────────────────────── */
    shm_id = shmget(SHM_KEY, sizeof(SharedMemory), 0666 | IPC_CREAT);
    if (shm_id < 0) { perror("shmget"); return 1; }
    shm = (SharedMemory *)shmat(shm_id, NULL, 0);
    if (shm == (void *)-1) { perror("shmat"); return 1; }
    memset(shm->beds, 0, sizeof(shm->beds));
    for (int i = 0; i < MAX_BEDS; i++) shm->bed_patient[i] = -1;

    /* ── Semaphores ─────────────────────────────────────── */
    sem_init(&sem_icu,       0, ICU_CAPACITY);
    sem_init(&sem_isolation, 0, ISO_CAPACITY);
    /* Queue capacity sized to handle full stress-test workload */
    sem_init(&sem_queue, 0, MAX_PATIENTS);

    /* ── FIFOs ──────────────────────────────────────────── */
    mkfifo(TRIAGE_FIFO,    0666);
    mkfifo(DISCHARGE_FIFO, 0666);

    /* Open FIFO in read-write mode for stable dispatcher operation. */
    int discharge_writer_fd = open(DISCHARGE_FIFO, O_RDWR);
    if (discharge_writer_fd < 0) {
        perror("[MAIN] FATAL: cannot open discharge FIFO");
        return 1;
    }

    /* ── Anonymous pipes ────────────────────────────────── */
    if (pipe(icu_pipe) < 0 || pipe(iso_pipe) < 0 || pipe(gen_pipe) < 0) {
        perror("[MAIN] pipe"); return 1;
    }

    /* ── Schedule log header ────────────────────────────── */
    log_file = fopen("schedule_log.txt", "w");
    if (log_file) {
        fprintf(log_file,
                "=== PRIORITY SCHEDULING LOG ===\n"
                "Admission Order (by priority):\n"
                "  (patients listed below as they are admitted)\n\n"
                "%-5s %-15s %-8s %-8s %-8s %-8s %-10s\n"
                "-----------------------------------------------------------\n",
                "PID","Name","Arrive","Start","End","Wait","BedType");
        fflush(log_file);
    }

    printf("Admissions running...\n");
    printf("Beds: ICU(0-3) ISOLATION(4-7) GENERAL(8-19)\n");

    /* ── Nurse args ─────────────────────────────────────── */
    static NurseArg na_icu = {ICU_START, ICU_END, 0, "ICU"      };
    static NurseArg na_iso = {ISO_START, ISO_END, 0, "ISOLATION"};
    static NurseArg na_gen = {GEN_START, GEN_END, 0, "GENERAL"  };
    na_icu.read_fd = icu_pipe[0];
    na_iso.read_fd = iso_pipe[0];
    na_gen.read_fd = gen_pipe[0];

    pthread_t t_rec, t_sched, t_disp;
    pthread_t t_nurse_icu, t_nurse_iso, t_nurse_gen;

    pthread_create(&t_rec,       NULL, receptionist_thread, NULL);
    pthread_create(&t_sched,     NULL, scheduler_thread,    NULL);
    pthread_create(&t_disp,      NULL, dispatcher_thread,   NULL);
    pthread_create(&t_nurse_icu, NULL, nurse_thread,        &na_icu);
    pthread_create(&t_nurse_iso, NULL, nurse_thread,        &na_iso);
    pthread_create(&t_nurse_gen, NULL, nurse_thread,        &na_gen);

    pthread_join(t_rec,       NULL);
    pthread_join(t_sched,     NULL);
    pthread_join(t_disp,      NULL);
    pthread_join(t_nurse_icu, NULL);
    pthread_join(t_nurse_iso, NULL);
    pthread_join(t_nurse_gen, NULL);

    /* ── Post-run simulations ───────────────────────────── */
    /* Priority scheduling averages */
    if (log_file && fcfs.size > 0) {
        double p_wait = 0, p_turn = 0;
        int clk = 0;
        /* sort a copy by priority for the admission order line */
        PatientRecord prio_copy[MAX_PATIENTS];
        int n = fcfs.size;
        memcpy(prio_copy, fcfs.arr, (size_t)n * sizeof(PatientRecord));
        /* build admission order string */
        fprintf(log_file, "\nAdmission Order (priority-sorted):\n");
        /* simple selection sort for display */
        PatientRecord tmp_sorted[MAX_PATIENTS];
        memcpy(tmp_sorted, fcfs.arr, (size_t)n * sizeof(PatientRecord));
        for (int i = 0; i < n - 1; i++)
            for (int j = i+1; j < n; j++)
                if (tmp_sorted[j].priority < tmp_sorted[i].priority) {
                    PatientRecord t = tmp_sorted[i];
                    tmp_sorted[i]   = tmp_sorted[j];
                    tmp_sorted[j]   = t;
                }
        for (int i = 0; i < n; i++) {
            fprintf(log_file, "P%d", tmp_sorted[i].patient_id);
            if (i < n-1) fprintf(log_file, " -> ");
        }
        fprintf(log_file, "\n");

        /* compute averages using fcfs order (arrival order) */
        for (int i = 0; i < n; i++) {
            int arrive = (int)(fcfs.arr[i].arrival_time - start_ref);
            if (clk < arrive) clk = arrive;
            int wait  = clk - arrive;
            int burst = get_burst(fcfs.arr[i].priority);
            p_wait   += wait;
            p_turn   += (clk + burst - arrive);
            clk      += burst;
        }
        fprintf(log_file,
                "\nAverage Waiting Time:     %.2f sec\n"
                "Average Turnaround Time:  %.2f sec\n",
                p_wait / n, p_turn / n);
        fflush(log_file);
    }
    simulate_fcfs();
    simulate_sjf();

    /* ── Cleanup ────────────────────────────────────────── */
    sem_destroy(&sem_icu);
    sem_destroy(&sem_isolation);
    sem_destroy(&sem_queue);

    close(discharge_writer_fd);
    close(icu_pipe[0]); close(icu_pipe[1]);
    close(iso_pipe[0]); close(iso_pipe[1]);
    close(gen_pipe[0]); close(gen_pipe[1]);

    shmdt(shm);
    shmctl(shm_id, IPC_RMID, NULL);

    close_memory_log();
    close_record_log();
    if (log_file) fclose(log_file);

    printf("[ADM] Shutdown complete.\n");
    return 0;
}
