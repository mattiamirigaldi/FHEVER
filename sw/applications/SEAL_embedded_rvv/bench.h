/**
 * @file bench.h
 * @brief Measurement and reporting framework of the SEAL_embedded_rvv benchmark.
 *
 * Every benchmark produces one or more result rows. A row compares the scalar
 * SEAL-Embedded implementation against the RVV (Vicuna) implementation of the
 * same operation on the same inputs:
 *
 *   RES,<vlen>,<lmul>,<group>,<name>,<n>,<scalar_cyc>,<rvv_cyc>,
 *       <scalar_instret>,<rvv_instret>,<scalar_spread>,<rvv_spread>,<status>
 *
 * The RES lines are what scripts/bench_to_md.py parses. A human-readable
 * summary table is printed at the end of the run.
 */
#ifndef BENCH_H
#define BENCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bench_config.h"

/* ------------------------------------------------------------------------- */
/* Hardware counters (64 bit: mcycle/mcycleh, minstret/minstreth)            */
/* ------------------------------------------------------------------------- */

typedef struct
{
    uint64_t cycles;   /* clock cycles                                       */
    uint64_t instret;  /* instructions retired by the host CPU (CV32E40X).
                          A vector instruction offloaded to Vicuna counts as 1. */
} bench_cnt_t;

/* Reads both counters. Not inlined on purpose: it is called at every
   measurement point, and its (constant) cost is calibrated and subtracted. */
bench_cnt_t bench_now(void);

/* Elapsed counters between two bench_now() calls, minus the measurement
   overhead calibrated by bench_init(). */
bench_cnt_t bench_elapsed(bench_cnt_t start, bench_cnt_t stop);

/* ------------------------------------------------------------------------- */
/* Repeated measurement: minimum over BENCH_REPS runs                        */
/* ------------------------------------------------------------------------- */

typedef struct
{
    bench_cnt_t min;     /* best run                         */
    uint64_t    spread;  /* max - min cycles over the runs   */
} bench_meas_t;

void bench_meas_reset(bench_meas_t *m);
void bench_meas_add(bench_meas_t *m, bench_cnt_t sample);

/**
 * Measures `run` BENCH_REPS times. `setup` runs before each repetition and is
 * not timed (use it to restore inputs of in-place kernels).
 */
#define BENCH_MEASURE(meas, setup, run)                                   \
    do                                                                    \
    {                                                                     \
        bench_meas_reset(&(meas));                                        \
        _Pragma("GCC unroll 1") /* keep code size small (ram0 is 64 KB) */ \
        for (int bench_rep_ = 0; bench_rep_ < BENCH_REPS; bench_rep_++)   \
        {                                                                 \
            setup;                                                        \
            bench_cnt_t bench_t0_ = bench_now();                          \
            run;                                                          \
            bench_cnt_t bench_t1_ = bench_now();                          \
            bench_meas_add(&(meas), bench_elapsed(bench_t0_, bench_t1_)); \
        }                                                                 \
    } while (0)

/* ------------------------------------------------------------------------- */
/* Results                                                                   */
/* ------------------------------------------------------------------------- */

typedef enum
{
    BENCH_PASS = 0,  /* RVV output identical to the scalar output            */
    BENCH_FAIL,      /* outputs differ                                       */
    BENCH_INFO,      /* informative row (e.g. step that is scalar in both)   */
    BENCH_SKIP,      /* could not run (e.g. out of memory)                   */
} bench_status_t;

/* Records a result row and prints its RES line. `group` is e.g. "kernel",
   "sym_step", "sym_total"; `name` identifies the operation. */
void bench_report(const char *group, const char *name, uint32_t n, const bench_meas_t *scalar,
                  const bench_meas_t *rvv, bench_status_t status);

/* Reports the per-step breakdown of an end-to-end run: one row per step.
   Steps with vectorized[i] == true get PASS/FAIL from `ok` (the output check of
   the whole run); steps that are scalar in both versions are INFO rows. */
void bench_report_steps(const char *group, const char *const *names, const bool *vectorized,
                        int nsteps, uint32_t n, const bench_cnt_t *scalar, const bench_cnt_t *rvv,
                        bool ok);

/* Accumulates b into a. */
static inline void bench_cnt_add(bench_cnt_t *a, bench_cnt_t b)
{
    a->cycles += b.cycles;
    a->instret += b.instret;
}

/* Times one step of a profiled flow and accumulates it into acc[idx]. */
#define BENCH_STEP(acc, idx, call)                                \
    do                                                            \
    {                                                             \
        bench_cnt_t bench_s0_ = bench_now();                      \
        call;                                                     \
        bench_cnt_t bench_s1_ = bench_now();                      \
        bench_cnt_add(&(acc)[idx], bench_elapsed(bench_s0_, bench_s1_)); \
    } while (0)

/* Accumulates a measurement (sum of the minima, sum of the spreads). */
static inline void bench_meas_accumulate(bench_meas_t *acc, const bench_meas_t *m)
{
    bench_cnt_add(&acc->min, m->min);
    acc->spread += m->spread;
}

/* Memory used by one NTT variant at ring degree n, printed as
     MEM,<vlen>,<lmul>,<variant>,<n>,<tables_B>,<buffers_B>,<static_B>
   tables: twiddle tables (RAM), buffers: extra work buffers, static: static
   arrays. Code size is added by scripts/bench_to_md.py from the ELF. */
void bench_report_mem(const char *variant, uint32_t n, uint32_t tables, uint32_t buffers,
                      uint32_t statics);

/* Prints the summary table of all rows reported so far. Returns the number of
   FAIL rows. */
int bench_summary(void);

/* ------------------------------------------------------------------------- */
/* Helpers                                                                   */
/* ------------------------------------------------------------------------- */

/* FNV-1a hash over nwords 32-bit words: compares outputs without keeping a
   copy (the heap is too small for a second set of buffers at N = 4096). */
uint64_t bench_hash(const void *p, size_t nwords);

/* Enables the counters, prints the configuration, calibrates the overhead. */
void bench_init(void);

uint32_t bench_vlen_bits(void);  /* VLEN of the vector unit, in bits           */
uint32_t bench_lmul(void);       /* LMUL the RVV kernels were compiled with    */
size_t   bench_default_nprimes(size_t n);

/* Deterministic pseudo-random generator for kernel inputs (xorshift32). */
uint32_t bench_rand(void);
void     bench_rand_poly(uint32_t *p, size_t n, uint32_t q);  /* values in [0, q) */

/* Compares two polynomials. On mismatch prints the first differing index and
   returns false. */
bool bench_check(const char *what, const uint32_t *ref, const uint32_t *got, size_t n);

/* Prints an unsigned 64-bit integer (printf's %llu is not reliable here). */
void bench_print_u64(uint64_t v);

#endif /* BENCH_H */
