/* Group 07 | Section 4E
 * Members: M.Sumair (24F-0768), Rao Tabeed (24F-0503)
 */
#ifndef MEMORY_MANAGER_H
#define MEMORY_MANAGER_H

/* ── Ward memory constants ──────────────────────────────────── */
/* ICU: 4 beds × 3 units = 12
 * ISO: 4 beds × 2 units =  8
 * GEN:12 beds × 1 unit  = 12
 * Total                 = 32 */
#define TOTAL_UNITS      32
#define MAX_PARTITIONS   50
#define PAGE_SIZE        2          /* care units per page       */

/* ── Allocation strategy IDs ────────────────────────────────── */
#define BEST_FIT         0
#define FIRST_FIT        1
#define WORST_FIT        2

/*
 * Partition — one contiguous block in the simulated ward memory.
 */
typedef struct {
    int  partition_id;
    int  start_unit;
    int  size;
    int  is_free;
    int  patient_id;
    char bed_type[16];
} Partition;

/*
 * Ward — the entire ward modelled as a contiguous memory block.
 */
typedef struct {
    Partition partitions[MAX_PARTITIONS];
    int       count;
    int       total_units;
} Ward;

/* Shared state (defined in memory_manager.c) */
extern Ward ward;
extern int  strategy;

/* ── Public API ─────────────────────────────────────────────── */
void init_ward(void);
int  allocate_memory(int patient_id, int units, const char *bed_type);
void free_memory(int patient_id);
void paging_report(int patient_id, int units);
void log_fragmentation(const char *event);
void print_ward_map(void);
void close_memory_log(void);

#endif /* MEMORY_MANAGER_H */
