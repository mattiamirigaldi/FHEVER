/**
 * @file ntt_kl_lazy.c
 * @brief Negacyclic forward NTT, constant geometry, twiddles reused from
 *        registers, lazy reduction (kl_lazy): rvv_ntt_kl_lazy_inpl().
 *        See rvv_ntt.h.
 *
 * Same loop structure and twiddle reuse as kl_reuse (ntt_kl_reuse.c). The
 * butterfly uses lazy (Harvey) reduction, like the library's fast NTT mode
 * (ntt_lazy_inpl): values are kept in [0, 4q) between stages instead of being
 * fully reduced after every operation:
 *
 *     u' = u >= 2q ? u - 2q : u           u in [0,4q)  ->  [0,2q)
 *     T  = v*w - hi(v*w')*q               Shoup, any v < 2^32  ->  [0,2q)
 *     R1 = u' + T                         [0,4q)
 *     R2 = u' - T + 2q                    (0,4q)
 *
 * and one final pass reduces [0,4q) -> [0,q). Per butterfly this needs 9
 * arithmetic vector instructions instead of 12, which matters where the ALU,
 * not memory, is the bottleneck (32-bit ALU pipelines: LOW, MEDIUM).
 *
 * The conditional subtraction uses no mask (see rvv.h): for x in [0,4q),
 *   x >= 2q ? x - 2q : x  =  min(x, x - 2q)   (unsigned)
 * since x - 2q wraps to >= 2^32 - 2q > 2q when x < 2q. This, and 4q < 2^32,
 * require q < 2^30, which holds for all SEAL-Embedded primes used (27 bit and
 * ~2^29.97 for N = 4096); checked at run time.
 */
#include "rvv.h"

/* One butterfly strip, repeated cnt times. W in v28, W' in v0. Operands as in
   ntt_kl_reuse.c, plus %[q2] = 2q. */
#define KL_LAZY_STRIPS                                                           \
    "1:\n"                                                                       \
    "vle32.v   v4,  (%[v])\n"          /* v4  = V          in [0, 4q)      */    \
    "vmulhu.vv v8,  v4, v0\n"          /* hi(V*W')                         */    \
    "vmul.vv   v12, v4, v28\n"         /* lo(V*W)                          */    \
    "vmul.vx   v8,  v8, %[q]\n"                                                  \
    "vsub.vv   v12, v12, v8\n"         /* T in [0, 2q)                     */    \
    "vle32.v   v16, (%[u])\n"          /* v16 = U          in [0, 4q)      */    \
    "vsub.vx   v20, v16, %[q2]\n"                                                \
    "vminu.vv  v16, v16, v20\n"        /* U' in [0, 2q)                    */    \
    "vadd.vv   v20, v16, v12\n"        /* R1 = U' + T      in [0, 4q)      */    \
    "vsub.vv   v24, v16, v12\n"                                                  \
    "vadd.vx   v24, v24, %[q2]\n"      /* R2 = U' - T + 2q in (0, 4q)      */    \
    "vsse32.v  v20, (%[y]), %[st]\n"                                             \
    "addi      t1,  %[y], 4\n"                                                   \
    "vsse32.v  v24, (t1), %[st]\n"                                               \
    "add       %[u], %[u], %[us]\n"                                              \
    "add       %[v], %[v], %[us]\n"                                              \
    "add       %[y], %[y], %[ys]\n"                                              \
    "addi      %[cnt], %[cnt], -1\n"                                             \
    "bnez      %[cnt], 1b\n"

static void stage_periodic(const ZZ *x, ZZ *y, size_t half, size_t vl, size_t m, const ZZ *w,
                           const ZZ *ws, uint32_t q)
{
    const ZZ *u      = x;
    const ZZ *v      = x + half;
    size_t cnt       = half / vl;
    const size_t us  = vl * sizeof(ZZ);
    const size_t ys  = 2 * vl * sizeof(ZZ);
    const size_t mm1 = m - 1;
    __asm__ volatile(
        "vsetvli   t0, %[m], " RVV_E32 "\n"   /* vl = m                       */
        "vle32.v   v8,  (%[w])\n"             /* roots[m .. 2m-1]             */
        "vle32.v   v12, (%[ws])\n"            /* Shoup quotients              */
        "vsetvli   t0, %[vl], " RVV_E32 "\n"  /* vl = full strip              */
        "vid.v     v16\n"
        "vand.vx   v16, v16, %[mm1]\n"        /* k mod m                      */
        "vrgather.vv v28, v8, v16\n"          /* W[k]  = roots[m + k mod m]   */
        "vrgather.vv v0,  v12, v16\n"         /* W'[k]                        */
        KL_LAZY_STRIPS
        : [u] "+r"(u), [v] "+r"(v), [y] "+r"(y), [cnt] "+r"(cnt)
        : [m] "r"(m), [vl] "r"(vl), [w] "r"(w), [ws] "r"(ws), [mm1] "r"(mm1), [q] "r"(q),
          [q2] "r"(2 * q), [us] "r"(us), [ys] "r"(ys), [st] "r"(2 * sizeof(ZZ))
        : "t0", "t1", RVV_CLOBBER_ALL, "memory");
}

static void stage_slice(const ZZ *x, ZZ *y, size_t half, size_t vl, size_t m, size_t s,
                        const ZZ *w, const ZZ *ws, uint32_t q)
{
    const ZZ *u     = x + s;
    const ZZ *v     = x + s + half;
    ZZ *yo          = y + 2 * s;
    size_t cnt      = half / m;
    const size_t us = m * sizeof(ZZ);
    const size_t ys = 2 * m * sizeof(ZZ);
    __asm__ volatile(
        "vsetvli   t0, %[vl], " RVV_E32 "\n"
        "vle32.v   v28, (%[w])\n"             /* W  = roots[m + s .. + vl]    */
        "vle32.v   v0,  (%[ws])\n"            /* W'                           */
        KL_LAZY_STRIPS
        : [u] "+r"(u), [v] "+r"(v), [y] "+r"(yo), [cnt] "+r"(cnt)
        : [vl] "r"(vl), [w] "r"(w), [ws] "r"(ws), [q] "r"(q), [q2] "r"(2 * q), [us] "r"(us),
          [ys] "r"(ys), [st] "r"(2 * sizeof(ZZ))
        : "t0", "t1", RVV_CLOBBER_ALL, "memory");
}

/* dst = src reduced from [0, 4q) to [0, q): min(x, x-2q), then min(x, x-q). */
static void reduce_4q(ZZ *dst, const ZZ *src, size_t n, uint32_t q)
{
    size_t vl;
    while (n > 0)
    {
        __asm__ volatile(
            "vsetvli   %[vl], %[n], " RVV_E32 "\n"
            "vle32.v   v4,  (%[s])\n"
            "vsub.vx   v8,  v4, %[q2]\n"
            "vminu.vv  v4,  v4, v8\n"
            "vsub.vx   v8,  v4, %[q]\n"
            "vminu.vv  v4,  v4, v8\n"
            "vse32.v   v4,  (%[d])\n"
            : [vl] "=&r"(vl)
            : [n] "r"(n), [s] "r"(src), [d] "r"(dst), [q] "r"(q), [q2] "r"(2 * q)
            : RVV_CLOBBER_ALL, "memory");
        src += vl;
        dst += vl;
        n -= vl;
    }
}

void rvv_ntt_kl_lazy_inpl(const Parms *parms, const ZZ *ntt_roots, const ZZ *ntt_shoup, ZZ *vec,
                          ZZ *tmp)
{
    se_assert(parms && parms->curr_modulus && ntt_roots && ntt_shoup && vec && tmp);

    const size_t n     = parms->coeff_count;
    const size_t half  = n >> 1;
    const uint32_t q   = parms->curr_modulus->value;
    const size_t vlmax = rvv_vlmax();
    const size_t vl    = (vlmax < half) ? vlmax : half; /* strip length; divides half */

    se_assert(q < (1u << 30)); /* 4q < 2^32 and the min() trick */

    ZZ *x = vec;
    ZZ *y = tmp;
    for (size_t m = 1; m < n; m <<= 1)
    {
        if (m < vl)
            stage_periodic(x, y, half, vl, m, &ntt_roots[m], &ntt_shoup[m], q);
        else
            for (size_t s = 0; s < m; s += vl)
                stage_slice(x, y, half, vl, m, s, &ntt_roots[m + s], &ntt_shoup[m + s], q);

        ZZ *swap = x;
        x        = y;
        y        = swap;
    }

    /* Final reduction to [0, q), written to vec (also covers odd log2(n)). */
    reduce_4q(vec, x, n, q);
}
