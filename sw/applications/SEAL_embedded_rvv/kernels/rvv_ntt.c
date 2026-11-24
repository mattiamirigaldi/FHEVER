/**
 * @file rvv_ntt.c
 * @brief Negacyclic forward NTT, RVV version of ntt_inpl().
 *
 * Algorithm: constant-geometry (Korn-Lambiotte / Pease) Cooley-Tukey NTT.
 * Every stage reads the two halves of the input with unit stride and writes
 * the outputs interleaved, so all stages have the same access pattern:
 *
 *   for each stage m = 1, 2, 4, ..., n/2:
 *       for j in [0, n/2):
 *           w        = roots[m + (j mod m)]
 *           u, v     = x[j], x[j + n/2]
 *           t        = v * w mod q            (Shoup multiplication)
 *           y[2j]    = u + t mod q
 *           y[2j+1]  = u - t mod q
 *       swap(x, y)
 *
 * This gives the same result, in the same (natural) order, as SEAL-Embedded's
 * in-place NTT (ntt_non_lazy_inpl) using the same bit-reversed roots table.
 *
 * Vectorisation: the j loop is strip-mined with the vl returned by vsetvli,
 * so the code works for any VLEN. The twiddle vector for a strip starting
 * at j0 is roots[m + ((j0 + k) mod m)], k in [0, vl):
 *   - if m >= VLMAX: strips never cross a period, so it is the contiguous
 *     slice roots[m + (j0 mod m) ...]
 *   - if m <  VLMAX: it is the same periodic pattern for every strip, built
 *     once per stage in a small buffer.
 *
 * Shoup multiplication: with w' = floor(w * 2^32 / q) (see rvv_ntt_shoup_table)
 *   t = v*w - hi(v*w') * q   (mod 2^32)  lies in [0, 2q); one conditional
 *   subtraction makes it canonical. Requires q < 2^31.
 *
 * Conditional subtractions use no masks (see rvv.h): for x < 2q,
 *   x mod q = min(x, x - q)   and   (u - t) mod q = min(d, d + q), d = u - t
 * with unsigned min (vminu), because the "wrong" candidate wraps to >= 2^31.
 */
#include <string.h>

#include "rvv.h"

/* Periodic twiddle patterns for the stages with m < VLMAX. */
static ZZ s_w_pat[RVV_MAX_VLMAX];
static ZZ s_ws_pat[RVV_MAX_VLMAX];

void rvv_ntt_shoup_table(const ZZ *roots, ZZ *shoup, size_t n, const Modulus *mod)
{
    /* shoup = floor(w * 2^32 / q) without a division:
     *   e = floor(w * const_ratio / 2^32) = hi(w*cr0) + w*cr1  (exact, fits in 32 bit)
     *   e is floor(w*2^32/q) or one less; r = w*2^32 - e*q = -(e*q) mod 2^32 tells
     *   which: if r >= q, add one. With r < 2q < 2^32 and q < 2^31, the top bit of
     *   r - q is 1 exactly when r < q, so e += 1 - ((r - q) >> 31). */
    const uint32_t q   = mod->value;
    const uint32_t cr0 = mod->const_ratio[0];
    const uint32_t cr1 = mod->const_ratio[1];
    size_t vl;

    while (n > 0)
    {
        __asm__ volatile(
            "vsetvli   %[vl], %[n], " RVV_E32 "\n"
            "vle32.v   v4,  (%[w])\n"
            "vmulhu.vx v8,  v4, %[cr0]\n"
            "vmul.vx   v12, v4, %[cr1]\n"
            "vadd.vv   v8,  v8, v12\n"           /* e                         */
            "vmul.vx   v12, v8, %[q]\n"          /* e*q mod 2^32              */
            "vrsub.vx  v12, v12, zero\n"         /* r = -(e*q) mod 2^32       */
            "vsub.vx   v12, v12, %[q]\n"         /* r - q                     */
            "vsrl.vi   v12, v12, 31\n"           /* 1 if r < q, else 0        */
            "vrsub.vi  v12, v12, 1\n"            /* 1 if r >= q, else 0       */
            "vadd.vv   v8,  v8, v12\n"
            "vse32.v   v8,  (%[s])\n"
            : [vl] "=&r"(vl)
            : [n] "r"(n), [w] "r"(roots), [s] "r"(shoup), [q] "r"(q), [cr0] "r"(cr0),
              [cr1] "r"(cr1)
            : RVV_CLOBBER_ALL, "memory");
        roots += vl;
        shoup += vl;
        n -= vl;
    }
}

static void rvv_copy(ZZ *dst, const ZZ *src, size_t n)
{
    size_t vl;
    while (n > 0)
    {
        __asm__ volatile(
            "vsetvli %[vl], %[n], " RVV_E32 "\n"
            "vle32.v v8, (%[s])\n"
            "vse32.v v8, (%[d])\n"
            : [vl] "=&r"(vl)
            : [n] "r"(n), [s] "r"(src), [d] "r"(dst)
            : RVV_CLOBBER_ALL, "memory");
        src += vl;
        dst += vl;
        n -= vl;
    }
}

void rvv_ntt_inpl(const Parms *parms, const ZZ *ntt_roots, const ZZ *ntt_shoup, ZZ *vec, ZZ *tmp)
{
    se_assert(parms && parms->curr_modulus && ntt_roots && ntt_shoup && vec && tmp);

    const size_t n     = parms->coeff_count;
    const size_t half  = n >> 1;
    const uint32_t q   = parms->curr_modulus->value;
    const size_t vlmax = rvv_vlmax();
    const uint32_t stride = 2 * sizeof(ZZ); /* interleaved output */

    se_assert(vlmax <= RVV_MAX_VLMAX);

    ZZ *x = vec;
    ZZ *y = tmp;

    for (size_t m = 1; m < n; m <<= 1)
    {
        const int periodic = (m < vlmax);
        if (periodic)
        {
            const size_t len = (vlmax < half) ? vlmax : half;
            for (size_t k = 0; k < len; k++)
            {
                s_w_pat[k]  = ntt_roots[m + (k & (m - 1))];
                s_ws_pat[k] = ntt_shoup[m + (k & (m - 1))];
            }
        }

        size_t vl;
        for (size_t j0 = 0; j0 < half; j0 += vl)
        {
            const ZZ *w  = periodic ? s_w_pat : &ntt_roots[m + (j0 & (m - 1))];
            const ZZ *ws = periodic ? s_ws_pat : &ntt_shoup[m + (j0 & (m - 1))];

            __asm__ volatile(
                "vsetvli   %[vl], %[rem], " RVV_E32 "\n"
                /* t = v * w mod q (Shoup) */
                "vle32.v   v4,  (%[v])\n"            /* v4  = v                        */
                "vle32.v   v8,  (%[w])\n"            /* v8  = w                        */
                "vle32.v   v12, (%[ws])\n"           /* v12 = w'                       */
                "vmulhu.vv v12, v4, v12\n"           /* v12 = hi(v*w')                 */
                "vmul.vv   v8,  v4, v8\n"            /* v8  = lo(v*w)                  */
                "vmul.vx   v12, v12, %[q]\n"         /* v12 = lo(hi(v*w') * q)         */
                "vsub.vv   v8,  v8, v12\n"           /* v8  = t in [0, 2q)             */
                "vsub.vx   v12, v8, %[q]\n"
                "vminu.vv  v8,  v8, v12\n"           /* v8  = t mod q                  */
                /* y[2j] = u + t mod q */
                "vle32.v   v16, (%[u])\n"            /* v16 = u                        */
                "vadd.vv   v20, v16, v8\n"
                "vsub.vx   v24, v20, %[q]\n"
                "vminu.vv  v20, v20, v24\n"
                /* y[2j+1] = u - t mod q */
                "vsub.vv   v24, v16, v8\n"           /* d = u - t                      */
                "vadd.vx   v12, v24, %[q]\n"         /* d + q                          */
                "vminu.vv  v24, v24, v12\n"
                /* interleaved stores */
                "vsse32.v  v20, (%[y0]), %[st]\n"
                "vsse32.v  v24, (%[y1]), %[st]\n"
                : [vl] "=&r"(vl)
                : [rem] "r"(half - j0), [u] "r"(x + j0), [v] "r"(x + j0 + half), [w] "r"(w),
                  [ws] "r"(ws), [y0] "r"(y + 2 * j0), [y1] "r"(y + 2 * j0 + 1), [st] "r"(stride),
                  [q] "r"(q)
                : RVV_CLOBBER_ALL, "memory");
        }

        ZZ *swap = x;
        x        = y;
        y        = swap;
    }

    /* After log2(n) stages the result is in vec if log2(n) is even, else in tmp. */
    if (x != vec) rvv_copy(vec, x, n);
}
