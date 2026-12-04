/**
 * @file ntt_ct.c
 * @brief Negacyclic forward NTT, classic in-place Cooley-Tukey, RVV version of
 *        ntt_inpl().
 *
 * Same loop structure as SEAL-Embedded's ntt_non_lazy_inpl():
 *
 *   for each stage (h = 1, 2, 4, ..., n/2;  tt = n / (2h)):
 *       for each group j in [0, h):            s = roots[h + j]
 *           for k in the group (tt pairs):
 *               u, v      = vec[k], vec[k + tt]
 *               t         = v * s mod q        (Barrett, as the scalar code)
 *               vec[k]    = u + t mod q
 *               vec[k+tt] = u - t mod q
 *
 * The k loop is vectorized (strip-mined with the vl returned by vsetvli, so any
 * VLEN works) and the twiddle s is a scalar operand (.vx). Unlike the
 * constant-geometry NTTs (ntt_kl_*.c), it needs no Shoup table and no scratch
 * buffer, but a group only has tt = n / (2h) elements: in the last stages
 * (tt = 2, 1) each vector instruction processes only 1-2 elements, whatever
 * VLEN and LMUL are. Comparing the two shows how much that costs.
 *
 * Ported from vicuna_ntt_ct() (sw/applications/vv_ntt_ct/cve2_ntt_ct.c) with
 * three changes: no masked instructions (see rvv.h), register groups that work
 * for LMUL 1/2/4, and u - t computed directly instead of u + (-t).
 */
#include "rvv.h"

void rvv_ntt_ct_inpl(const Parms *parms, const ZZ *ntt_roots, ZZ *vec)
{
    se_assert(parms && parms->curr_modulus && ntt_roots && vec);

    const size_t n     = parms->coeff_count;
    const size_t logn  = parms->logn;
    const uint32_t q   = parms->curr_modulus->value;
    const uint32_t cr0 = parms->curr_modulus->const_ratio[0];
    const uint32_t cr1 = parms->curr_modulus->const_ratio[1];

    size_t h  = 1;
    size_t tt = n / 2;
    for (size_t stage = 0; stage < logn; stage++, h *= 2, tt /= 2)
    {
        for (size_t j = 0, kstart = 0; j < h; j++, kstart += 2 * tt)
        {
            const uint32_t s = ntt_roots[h + j];
            ZZ *lo           = &vec[kstart];
            ZZ *hi           = &vec[kstart + tt];
            size_t rem       = tt;
            size_t vl;

            while (rem > 0)
            {
                __asm__ volatile(
                    "vsetvli   %[vl], %[rem], " RVV_E32 "\n"
                    /* t = v * s mod q, Barrett (as rvv_poly_mul_mod.c) */
                    "vle32.v   v8,  (%[hi])\n"           /* v8  = v                           */
                    "vmul.vx   v4,  v8, %[s]\n"          /* v4  = lo(v*s)                     */
                    "vmulhu.vx v8,  v8, %[s]\n"          /* v8  = hi(v*s)                     */
                    "vmulhu.vx v12, v4, %[cr0]\n"        /* v12 = hi(lo*cr0)                  */
                    "vmul.vx   v16, v4, %[cr1]\n"        /* v16 = lo(lo*cr1)                  */
                    "vmulhu.vx v20, v4, %[cr1]\n"        /* v20 = hi(lo*cr1)                  */
                    "vadd.vv   v24, v12, v16\n"          /* v24 = middle_low                  */
                    "vminu.vv  v28, v24, v12\n"          /* carry = min(v12 - min(v24,v12),1) */
                    "vsub.vv   v28, v12, v28\n"
                    "vminu.vx  v28, v28, %[one]\n"
                    "vadd.vv   v20, v20, v28\n"          /* v20 = middle_hw                   */
                    "vmul.vx   v16, v8, %[cr0]\n"        /* v16 = lo(hi*cr0)                  */
                    "vmulhu.vx v12, v8, %[cr0]\n"        /* v12 = hi(hi*cr0)                  */
                    "vadd.vv   v28, v24, v16\n"          /* v28 = middle_2_low                */
                    "vminu.vv  v16, v28, v24\n"          /* carry = min(v24 - min(v28,v24),1) */
                    "vsub.vv   v16, v24, v16\n"
                    "vminu.vx  v16, v16, %[one]\n"
                    "vadd.vv   v12, v12, v16\n"
                    "vmul.vx   v28, v8, %[cr1]\n"        /* qhat = lo(hi*cr1) + ...           */
                    "vadd.vv   v28, v28, v20\n"
                    "vadd.vv   v28, v28, v12\n"
                    "vmul.vx   v28, v28, %[q]\n"
                    "vsub.vv   v28, v4, v28\n"           /* t in [0, 2q)                      */
                    "vsub.vx   v24, v28, %[q]\n"
                    "vminu.vv  v28, v28, v24\n"          /* v28 = t mod q                     */
                    /* vec[k] = u + t mod q */
                    "vle32.v   v12, (%[lo])\n"           /* v12 = u                           */
                    "vadd.vv   v16, v12, v28\n"
                    "vsub.vx   v20, v16, %[q]\n"
                    "vminu.vv  v16, v16, v20\n"
                    /* vec[k + tt] = u - t mod q */
                    "vsub.vv   v20, v12, v28\n"          /* d = u - t                         */
                    "vadd.vx   v24, v20, %[q]\n"         /* d + q                             */
                    "vminu.vv  v20, v20, v24\n"
                    "vse32.v   v16, (%[lo])\n"
                    "vse32.v   v20, (%[hi])\n"
                    : [vl] "=&r"(vl)
                    : [rem] "r"(rem), [lo] "r"(lo), [hi] "r"(hi), [s] "r"(s), [q] "r"(q),
                      [cr0] "r"(cr0), [cr1] "r"(cr1), [one] "r"(1u)
                    : RVV_CLOBBER_ALL, "memory");
                lo += vl;
                hi += vl;
                rem -= vl;
            }
        }
    }
}
