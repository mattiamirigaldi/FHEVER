/**
 * @file main.c
 * @brief SEAL_embedded_rvv: benchmark of the RVV implementation of
 *        SEAL-Embedded's CKKS encryption against the scalar library.
 *
 * What runs is set in bench_config.h. See README.md for the build/run flow and
 * the results.
 */
#include <stdio.h>

#include "bench.h"
#include "bench_cases.h"

int main(void)
{
    printf("\n=== SEAL_embedded_rvv benchmark ===\n");
    bench_init();

    const size_t n       = BENCH_N;
    const size_t nprimes = BENCH_NPRIMES ? BENCH_NPRIMES : bench_default_nprimes(n);

    if (BENCH_SELECT & (BENCH_SEL_KERNELS | BENCH_SEL_NTT_VARIANTS | BENCH_SEL_POLY_MUL_SHOUP))
        bench_kernels(n, nprimes, BENCH_SELECT);
    if (BENCH_SELECT & BENCH_SEL_ENCRYPT_SYM) bench_e2e_sym(n, nprimes);
    if (BENCH_SELECT & BENCH_SEL_ENCRYPT_ASYM) bench_e2e_asym(n, nprimes);
    if (BENCH_SELECT & BENCH_SEL_ENCODE) bench_encode(n, nprimes);
    if (BENCH_SELECT & BENCH_SEL_PROF_ENCODE) bench_profile_encode(n, nprimes);
    if (BENCH_SELECT & BENCH_SEL_PROF_SAMPLE_SYM) bench_profile_sample_sym(n, nprimes);
    if (BENCH_SELECT & BENCH_SEL_PROF_SAMPLE_ASYM) bench_profile_sample_asym(n, nprimes);

    return bench_summary() ? 1 : 0;
}
