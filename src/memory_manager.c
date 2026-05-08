/* Group 07 | Section 4E
 * Members: M.Sumair (24F-0768), Rao Tabeed (24F-0503)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "memory_manager.h"

Ward  ward;
FILE *mem_log;
int   strategy = BEST_FIT;

/* ── Helpers ─────────────────────────────────────────────────── */

static int total_free(void)
{
    int total = 0;
    for (int i = 0; i < ward.count; i++)
        if (ward.partitions[i].is_free)
            total += ward.partitions[i].size;
    return total;
}

static int largest_free(void)
{
    int best = 0;
    for (int i = 0; i < ward.count; i++)
        if (ward.partitions[i].is_free && ward.partitions[i].size > best)
            best = ward.partitions[i].size;
    return best;
}

/* ── Public: initialise ward and open log ────────────────────── */

void init_ward(void)
{
    ward.total_units               = TOTAL_UNITS;
    ward.count                     = 1;
    ward.partitions[0].partition_id = 0;
    ward.partitions[0].start_unit   = 0;
    ward.partitions[0].size         = TOTAL_UNITS;
    ward.partitions[0].is_free      = 1;
    ward.partitions[0].patient_id   = -1;
    strcpy(ward.partitions[0].bed_type, "NONE");

    mem_log = fopen("memory_log.txt", "w");
    if (!mem_log) {
        perror("[MEM] fopen memory_log.txt");
        return;
    }
    fprintf(mem_log,
        "%-22s %-10s %-10s %-10s %-10s\n",
        "Event", "TotalFree", "Largest", "Frag%", "Time");
    fprintf(mem_log,
        "--------------------------------------------------------------\n");
    fflush(mem_log);
}

/* ── Public: print current ward layout ──────────────────────── */

void print_ward_map(void)
{
    printf("[WARD MAP] ");
    for (int i = 0; i < ward.count; i++) {
        if (ward.partitions[i].is_free)
            printf("[FREE:%d] ", ward.partitions[i].size);
        else
            printf("[P%d:%d:%s] ",
                   ward.partitions[i].patient_id,
                   ward.partitions[i].size,
                   ward.partitions[i].bed_type);
    }
    printf("\n");
}

/* ── Public: log and print fragmentation statistics ─────────── */

void log_fragmentation(const char *event)
{
    int   tf   = total_free();
    int   lf   = largest_free();
    float frag = 0.0f;

    if (tf > 0)
        frag = (1.0f - (float)lf / (float)tf) * 100.0f;

    time_t now = time(NULL);
    char   tstr[32];
    strftime(tstr, sizeof(tstr), "%H:%M:%S", localtime(&now));

    if (mem_log) {
        fprintf(mem_log, "%-22s %-10d %-10d %-10.2f %-10s\n",
                event, tf, lf, frag, tstr);
        fflush(mem_log);
    }

    printf("[FRAG] TotalFree=%d  Largest=%d  ExternalFrag=%.2f%%\n",
           tf, lf, frag);
}

/* ── Public: allocate care units using selected strategy ─────── */

int allocate_memory(int patient_id, int units, const char *bed_type)
{
    int chosen = -1;

    if (strategy == BEST_FIT) {
        int best_size = TOTAL_UNITS + 1;
        for (int i = 0; i < ward.count; i++) {
            if (ward.partitions[i].is_free &&
                ward.partitions[i].size >= units &&
                ward.partitions[i].size < best_size) {
                best_size = ward.partitions[i].size;
                chosen    = i;
            }
        }
    } else if (strategy == FIRST_FIT) {
        for (int i = 0; i < ward.count; i++) {
            if (ward.partitions[i].is_free &&
                ward.partitions[i].size >= units) {
                chosen = i;
                break;
            }
        }
    } else if (strategy == WORST_FIT) {
        int worst_size = -1;
        for (int i = 0; i < ward.count; i++) {
            if (ward.partitions[i].is_free &&
                ward.partitions[i].size >= units &&
                ward.partitions[i].size > worst_size) {
                worst_size = ward.partitions[i].size;
                chosen     = i;
            }
        }
    }

    if (chosen == -1) {
        printf("[MEM] ERROR: No space for patient %d (needs %d units)\n",
               patient_id, units);
        return -1;
    }

    /* Split partition if leftover space exists */
    int leftover = ward.partitions[chosen].size - units;
    if (leftover > 0 && ward.count < MAX_PARTITIONS) {
        /* Shift partitions right to make room */
        for (int i = ward.count; i > chosen + 1; i--)
            ward.partitions[i] = ward.partitions[i - 1];
        ward.count++;

        ward.partitions[chosen + 1].partition_id = ward.count;
        ward.partitions[chosen + 1].start_unit   =
            ward.partitions[chosen].start_unit + units;
        ward.partitions[chosen + 1].size         = leftover;
        ward.partitions[chosen + 1].is_free      = 1;
        ward.partitions[chosen + 1].patient_id   = -1;
        strcpy(ward.partitions[chosen + 1].bed_type, "NONE");
    }

    /* Mark chosen partition as occupied */
    ward.partitions[chosen].size       = units;
    ward.partitions[chosen].is_free    = 0;
    ward.partitions[chosen].patient_id = patient_id;
    strncpy(ward.partitions[chosen].bed_type, bed_type, 15);
    ward.partitions[chosen].bed_type[15] = '\0';

    printf("[MEM] Patient %d allocated %d units at start=%d (%s)\n",
           patient_id, units,
           ward.partitions[chosen].start_unit, bed_type);

    print_ward_map();
    log_fragmentation("ALLOCATE");
    paging_report(patient_id, units);
    return chosen;
}

/* ── Public: free units and coalesce adjacent free blocks ────── */

void free_memory(int patient_id)
{
    int i;
    for (i = 0; i < ward.count; i++) {
        if (ward.partitions[i].patient_id == patient_id)
            break;
    }
    if (i == ward.count) {
        printf("[MEM] WARNING: patient %d not found in ward\n", patient_id);
        return;
    }

    printf("[MEM] Before coalesce: ");
    print_ward_map();

    /* Mark partition free */
    ward.partitions[i].is_free    = 1;
    ward.partitions[i].patient_id = -1;
    strcpy(ward.partitions[i].bed_type, "NONE");

    /* Right-coalesce: merge with next if also free */
    if (i + 1 < ward.count && ward.partitions[i + 1].is_free) {
        ward.partitions[i].size += ward.partitions[i + 1].size;
        for (int j = i + 1; j < ward.count - 1; j++)
            ward.partitions[j] = ward.partitions[j + 1];
        ward.count--;
        /* Clear unused partition slot */
        memset(&ward.partitions[ward.count], 0, sizeof(Partition));
        ward.partitions[ward.count].is_free    = 1;
        ward.partitions[ward.count].patient_id = -1;
    }

    /* Left-coalesce: merge with previous if also free */
    if (i - 1 >= 0 && ward.partitions[i - 1].is_free) {
        ward.partitions[i - 1].size += ward.partitions[i].size;
        for (int j = i; j < ward.count - 1; j++)
            ward.partitions[j] = ward.partitions[j + 1];
        ward.count--;
        /* Clear unused partition slot */
        memset(&ward.partitions[ward.count], 0, sizeof(Partition));
        ward.partitions[ward.count].is_free    = 1;
        ward.partitions[ward.count].patient_id = -1;
    }

    printf("[MEM] After  coalesce: ");
    print_ward_map();
    log_fragmentation("FREE");
}

/* ── Public: paging simulation — internal fragmentation ──────── */

void paging_report(int patient_id, int units)
{
    int pages_used    = (units + PAGE_SIZE - 1) / PAGE_SIZE;
    int internal_frag = (pages_used * PAGE_SIZE) - units;

    printf("[PAGING] Patient %d: needs=%d units, pages=%d (size=%d)"
           ", internal_frag=%d units\n",
           patient_id, units, pages_used, PAGE_SIZE, internal_frag);

    if (mem_log) {
        fprintf(mem_log, "[PAGING] P%d pages=%d internal_frag=%d\n",
                patient_id, pages_used, internal_frag);
        fflush(mem_log);
    }
}

/* ── Public: close memory log file ──────────────────────────── */

void close_memory_log(void)
{
    if (mem_log) {
        fclose(mem_log);
        mem_log = NULL;
    }
}
