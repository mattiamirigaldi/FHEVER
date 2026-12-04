/**
 * @file ntt_kl_reuse.c
 * @brief Negacyclic forward NTT, constant geometry, twiddles reused from
 *        registers (kl_reuse): rvv_ntt_kl_reuse_inpl(). See rvv_ntt.h.
 *
 * Same algorithm and arithmetic as kl_v1 (ntt_kl_v1.c): for every stage
 * m = 1, 2, ..., n/2 and j in [0, n/2)
 *     w = roots[m + (j mod m)],  t = x[j + n/2] * w mod q  (Shoup)
 *     y[2j] = x[j] + t mod q,    y[2j+1] = x[j] - t mod q
 *
 * Difference: kl_v1 loads a twiddle vector (W and the Shoup quotients W')
 * for every strip of VL butterflies, i.e. 6 words of memory traffic per
 * butterfly (U, V, W, W', R1, R2). On Vicuna, whose memory interface moves one
 * 32-bit word per cycle, that is a floor of 6 cycles per butterfly. Here each
 * twiddle vector is obtained once and kept in registers (v28 = W, v0 = W')
 * for all strips that use it:
 *
 *  - m < VL  (periodic stages): the twiddle vector is the same for every strip,
 *    W[k] = roots[m + (k mod m)]. It is built once per stage in registers:
 *    load the m twiddles, then vrgather with index (vid & (m-1)). This also
 *    replaces kl_v1's scalar pattern loop and its static buffers.
 *  - m >= VL: strip j0 needs the slice roots[m + (j0 mod m) ...]. The loop is
 *    reordered: outer over the m/VL slices, inner over the n/(2m) strips that
 *    use the same slice, which is loaded once.
 *
 * Memory traffic: 4 words per butterfly plus 2m twiddle words per stage (the
 * last stage, m = n/2, has one strip per slice and still loads its twiddles).
 *
 * The strip loop of a stage or slice runs inside a single asm block, so W/W'
 * stay in the vector registers (the compiler does not see them between blocks).
 * Registers: v0, v4, ..., v28 (8 groups), so LMUL can be 1, 2 or 4. No masks.
 */
#include "rvv.h"

/* One butterfly strip, repeated cnt times. W in v28, W' in v0.
   %[u], %[v]: U and V pointers, advanced by %[us] bytes per strip;
   %[y]: output (R1 at y, R2 at y+4, stride 8 B), advanced by %[ys] bytes. */
#define KL_REUSE_STRIPS                                                          \
    "1:\n"                                                                       \
    "vle32.v   v4,  (%[v])\n"          /* v4  = V                          */    \
    "vmulhu.vv v8,  v4, v0\n"          /* hi(V*W')                         */    \
    "vmul.vv   v12, v4, v28\n"         /* lo(V*W)                          */    \
    "vmul.vx   v8,  v8, %[q]\n"                                                  \
    "vsub.vv   v12, v12, v8\n"         /* T in [0, 2q)                     */    \
    "vsub.vx   v8,  v12, %[q]\n"                                                 \
    "vminu.vv  v12, v12, v8\n"         /* T mod q                          */    \
    "vle32.v   v16, (%[u])\n"          /* v16 = U                          */    \
    "vadd.vv   v20, v16, v12\n"                                                  \
    "vsub.vx   v24, v20, %[q]\n"                                                 \
    "vminu.vv  v20, v20, v24\n"        /* R1 = U + T mod q                 */    \
    "vsub.vv   v24, v16, v12\n"                                                  \
    "vadd.vx   v8,  v24, %[q]\n"                                                 \
    "vminu.vv  v24, v24, v8\n"         /* R2 = U - T mod q                 */    \
    "vsse32.v  v20, (%[y]), %[st]\n"                                             \
    "addi      t1,  %[y], 4\n"                                                   \
    "vsse32.v  v24, (t1), %[st]\n"                                               \
    "add       %[u], %[u], %[us]\n"                                              \
    "add       %[v], %[v], %[us]\n"                                              \
    "add       %[y], %[y], %[ys]\n"                                              \
    "addi      %[cnt], %[cnt], -1\n"                                             \
    "bnez      %[cnt], 1b\n"

/* Stage with m < vl: build the periodic twiddle vector, then all strips. */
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
        KL_REUSE_STRIPS
        : [u] "+r"(u), [v] "+r"(v), [y] "+r"(y), [cnt] "+r"(cnt)
        : [m] "r"(m), [vl] "r"(vl), [w] "r"(w), [ws] "r"(ws), [mm1] "r"(mm1), [q] "r"(q),
          [us] "r"(us), [ys] "r"(ys), [st] "r"(2 * sizeof(ZZ))
        : "t0", "t1", RVV_CLOBBER_ALL, "memory");
}

/* Stage with m >= vl, one twiddle slice: load it, then the n/(2m) strips that
   use it (strip j0 = r*m + s, r = 0 .. n/(2m)-1). */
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
        KL_REUSE_STRIPS
        : [u] "+r"(u), [v] "+r"(v), [y] "+r"(yo), [cnt] "+r"(cnt)
        : [vl] "r"(vl), [w] "r"(w), [ws] "r"(ws), [q] "r"(q), [us] "r"(us), [ys] "r"(ys),
          [st] "r"(2 * sizeof(ZZ))
        : "t0", "t1", RVV_CLOBBER_ALL, "memory");
}

void rvv_ntt_kl_reuse_inpl(const Parms *parms, const ZZ *ntt_roots, const ZZ *ntt_shoup, ZZ *vec,
                           ZZ *tmp)
{
    se_assert(parms && parms->curr_modulus && ntt_roots && ntt_shoup && vec && tmp);

    const size_t n     = parms->coeff_count;
    const size_t half  = n >> 1;
    const uint32_t q   = parms->curr_modulus->value;
    const size_t vlmax = rvv_vlmax();
    const size_t vl    = (vlmax < half) ? vlmax : half; /* strip length; divides half */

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

    /* After log2(n) stages the result is in vec if log2(n) is even, else in tmp. */
    if (x != vec) rvv_ntt_copy(vec, x, n);
}
