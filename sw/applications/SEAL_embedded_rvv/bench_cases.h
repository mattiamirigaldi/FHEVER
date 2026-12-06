/**
 * @file bench_cases.h
 * @brief Benchmark cases of SEAL_embedded_rvv.
 */
#ifndef BENCH_CASES_H
#define BENCH_CASES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "defines.h"
#include "parameters.h"

/* Kernel benchmarks (bench_kernels.c): each kernel on random inputs, first
   prime of the modulus chain. `select` is the BENCH_SEL_* mask. */
void bench_kernels(size_t n, size_t nprimes, uint32_t select);

/* End-to-end benchmarks: full encryption over all primes, plus a per-step
   breakdown. (bench_e2e_sym.c, bench_e2e_asym.c) */
void bench_e2e_sym(size_t n, size_t nprimes);
void bench_e2e_asym(size_t n, size_t nprimes);

/* Times ckks_encode_base once (bench_e2e_sym.c). Encoding is scalar floating
   point code, so it costs the same on every vector configuration. */
void bench_encode(size_t n, size_t nprimes);

/* Integer plaintext for the end-to-end benchmarks: encodes a message with
   ckks_encode_base (BENCH_ENCODE=1, timed once, reported if `report`) or fills
   conj_vals_int with deterministic random values (BENCH_ENCODE=0). */
bool bench_e2e_plaintext(const Parms *parms, flpt *v, uint16_t *index_map,
                         double complex *ifft_roots, double complex *conj_vals,
                         int64_t *conj_vals_int, bool report);

/* Scalar profile of the library (bench_profile.c, used by
   scripts/seal_benchmark/seal_embedded_profile.sh): encoding steps, and the
   per-message sampling of the symmetric and asymmetric flows. */
void bench_profile_encode(size_t n, size_t nprimes);
void bench_profile_sample_sym(size_t n, size_t nprimes);
void bench_profile_sample_asym(size_t n, size_t nprimes);

#endif /* BENCH_CASES_H */
