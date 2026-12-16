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
#define BENCH_SEL_NTT_CT         (1u << 8)  /* kernel: Cooley-Tukey NTT (rvv_ntt_ct.c) */
#define BENCH_SEL_NTT_FAST       (1u << 9)  /* kernel: rvv_ntt_inpl vs the library's
                                               fast NTT mode (scalar baseline)  */
#define BENCH_SEL_ENCODE         (1u << 7)  /* ckks_encode_base only (scalar, the
                                               same on every vector configuration) */

#define BENCH_SEL_KERNELS (BENCH_SEL_POLY_ADD_MOD | BENCH_SEL_POLY_NEG_MOD | \
                           BENCH_SEL_POLY_MUL_MOD | BENCH_SEL_NTT_SHOUP | BENCH_SEL_NTT | \
                           BENCH_SEL_NTT_CT | BENCH_SEL_NTT_FAST)
#define BENCH_SEL_E2E     (BENCH_SEL_ENCRYPT_SYM | BENCH_SEL_ENCRYPT_ASYM)
#define BENCH_SEL_ALL     (BENCH_SEL_KERNELS | BENCH_SEL_E2E)

/* NTT variants (kernels/ntt/), each against the library's fast scalar NTT.
   Not part of BENCH_SEL_ALL, to keep the default firmware within the 64 KiB
   code memory; select them explicitly (script job "ntt_variants"). */
#define BENCH_SEL_NTTV_KL_V1     (1u << 10) /* ntt/ntt_kl.c                   */
#define BENCH_SEL_NTTV_KL_REUSE  (1u << 11) /* ntt/ntt_kl_reuse.c                */
#define BENCH_SEL_NTTV_KL_LAZY   (1u << 12) /* ntt/ntt_kl_lazy.c                 */
#define BENCH_SEL_NTTV_CT        (1u << 13) /* ntt/ntt_ct.c                      */
#define BENCH_SEL_NTT_VARIANTS   (BENCH_SEL_NTTV_KL_V1 | BENCH_SEL_NTTV_KL_REUSE | \
                                  BENCH_SEL_NTTV_KL_LAZY | BENCH_SEL_NTTV_CT)

/* Scalar profile of the library on the scalar core (bench_profile.c),
   used by scripts/seal_benchmark/seal_embedded_profile.sh together with the
   end-to-end jobs built with BENCH_SCALAR_ONLY=1. No vector code runs. Not
   part of BENCH_SEL_ALL. */
#define BENCH_SEL_PROF_ENCODE      (1u << 14) /* ckks_encode_base, step by step   */
#define BENCH_SEL_PROF_SAMPLE_SYM  (1u << 15) /* ckks_sym_init                    */
#define BENCH_SEL_PROF_SAMPLE_ASYM (1u << 16) /* ckks_asym_init, step by step     */
#define BENCH_SEL_PROFILE          (BENCH_SEL_PROF_ENCODE | BENCH_SEL_PROF_SAMPLE_SYM | \
                                    BENCH_SEL_PROF_SAMPLE_ASYM)

/* Shoup multiplication w*x mod q by a fixed operand w (pk in the asymmetric
   encryption, ntt(s) in the symmetric one): its table of w, the scalar and
   the RVV kernels, and the RVV kernel against the library's Barrett.
   Not part of BENCH_SEL_ALL. */
#define BENCH_SEL_POLY_MUL_SHOUP   (1u << 17)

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

/* 1: the end-to-end benchmarks (bench_e2e_*.c) time only the scalar
 *    library: no RVV version, no Shoup table, outputs compared by hash.
 *    Used by the scalar profile (seal_embedded_profile.sh). */
#ifndef BENCH_SCALAR_ONLY
#define BENCH_SCALAR_ONLY 0
#endif

/* Seed for the deterministic input generator of the kernel benchmarks. */
#ifndef BENCH_SEED
#define BENCH_SEED 0x5EA1u
#endif

#endif /* BENCH_CONFIG_H */
