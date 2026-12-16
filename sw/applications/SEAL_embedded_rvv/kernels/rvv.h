/**
 * @file rvv.h
 * @brief RVV (RISC-V Vector) implementations of the SEAL-Embedded encryption
 *        primitives (RVV 1.0, Zve32x subset).
 *
 * Each function is a drop-in replacement of the SEAL-Embedded scalar function
 * named in its comment and produces bit-identical results.
 *
 * All kernels are VLEN-agnostic: they loop on the vector length returned by
 * vsetvli, so the same binary runs on any VLEN (VLEN2048 / VLEN4096). They
 * only use SEW=32 and the subset of RVV supported by Zve32x.
 *
 * Inline assembly is used instead of intrinsics so that the exact instruction
 * sequence is fixed regardless of compiler version.
 */
#ifndef RVV_H
#define RVV_H

#include <stddef.h>
#include <stdint.h>

#include "defines.h"
#include "modulus.h"
#include "parameters.h"
#include "rng.h"

/* ---------------------------------------------------------------------------
 * Register grouping (LMUL)
 * ---------------------------------------------------------------------------
 * Larger LMUL processes more elements per instruction, which amortises the
 * scalar loop overhead and the fixed cost of each vector instruction (issue
 * and start-up latency). The kernels use vector register groups v4, v8, ...,
 * v28, so LMUL can be 1, 2 or 4.
 *
 * No masked instructions (v0.t), so that the kernels do not depend on the
 * mask support of the vector unit (ANT-V supports masks only partially).
 * The kernels use mask-free equivalents based on unsigned minimum, valid for
 * q < 2^31:
 *   x mod q, x < 2q      ->  min(x, x - q)
 *   (u - t) mod q        ->  min(d, d + q),  d = u - t
 *   carry of s = a + b   ->  min(a - min(s, a), 1)
 */
#ifndef RVV_LMUL
#define RVV_LMUL 4
#endif
#if !(RVV_LMUL == 1 || RVV_LMUL == 2 || RVV_LMUL == 4)
#error "RVV_LMUL must be 1, 2 or 4"
#endif

#define RVV_STR2(x) #x
#define RVV_STR(x)  RVV_STR2(x)

/* vtype string for 32-bit elements with the configured LMUL, e.g. "e32, m4" */
#define RVV_E32 "e32, m" RVV_STR(RVV_LMUL)

/* Largest VLEN the kernels support: sizes the static twiddle-pattern buffers
   of ntt/ntt_kl.c (2 x VLEN/32 x LMUL words). Set it to the VLEN of the target
   (the benchmark script passes -DRVV_MAX_VLEN=<VLEN>) so that no memory is
   wasted; rvv_ntt_kl_inpl() checks it at run time. */
#ifndef RVV_MAX_VLEN
#define RVV_MAX_VLEN  4096
#endif
#define RVV_MAX_VLMAX (RVV_MAX_VLEN / 32 * RVV_LMUL)

/* All vector registers, for asm clobber lists. */
#define RVV_CLOBBER_ALL                                                                        \
    "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v13", \
        "v14", "v15", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25",  \
        "v26", "v27", "v28", "v29", "v30", "v31"

/* VLMAX is read with AVL = ~0 in a register (AVL >= 2 VLMAX gives vl = VLMAX)
   rather than with rs1 = x0: ANT-V (rev 6981616) does not implement the
   rs1 = x0, rd != x0 form and returns vl = 0 for it. */
#define RVV_AVL_ALL 0xFFFFFFFFu

/* Number of 32-bit elements in one vector register (LMUL=1), i.e. VLEN/32. */
static inline size_t rvv_vlmax_e32m1(void)
{
    size_t vl;
    __asm__ volatile("vsetvli %0, %1, e32, m1" : "=r"(vl) : "r"(RVV_AVL_ALL));
    return vl;
}

/* Number of 32-bit elements processed per instruction with RVV_LMUL. */
static inline size_t rvv_vlmax(void)
{
    size_t vl;
    __asm__ volatile("vsetvli %0, %1, " RVV_E32 : "=r"(vl) : "r"(RVV_AVL_ALL));
    return vl;
}

/* ---------------------------------------------------------------------------
 * Element-wise polynomial arithmetic modulo q (all inputs in [0, q))
 * ------------------------------------------------------------------------- */

/* p1 = p1 + p2 mod q.           Replaces poly_add_mod_inpl() (polymodarith.h) */
void rvv_poly_add_mod_inpl(ZZ *p1, const ZZ *p2, size_t n, const Modulus *mod);

/* p1 = -p1 mod q.               Replaces poly_neg_mod_inpl() (polymodarith.h) */
void rvv_poly_neg_mod_inpl(ZZ *p1, size_t n, const Modulus *mod);

/* a = a * b mod q (Barrett).    Replaces poly_mult_mod_ntt_form_inpl() (ntt.h) */
void rvv_poly_mul_mod_inpl(ZZ *a, const ZZ *b, size_t n, const Modulus *mod);

/* w = w * x mod q (Shoup), for a fixed operand w (key polynomial) with its
   precomputed table w_shoup[i] = floor(w[i] * 2^32 / q) (rvv_ntt_shoup_table).
   Same result as rvv_poly_mul_mod_inpl(w, x, ...). */
void rvv_poly_mul_mod_shoup_inpl(ZZ *w, const ZZ *w_shoup, const ZZ *x, size_t n,
                                 const Modulus *mod);

/* ---------------------------------------------------------------------------
 * NTT: all variants, and the one used by the encryption (rvv_ntt_inpl,
 * selected with RVV_NTT), are declared in ntt/rvv_ntt.h.
 * ------------------------------------------------------------------------- */
#include "rvv_ntt.h"

/* ---------------------------------------------------------------------------
 * Full encryption (for one prime of the modulus chain)
 * ------------------------------------------------------------------------- */

/* Replaces ckks_encode_encrypt_sym() (ckks_sym.h), without the testing-only
   arguments (ep_small, s_save, c1_save).
   ntt_shoup: Shoup table of the current prime's NTT roots, precomputed once per
   prime with rvv_ntt_shoup_table() (a one-time cost, like a constant table).
   s_shoup: multiplication a*s. NULL: the library's scalar poly_mul_mod (no
   extra memory). Otherwise the Shoup table of ntt(s) for the current prime
   (rvv_ntt_shoup_table of ntt(s), n words per prime, precomputed once per
   key): vector Shoup multiplication.
   tmp: scratch buffer of n elements. */
void rvv_ckks_encode_encrypt_sym(const Parms *parms, const int64_t *conj_vals_int,
                                 SE_PRNG *shareable_prng, ZZ *s_small, ZZ *ntt_pte,
                                 ZZ *ntt_roots, const ZZ *ntt_shoup, const ZZ *s_shoup, ZZ *c0_s,
                                 ZZ *c1, ZZ *tmp);

/* Replaces ckks_encode_encrypt_asym() (ckks_asym.h), without the testing-only
   arguments (ntt_u_save, ntt_e1_save).
   ntt_shoup: precomputed once per prime, see rvv_ckks_encode_encrypt_sym().
   pk0_shoup, pk1_shoup: multiplications pk*u. NULL: the library's scalar
   poly_mul_mod. Otherwise the Shoup tables of pk0 and pk1 for the current
   prime (2n words per prime, precomputed once per public key): vector Shoup
   multiplication.
   tmp: scratch buffer of n elements. */
void rvv_ckks_encode_encrypt_asym(const Parms *parms, const int64_t *conj_vals_int, const ZZ *u,
                                  const int8_t *e1, ZZ *ntt_roots, const ZZ *ntt_shoup,
                                  const ZZ *pk0_shoup, const ZZ *pk1_shoup, ZZ *ntt_u_e1_pte,
                                  ZZ *pk_c0, ZZ *pk_c1, ZZ *tmp);

#endif /* RVV_H */
