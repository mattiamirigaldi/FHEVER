/**
 * @file bench.c
 * @brief Measurement and reporting framework of the SEAL_embedded_rvv benchmark.
 */
#include "bench.h"

#include <stdio.h>
#include <string.h>

#include "rvv.h"

/* ------------------------------------------------------------------------- */
/* Counters                                                                  */
/* ------------------------------------------------------------------------- */

static bench_cnt_t s_overhead;

static inline uint64_t rd_mcycle(void)
{
    uint32_t hi, lo, hi2;
    do
    {
        __asm__ volatile("csrr %0, mcycleh" : "=r"(hi));
        __asm__ volatile("csrr %0, mcycle" : "=r"(lo));
        __asm__ volatile("csrr %0, mcycleh" : "=r"(hi2));
    } while (hi != hi2);
    return ((uint64_t)hi << 32) | lo;
}

static inline uint64_t rd_minstret(void)
{
    uint32_t hi, lo, hi2;
    do
    {
        __asm__ volatile("csrr %0, minstreth" : "=r"(hi));
        __asm__ volatile("csrr %0, minstret" : "=r"(lo));
        __asm__ volatile("csrr %0, minstreth" : "=r"(hi2));
    } while (hi != hi2);
    return ((uint64_t)hi << 32) | lo;
}

__attribute__((noinline)) bench_cnt_t bench_now(void)
{
    bench_cnt_t c;
    c.cycles  = rd_mcycle();
    c.instret = rd_minstret();
    return c;
}  /* cost of an empty bench_now()..bench_now() */

bench_cnt_t bench_elapsed(bench_cnt_t start, bench_cnt_t stop)
{
    bench_cnt_t d;
    d.cycles  = stop.cycles - start.cycles;
    d.instret = stop.instret - start.instret;
    d.cycles  = (d.cycles > s_overhead.cycles) ? d.cycles - s_overhead.cycles : 0;
    d.instret = (d.instret > s_overhead.instret) ? d.instret - s_overhead.instret : 0;
    return d;
}

void bench_meas_reset(bench_meas_t *m)
{
    m->min.cycles  = UINT64_MAX;
    m->min.instret = UINT64_MAX;
    m->spread      = 0;
}

void bench_meas_add(bench_meas_t *m, bench_cnt_t sample)
{
    /* The spread is tracked as (max - min); keep the max in a hidden way:
       spread + min == max. */
    uint64_t max = (m->min.cycles == UINT64_MAX) ? sample.cycles : m->min.cycles + m->spread;
    if (sample.cycles > max) max = sample.cycles;
    if (sample.cycles < m->min.cycles) m->min = sample;
    m->spread = max - m->min.cycles;
}

/* ------------------------------------------------------------------------- */
/* Printing                                                                  */
/* ------------------------------------------------------------------------- */

static void u64_to_str(uint64_t v, char *buf)
{
    char tmp[21];
    int i = 0;
    do
    {
        tmp[i++] = (char)('0' + (v % 10));
        v /= 10;
    } while (v);
    int j = 0;
    while (i) buf[j++] = tmp[--i];
    buf[j] = '\0';
}

void bench_print_u64(uint64_t v)
{
    char buf[21];
    u64_to_str(v, buf);
    printf("%s", buf);
}

/* speedup = scalar / rvv, printed with two decimals, e.g. "12.34" */
static void speedup_to_str(uint64_t scalar, uint64_t rvv, char *buf)
{
    if (rvv == 0 || scalar == 0)
    {
        strcpy(buf, "-");
        return;
    }
    uint64_t x100 = (scalar * 100 + rvv / 2) / rvv;
    char ip[21];
    u64_to_str(x100 / 100, ip);
    unsigned frac = (unsigned)(x100 % 100);
    sprintf(buf, "%s.%02u", ip, frac);
}

static const char *status_str(bench_status_t s)
{
    switch (s)
    {
        case BENCH_PASS: return "PASS";
        case BENCH_FAIL: return "FAIL";
        case BENCH_INFO: return "INFO";
        default: return "SKIP";
    }
}

/* ------------------------------------------------------------------------- */
/* Results                                                                   */
/* ------------------------------------------------------------------------- */

#define BENCH_MAX_ROWS 64

typedef struct
{
    const char *group;
    const char *name;
    uint32_t n;
    bench_meas_t scalar;
    bench_meas_t rvv;
    bench_status_t status;
} bench_row_t;

static bench_row_t s_rows[BENCH_MAX_ROWS];
static int s_nrows;

static const bench_meas_t s_empty = {{0, 0}, 0};

void bench_report(const char *group, const char *name, uint32_t n, const bench_meas_t *scalar,
                  const bench_meas_t *rvv, bench_status_t status)
{
    if (!scalar) scalar = &s_empty;
    if (!rvv) rvv = &s_empty;

    if (s_nrows < BENCH_MAX_ROWS)
    {
        bench_row_t *r = &s_rows[s_nrows++];
        r->group       = group;
        r->name        = name;
        r->n           = n;
        r->scalar      = *scalar;
        r->rvv         = *rvv;
        r->status      = status;
    }

    char sc[21], rc[21], si[21], ri[21], ss[21], rs[21];
    u64_to_str(scalar->min.cycles, sc);
    u64_to_str(rvv->min.cycles, rc);
    u64_to_str(scalar->min.instret, si);
    u64_to_str(rvv->min.instret, ri);
    u64_to_str(scalar->spread, ss);
    u64_to_str(rvv->spread, rs);
    printf("RES,%u,%u,%s,%s,%u,%s,%s,%s,%s,%s,%s,%s\n", (unsigned)bench_vlen_bits(),
           (unsigned)bench_lmul(), group, name, (unsigned)n, sc, rc, si, ri, ss, rs,
           status_str(status));
}

void bench_report_steps(const char *group, const char *const *names, const bool *vectorized,
                        int nsteps, uint32_t n, const bench_cnt_t *scalar, const bench_cnt_t *rvv,
                        bool ok)
{
    for (int i = 0; i < nsteps; i++)
    {
        bench_meas_t ms = {scalar[i], 0};
        bench_meas_t mr = {rvv[i], 0};
        bench_status_t st = vectorized[i] ? (ok ? BENCH_PASS : BENCH_FAIL) : BENCH_INFO;
        bench_report(group, names[i], n, &ms, &mr, st);
    }
}

void bench_report_mem(const char *variant, uint32_t n, uint32_t tables, uint32_t buffers,
                      uint32_t statics)
{
    printf("MEM,%u,%u,%s,%u,%u,%u,%u\n", (unsigned)bench_vlen_bits(), (unsigned)bench_lmul(),
           variant, (unsigned)n, (unsigned)tables, (unsigned)buffers, (unsigned)statics);
}

int bench_summary(void)
{
    int fails = 0;
    printf("\n================================ SUMMARY ================================\n");
    printf("VLEN=%u bits, LMUL=%u, reps=%d (min reported), cycles exclude counter overhead\n",
           (unsigned)bench_vlen_bits(), (unsigned)bench_lmul(), BENCH_REPS);
    printf("%-10s %-26s %5s %12s %12s %8s %6s\n", "group", "name", "n", "scalar_cyc", "rvv_cyc",
           "speedup", "status");
    for (int i = 0; i < s_nrows; i++)
    {
        const bench_row_t *r = &s_rows[i];
        char sc[21], rc[21], sp[24];
        u64_to_str(r->scalar.min.cycles, sc);
        u64_to_str(r->rvv.min.cycles, rc);
        if (r->status == BENCH_PASS || r->status == BENCH_FAIL)
            speedup_to_str(r->scalar.min.cycles, r->rvv.min.cycles, sp);
        else
            strcpy(sp, "-");
        printf("%-10s %-26s %5u %12s %12s %8s %6s\n", r->group, r->name, (unsigned)r->n, sc, rc,
               sp, status_str(r->status));
        if (r->status == BENCH_FAIL) fails++;
    }
    printf("=========================================================================\n");
    /* Heap high-water mark: newlib-nano's malloc never gives memory back to
       sbrk, so the current break is the peak. Used to size heap_size in
       configs/seal_embedded.hjson. */
    extern char __heap_start[], __heap_end[];
    extern void *_sbrk(ptrdiff_t incr);
    printf("HEAP,%u,%u\n", (unsigned)((char *)_sbrk(0) - __heap_start),
           (unsigned)(__heap_end - __heap_start));
    printf("%s: %d row(s) failed\n", fails ? "BENCH FAILED" : "BENCH PASSED", fails);
    return fails;
}

/* ------------------------------------------------------------------------- */
/* Helpers                                                                   */
/* ------------------------------------------------------------------------- */

uint64_t bench_hash(const void *p, size_t nwords)
{
    const uint32_t *w = (const uint32_t *)p;
    uint64_t h        = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < nwords; i++) h = (h ^ w[i]) * 0x100000001b3ull;
    return h;
}

/* 0 in scalar-only builds: they must not execute any vector instruction, so
   that they also run on a core without vector unit (CVE2, RV32VX = 0). */
uint32_t bench_vlen_bits(void)
{
#if BENCH_SCALAR_ONLY
    return 0;
#else
    return (uint32_t)(rvv_vlmax_e32m1() * 32);
#endif
}

uint32_t bench_lmul(void) { return RVV_LMUL; }

size_t bench_default_nprimes(size_t n)
{
    switch (n)
    {
        case 1024: return 1;
        case 2048: return 1;
        case 4096: return 3;
        case 8192: return 6;
        default: return 13;
    }
}

static uint32_t s_rand_state = BENCH_SEED;

uint32_t bench_rand(void)
{
    uint32_t x = s_rand_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rand_state = x;
    return x;
}

void bench_rand_poly(uint32_t *p, size_t n, uint32_t q)
{
    for (size_t i = 0; i < n; i++) p[i] = bench_rand() % q;
}

bool bench_check(const char *what, const uint32_t *ref, const uint32_t *got, size_t n)
{
    for (size_t i = 0; i < n; i++)
    {
        if (ref[i] != got[i])
        {
            printf("MISMATCH %s: index %u: scalar=%u rvv=%u\n", what, (unsigned)i,
                   (unsigned)ref[i], (unsigned)got[i]);
            return false;
        }
    }
    return true;
}

void bench_init(void)
{
    /* Enable mcycle (bit 0) and minstret (bit 2). */
    uint32_t mask = 0x5;
    __asm__ volatile("csrc 0x320, %0" ::"r"(mask));  /* mcountinhibit */

    /* Calibrate the cost of the measurement itself. */
    s_overhead.cycles  = 0;
    s_overhead.instret = 0;
    bench_cnt_t best   = {UINT64_MAX, UINT64_MAX};
    for (int i = 0; i < 8; i++)
    {
        bench_cnt_t t0 = bench_now();
        bench_cnt_t t1 = bench_now();
        bench_cnt_t d  = bench_elapsed(t0, t1);
        if (d.cycles < best.cycles) best = d;
    }
    s_overhead = best;

    printf("CFG,vlen=%u,lmul=%u,n=%u,reps=%d,overhead_cyc=%u,ntt=%s\n", (unsigned)bench_vlen_bits(),
           (unsigned)bench_lmul(), (unsigned)BENCH_N, BENCH_REPS, (unsigned)s_overhead.cycles,
           RVV_NTT_NAME);
}
