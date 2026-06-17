// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT license.

/**
@file polymodmult.c

Polynomial modular multiplication.
*/

#include "polymodmult.h"

#include <stdbool.h>

#include "defines.h"
#include "parameters.h"
#include "sample.h"
#include "string.h"  // memset
#include "uintmodarith.h"
#include "util_print.h"

/**
Helper funciton to multiply two ring polynomials using schoolbook multiplication, without the final
polynomial reduction. The result polynomial will be returned in the first n ZZ elements pointed to
by 'res'.

Note: This function is *not* constant-time, and is mainly useful for testing.

Space req: 'res' must contain space for 2n ZZ elements, where each input polynomial consists of n ZZ
elements (each).

@param[in]  a    Input polynomial 1
@param[in]  b    Input polynomial 2
@param[in]  n    Number of coefficients to multiply
@param[in]  mod  Modulus
@param[out] res  Sized-(2*sizeof(ZZ)) result of [a . b]_mod
*/
void poly_mult_mod_sb_not_reduced(const ZZ *a, const ZZ *b, PolySizeType n, const Modulus *mod,
                                  ZZ *res)
{
    memset(res, 0, 2 * n * sizeof(ZZ));  // This is necessary

    for (PolySizeType i = 0; i < n; i++)
    {
        for (PolySizeType j = 0; j < n; j++)
        {
            // -- Does the following: res[i + j] += a[i] * b[j] (mod p)
            mul_add_mod_inpl(&(res[i + j]), a[i], b[j], mod);
        }
    }
}

/**
Helper function to perform the final polynomial reduction.
Initial address of 'a' and initial address of 'res' may be the same (see: poly_reduce_inpl).

Space req: 'res' must contain space for n ZZ elements (for 'a' with 2n coefficients)

@param[in]  a    Input polynomial
@param[in]  n    Degree to reduce by
@param[in]  mod  Modulus
@param[out] res  Result polynomial
*/
void poly_reduce(const ZZ *a, PolySizeType n, const Modulus *mod, ZZ *res)
{
    for (PolySizeType i = 0; i < n; i++)
    {
        // -- Does the following:
        //    res[i] = (a[i] - a[i + n]) % (ZZ)(mod->value);
        res[i] = sub_mod((a[i]), a[i + n], mod);
    }
}

/**
Helper function to perform the final polynomial reduction in place.

@param[in]  a    In: Input polynomial (of 2n ZZ values);
                 Out: Result polynomial (in first n ZZ values).
@param[in]  n    Degree to reduce by
@param[in]  mod  Modulus
*/
void poly_reduce_inpl(ZZ *a, PolySizeType n, const Modulus *mod)
{
    for (PolySizeType i = 0; i < n; i++)
    {
        // -- Does the following: a[i] = (a[i] - a[i + n]) % (ZZ)(mod->value);
        sub_mod_inpl(&(a[i]), a[i + n], mod);
    }
}

void poly_mult_mod_sb(const ZZ *a, const ZZ *b, PolySizeType n, const Modulus *mod, ZZ *res)
{
    // -- Multiplication (not reduced)
    poly_mult_mod_sb_not_reduced(a, b, n, mod, res);
    // print_poly("not-reduced (expected)", res, 2*n);
    // print_poly_ring("not-reduced", res, 2*n);
    // print_poly_"not-reduced (expected)", res, 2*n);

    // -- Ring reduction
    poly_reduce_inpl(res, n, mod);
    // print_poly("reduced (expected)    ", res, n);
}


void vicuna_neg_mod(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n){
    int n_rimanenti = n;
    const uint32_t *a_ptr = a;
    uint32_t *neg_ptr = neg;

    asm volatile(
        "1:\n"                      // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n" // se n_rimanenti  > 0  continua 
                                    // se n_rimanenti <= 0  salta alla label "2" (f=forward)

        // ALGORTIHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"      // t0 = min(n_rimanenti, VLMAX) = # elementi
        "vle32.v v1, 0(%[a_ptr])\n"
        "vmsgtu.vx v0, v1, x0\n"

        "vmv.v.i v2, 0\n"
        ////"vmerge.vim v2, v2, -1, v0\n"
        //"vsub.vx v3, v0, x0\n"            // sostituisco con vmv e vmerge

        ////"vrsub.vx v3, v1, %[q]\n"
        //"vsub.vx v4, v1, %[q]\n"          // sostituisco con vrsub

        "vrsub.vx v2, v1, %[q], v0.t\n" //TRUCCO MATTIA CON VRSUB
        ////"vand.vv v4, v3, v2\n"

        "vse32.v v2, 0(%[neg_ptr])\n"
        ////"vse32.v v4, 0(%[neg_ptr])\n"
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"  // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                          // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"              // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[neg_ptr], %[neg_ptr], t1\n"          // neg_ptr = neg_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [neg_ptr] "+r"(neg_ptr)
        : [q] "r"(q)
        : "t0", "t1", "v0", "v1", "v3", "v4", "v6", "memory"
    );
    return;
}


void vicuna_add_mod(uint32_t *add_mod, const uint32_t *a, const uint32_t *b, const uint32_t q, int n) {
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t q_meno1 = q-1;                     // q-1 così mediante vmsgtu.vx so quando v1 >= q (vmsgtu.vx restituisce 1 quando > e non >=) 
    uint32_t *add_mod_ptr = add_mod;            // puntatore alla RAM del vettore add_mod (risultato)
   

    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward)        

        // ALGORITHM:
        // 1) ADD_NOCARRY_UINT32:
        "vsetvli t0, %[n_rimanenti], e32, m1\n" // t0 = min(n_rimanenti, VLMAX) = # elementi
        "vle32.v v1, 0(%[a_ptr])\n"             // v1 = a[i]
        "vle32.v v2, 0(%[b_ptr])\n"             // v2 = b[i]
        "vadd.vv v3, v1, v2\n"                  // v3 = v1 + v2 = a[i] + b[i]   (pointwise addition senza carry)
        
        // 2) SHIFT_RESULT:
        "vmsgtu.vx v0, v3, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v3[i] >  q-1 
                                                // v0[i] = 0                             se v3[i] <= q-1                                      
        
        ////"vmv.v.i v1, 0\n"
        ////"vmerge.vim v1, v1, -1, v0\n"
        //"vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        ////"vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v3, v3, %[q], v0.t\n" // TRUCCO MATTIA
        ////"vsub.vv v1, v3, v2\n"                                        
        //"vsub.vv v0, v2, v3\n"                  // v0[i] = v3 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v0[i] = v3 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])

        "vse32.v v3, 0(%[add_mod_ptr])\n"
        ////"vse32.v v1, 0(%[add_mod_ptr])\n"       // salva il vettore v2 nella RAM puntata da sum_ptr (*add_mod)
        
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"  // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                          // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"              // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[b_ptr], %[b_ptr], t1\n"
        "add %[add_mod_ptr], %[add_mod_ptr], t1\n"  // add_mod_ptr = add_mod_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [add_mod_ptr] "+r"(add_mod_ptr)                                                     // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1)                       // list input operands 
        : "t0", "t1", "v0", "v1", "v2", "v3", "memory"  // clobbered registers (quelli che vengono modificati all'interno dell'asm ()    
    );
  
    return;
}
