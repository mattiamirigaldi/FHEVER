/**
 * @file bench_config.h
 * @brief What the SEAL_embedded_rvv benchmark runs, and how.
 *
 * Every setting can be overridden from the command line, e.g.
 *   make app PROJECT=SEAL_embedded_rvv TARGET=zcu104 ARCH=rv32imczve32x_zicsr \
 *            COMPILER_FLAGS="-DBENCH_SELECT=BENCH_SEL_NTT -DBENCH_N=1024"
 */
#ifndef BENCH_CONFIG_H
#define BENCH_CONFIG_H

/* ---------------------------------------------------------------------------
 * Which benchmarks to run (bit mask). Combine with |.
 * ------------------------------------------------------------------------- */
#define BENCH_SEL_POLY_ADD_MOD   (1u << 0)  /* kernel: c = a + b mod q            */
#define BENCH_SEL_POLY_NEG_MOD   (1u << 1)  /* kernel: c = -a mod q               */
#define BENCH_SEL_POLY_MUL_MOD   (1u << 2)  /* kernel: c = a * b mod q (Barrett)  */
#define BENCH_SEL_NTT_SHOUP      (1u << 3)  /* kernel: Shoup twiddle table        */
#define BENCH_SEL_NTT            (1u << 4)  /* kernel: negacyclic forward NTT     */
#define BENCH_SEL_ENCRYPT_SYM    (1u << 5)  /* full ckks_encode_encrypt_sym       */
#define BENCH_SEL_ENCRYPT_ASYM   (1u << 6)  /* full ckks_encode_encrypt_asym      */
#define BENCH_SEL_ENCODE         (1u << 7)  /* ckks_encode_base only (scalar, the
                                               same on every Vicuna configuration) */

#define BENCH_SEL_KERNELS (BENCH_SEL_POLY_ADD_MOD | BENCH_SEL_POLY_NEG_MOD | \
                           BENCH_SEL_POLY_MUL_MOD | BENCH_SEL_NTT_SHOUP | BENCH_SEL_NTT)
#define BENCH_SEL_E2E     (BENCH_SEL_ENCRYPT_SYM | BENCH_SEL_ENCRYPT_ASYM)
#define BENCH_SEL_ALL     (BENCH_SEL_KERNELS | BENCH_SEL_E2E)

#ifndef BENCH_SELECT
#define BENCH_SELECT BENCH_SEL_ALL
#endif

/* ---------------------------------------------------------------------------
 * Problem size
 * ------------------------------------------------------------------------- */
/* Polynomial ring degree. SEAL-Embedded supports 1024, 2048, 4096 (8192 and
 * 16384 do not fit in X-HEEP's on-chip memory). */
#ifndef BENCH_N
#define BENCH_N 4096
#endif

/* Number of RNS primes. 0 = SEAL-Embedded's default for BENCH_N. */
#ifndef BENCH_NPRIMES
#define BENCH_NPRIMES 0
#endif

/* ---------------------------------------------------------------------------
 * Measurement
 * ------------------------------------------------------------------------- */
/* Each measurement is repeated BENCH_REPS times and the minimum is reported.
 * X-HEEP has no caches, so repetitions should agree to within a few cycles;
 * the spread (max - min) is printed so you can check this. */
#ifndef BENCH_REPS
#define BENCH_REPS 3
#endif

/* 1: encode a real message with ckks_encode_base before encrypting (and time
 *    it once, as an INFO row).
 * 0: skip encoding and fill the integer plaintext with deterministic random
 *    values. Encryption is not affected. Use 0 in Verilator since
 *    encoding is software floating point (double complex IFFT, sin/cos) and
 *    takes tens of millions of cycles, i.e. hours of simulation. */
#ifndef BENCH_ENCODE
#define BENCH_ENCODE 1
#endif

/* Seed for the deterministic input generator of the kernel benchmarks. */
#ifndef BENCH_SEED
#define BENCH_SEED 0x5EA1u
#endif

#endif /* BENCH_CONFIG_H */
