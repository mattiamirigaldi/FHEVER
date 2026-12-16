/**
 * @file scalar_ref.h
 * @brief Out-of-line wrappers around the scalar SEAL-Embedded primitives that
 *        are defined `static inline` in the library headers.
 *
 * Why: the benchmark harness files are compiled with -Os (code space is
 * limited to 64 KB). If they called the static inline library functions
 * directly, the scalar baseline would be compiled with -Os too. These wrappers
 * live in scalar_ref.c, which uses the project's normal -O2, and are noinline,
 * so the scalar code measured is exactly the library code at -O2. The RVV
 * kernels are separate functions too, so both sides pay the same call cost.
 */
#ifndef SCALAR_REF_H
#define SCALAR_REF_H

#include <complex.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "defines.h"
#include "modulus.h"
#include "parameters.h"
#include "uintmodarith.h"

void ref_poly_add_mod_inpl(ZZ *p1, const ZZ *p2, size_t n, const Modulus *mod);
void ref_poly_neg_mod_inpl(ZZ *p1, size_t n, const Modulus *mod);
void ref_poly_mul_mod_inpl(ZZ *a, const ZZ *b, size_t n, const Modulus *mod);

/* w = w * x mod q with Shoup multiplication (w_shoup[i] = floor(w[i] * 2^32 / q)),
   scalar counterpart of rvv_poly_mul_mod_shoup_inpl. */
void ref_poly_mul_mod_shoup_inpl(ZZ *w, const ZZ *w_shoup, const ZZ *x, size_t n,
                                 const Modulus *mod);

/* Shoup table with the straightforward 64-bit division (reference for
   rvv_ntt_shoup_table). */
void ref_ntt_shoup_table(const ZZ *roots, ZZ *shoup, size_t n, const Modulus *mod);

/* SEAL-Embedded's "fast" NTT mode (SE_NTT_FAST): lazy Harvey butterflies with
   precomputed (root, quotient) pairs, followed by the final reduction that
   ntt_inpl() does in that mode. The library compiles it only when built with
   SE_NTT_TYPE 3, so it is copied here unchanged (see scalar_ref.c). Output is
   identical to ntt_inpl() in one-shot mode. */
void ref_ntt_fast_inpl(const Parms *parms, const MUMO *ntt_fast_roots, ZZ *vec);

/* Builds the fast-mode table: operand = root, quotient = floor(root * 2^32 / q),
   i.e. the roots of ntt_roots_initialize() paired with the Shoup table. In the
   library it is loaded precomputed from flash; here it is built before timing. */
void ref_ntt_fast_table(const ZZ *roots, const ZZ *shoup, MUMO *fast_roots, size_t n);

/* Encoding steps for the scalar profile (bench_profile.c): copies of the parts
   of ckks_encode_base() (ckks_common.c) that the library keeps inside it. */
void ref_encode_place(const flpt *values, size_t values_len, const uint16_t *index_map, size_t n,
                      double complex *conj_vals);
bool ref_encode_scale_round(const Parms *parms, double complex *conj_vals); /* -> int64 in place */

#endif /* SCALAR_REF_H */
