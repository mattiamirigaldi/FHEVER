/**
 * @file rvv_poly_neg_mod.c
 * @brief p1 = -p1 mod q.  RVV version of poly_neg_mod_inpl().
 *
 * -a mod q is q - a, except for a == 0 where it is 0 (not q).
 */
#include "rvv.h"

void rvv_poly_neg_mod_inpl(ZZ *p1, size_t n, const Modulus *mod)
{
    const uint32_t q = mod->value;
    size_t vl;

    while (n > 0)
    {
        __asm__ volatile(
            "vsetvli   %[vl], %[n], " RVV_E32 "\n"
            "vle32.v   v8,  (%[a])\n"            /* v8  = a                       */
            "vmsgtu.vx v0,  v8, zero\n"          /* v0  = (a != 0)                */
            "vmv.v.i   v16, 0\n"                 /* v16 = 0                       */
            "vrsub.vx  v16, v8, %[q], v0.t\n"    /* v16 = q - a where v0          */
            "vse32.v   v16, (%[a])\n"
            : [vl] "=&r"(vl)
            : [n] "r"(n), [a] "r"(p1), [q] "r"(q)
            : RVV_CLOBBER_ALL, "memory");
        p1 += vl;
        n -= vl;
    }
}
