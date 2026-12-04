/**
 * @file rvv_ntt.h
 * @brief RVV implementations of SEAL-Embedded's negacyclic forward NTT.
 *
 * All variants produce the same output, in the same (natural) order, as
 * ntt_inpl() (ntt.h) with SE_NTT_ONE_SHOT or SE_NTT_REG, and are checked
 * against it bit by bit by the benchmark. They work for any VLEN and for
 * LMUL 1, 2, 4. See README.md in this folder for the comparison.
 *
 *  variant      file             algorithm                     multiply  reduction  memory (besides vec)
 *  ----------   --------------   ---------------------------   --------  ---------  --------------------
 *  kl_v1        ntt_kl_v1.c      constant geometry (KL)        Shoup     full       roots, Shoup, tmp (12N B)
 *                                twiddles reloaded per strip;               + 2 static pattern buffers
 *                                periodic patterns built by
 *                                a scalar loop
 *  kl_reuse     ntt_kl_reuse.c   KL, twiddles kept in          Shoup     full       roots, Shoup, tmp (12N B)
 *                                registers and reused
 *  kl_lazy      ntt_kl_lazy.c    KL, twiddles in registers     Shoup     lazy       roots, Shoup, tmp (12N B)
 *  ct           ntt_ct.c         in-place Cooley-Tukey,        Barrett   full       roots (4N B)
 *                                scalar twiddle per group
 *
 * The encryption (rvv_ckks_*.c) calls rvv_ntt_inpl(), which is the variant
 * selected with RVV_NTT (compile time, e.g. -DRVV_NTT=RVV_NTT_KL_LAZY). Only
 * the KL variants can be selected (same signature, and ct is slower than the
 * scalar NTT).
 */
#ifndef RVV_NTT_H
#define RVV_NTT_H

#include <stddef.h>
#include <stdint.h>

#include "defines.h"
#include "modulus.h"
#include "parameters.h"

/* ---------------------------------------------------------------------------
 * Shared
 * ------------------------------------------------------------------------- */

/* shoup[i] = floor(roots[i] * 2^32 / q), for i in [0, n): the Shoup quotients
   of the NTT roots, needed by the KL variants. Barrett, no division. Computed
   once per prime (ntt_common.c). */
void rvv_ntt_shoup_table(const ZZ *roots, ZZ *shoup, size_t n, const Modulus *mod);

/* dst = src, n words (ntt_common.c). */
void rvv_ntt_copy(ZZ *dst, const ZZ *src, size_t n);

/* ---------------------------------------------------------------------------
 * Variants. Arguments of the KL variants:
 *   ntt_roots  roots from ntt_roots_initialize()
 *   ntt_shoup  from rvv_ntt_shoup_table()
 *   vec        input/output, n words, values in [0, q)
 *   tmp        scratch buffer of n words (KL is out of place: ping-pong)
 * ------------------------------------------------------------------------- */

/* ntt_kl_v1.c: twiddle vector reloaded for every strip (6 words of memory
   traffic per butterfly); for stages with m < VLMAX the periodic twiddle
   pattern is built once per stage by a scalar loop into static buffers. */
void rvv_ntt_kl_v1_inpl(const Parms *parms, const ZZ *ntt_roots, const ZZ *ntt_shoup, ZZ *vec,
                        ZZ *tmp);

/* Bytes of static memory (the two pattern buffers) used by rvv_ntt_kl_v1_inpl(). */
size_t rvv_ntt_kl_v1_static_bytes(void);

/* ntt_kl_reuse.c: each twiddle vector is loaded (or, for m < VLMAX, built
   with vid/vand/vrgather) once and kept in registers for every strip that
   uses it, so a butterfly moves ~4 words instead of 6. No static buffers. */
void rvv_ntt_kl_reuse_inpl(const Parms *parms, const ZZ *ntt_roots, const ZZ *ntt_shoup, ZZ *vec,
                           ZZ *tmp);

/* ntt_kl_lazy.c: kl_reuse with lazy (Harvey) reduction, as the library's fast
   mode: values stay in [0, 4q) between stages, one final reduction pass.
   9 instead of 12 arithmetic instructions per butterfly. Requires q < 2^30. */
void rvv_ntt_kl_lazy_inpl(const Parms *parms, const ZZ *ntt_roots, const ZZ *ntt_shoup, ZZ *vec,
                          ZZ *tmp);

/* ntt_ct.c: classic in-place Cooley-Tukey, one twiddle per group as a scalar
   operand, Barrett multiplication. No Shoup table, no scratch buffer. Last
   stages have 1-2 butterflies per group: slower than the scalar NTT. */
void rvv_ntt_ct_inpl(const Parms *parms, const ZZ *ntt_roots, ZZ *vec);

/* ---------------------------------------------------------------------------
 * NTT used by the encryption: rvv_ntt_inpl(parms, roots, shoup, vec, tmp)
 * ------------------------------------------------------------------------- */
#define RVV_NTT_KL_V1    1
#define RVV_NTT_KL_REUSE 2
#define RVV_NTT_KL_LAZY  3

/* Default: kl_lazy, the fastest on LOW and MEDIUM. On HIGH (memory-bound)
   kl_reuse is faster: build it with -DRVV_NTT=RVV_NTT_KL_REUSE. See README.md. */
#ifndef RVV_NTT
#define RVV_NTT RVV_NTT_KL_LAZY
#endif

#if RVV_NTT == RVV_NTT_KL_V1
#define rvv_ntt_inpl     rvv_ntt_kl_v1_inpl
#define RVV_NTT_NAME     "kl_v1"
#elif RVV_NTT == RVV_NTT_KL_REUSE
#define rvv_ntt_inpl     rvv_ntt_kl_reuse_inpl
#define RVV_NTT_NAME     "kl_reuse"
#elif RVV_NTT == RVV_NTT_KL_LAZY
#define rvv_ntt_inpl     rvv_ntt_kl_lazy_inpl
#define RVV_NTT_NAME     "kl_lazy"
#else
#error "RVV_NTT must be RVV_NTT_KL_V1, RVV_NTT_KL_REUSE or RVV_NTT_KL_LAZY"
#endif

#endif /* RVV_NTT_H */
