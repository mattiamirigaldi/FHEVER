#include "kernels.h"
#include "../../SEAL_embedded/lib/parameters.h"     // per Parms
#include "../../SEAL_embedded/lib/ntt.h"            // per ntt_inpl()
#include "../../SEAL_embedded/lib/uintmodarith.h"   // per mul_mod()

#define CVE2_NOINLINE __attribute__((noinline))



__attribute__((noinline)) void profile_SEAL_ntt_inpl(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec)
{
    ntt_inpl(parms, ntt_roots, vec);
    return;
}



// TO DO:
// TOGLI:
// const uint32_t *ntt_roots_ptr = ntt_roots;  // puntatore alla RAM del vettore input                         
// const uint32_t *vec_ptr = vec;              // puntatore alla RAM del vettore input 
void cve2_ntt_ct(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec)
{
    int n                  = parms->coeff_count;               // n_rimanenti = n = coeff_count  
    int logn               = parms->logn;                      // logn        = log2(n)
    uint32_t q             = parms->curr_modulus->value;       // q           = modulus value
    uint32_t q_meno1       = q-1;
    uint32_t const_ratio_0 = parms->curr_modulus->const_ratio[0];
    uint32_t const_ratio_1 = parms->curr_modulus->const_ratio[1];
    int h = 1;
    int tt = n / 2;
    

    const uint32_t *ntt_roots_ptr = ntt_roots;  // puntatore alla RAM del vettore input                         
    const uint32_t *vec_ptr = vec;              // puntatore alla RAM del vettore input   
    int n_rimanenti;                            // n_rimanenti = n

    for (size_t i = 0; i < logn; i++, h *= 2, tt /= 2)  // rounds
    {
        for (size_t j = 0, kstart = 0; j < h; j++, kstart += 2 * tt)  // groups
        {
            n_rimanenti = tt;
            uint32_t s = ntt_roots[h + j]; 
            uint32_t *vec_low_ptr  = &vec[kstart];
            uint32_t *vec_high_ptr = &vec[kstart + tt];


            // ALGORITHM FOR and BUTTERFLY :
            asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
                "1:\n"                                  // etichetta (label) di inizio loop
                "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                        // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

                // SET VL:
                "vsetvli t0, %[n_rimanenti], e32, m1\n"

                // LOAD:
                "vle32.v v2, 0(%[vec_high_ptr])\n"          // v2 = V = vec[k + tt]
                
                // MUL MOD:     V = mul_mod(vec[k + tt], s, mod);
                // 1) MUL WIDE:
                "vmul.vx v1, v2, %[s]\n"                  // v1 = 32LSB( V*S )   diventa input_0 nella barett
                "vmulhu.vx v2, v2, %[s]\n"                // v2 = 32MSB( V*S )   diventa input_1 nella barrett
                // 2) BARRETT:
                // 2.1) ROUND 1:
                "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
                "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
                "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
                "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
                "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
                "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
                // 2.2) ROUND 2:
                "vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
                "vmulhu.vx v8, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
                "vadd.vv v9, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
                "vmsgtu.vv v0, v6, v9\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
                "vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
                "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
                "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
                "vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
                // 2.3) BARRETT SUBTRACTION:
                "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
                "vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp
                // 2.4) SHIFT RESULT ( su tmp = v11 ):
                "vmsgtu.vx v0, v11, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                        // v0[i] = 0                             se v11[i] <= q-1                                      
                "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                "vsub.vv v3, v2, v11\n"                 // v3[i] = v11 - v2  =  a[i]-q = a[i]-q
                                                        // v3[i] = v11 - v2  =  a[i]-0 = a[i]
                                                        // v3[i] = V = mul_mod(vec[k + tt], s, mod);

                // LOAD:
                "vle32.v v1, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]

                // A QUESTO PUNTO:
                // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U = vec[k]

                // ADD_MOD      vec[k] = add_mod(u, v, mod);       
                // 1) ADD_NOCARRY_UINT32:
                "vadd.vv v4, v1, v3\n"                  // v4 = v1 + v3 = U + V*S mod Q
                // 2) SHIFT_RESULT:
                "vmsgtu.vx v0, v4, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                        // v0[i] = 0                             se v4[i] <= q-1                                      
                "vsub.vx v2, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                "vand.vx v2, v2, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                "vsub.vv v4, v2, v4\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                        // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                
                // A QUESTO PUNTO:
                // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U = vec[k]
                // v4[i] = add_mod(u, v, mod);    



                // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
                // 1) NEG_MOD:
                "vmsgtu.vx v0, v3, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                            // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
                "vsub.vx v2, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                            // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
                "vsub.vx v5, v3, %[q]\n"    // v5[i] = q - v3
                "vand.vv v2, v2, v5\n"      // se v2[i] = 0xFFFFFFFF -> v2[i] = q - v3
                                            // se v2[i] = 0x00000000 -> v2[i] = 0
                // A QUESTO PUNTO:
                // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U = vec[k]
                // v4[i] = add_mod(u, v, mod); 
                // v2[i] = neg_mod(v, mod)

                // 2) ADD_MOD:
                // 2.1) ADD_NOCARRY_UINT32:
                "vadd.vv v5, v1, v2\n"                  // v5 = v1 + v2
                // 2.2) SHIFT_RESULT:
                "vmsgtu.vx v0, v5, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v5[i] >  q-1 
                                                        // v0[i] = 0                             se v5[i] <= q-1                                      
                "vsub.vx v6, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                "vand.vx v6, v6, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v6[i] = q & v1 = q & 0x00000000 = 0                                  
                "vsub.vv v5, v6, v5\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                        // v5[i] = v5 - v6 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                // A QUESTO PUNTO:
                // v3[i] = V               = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U               = vec[k]
                // v4[i] = vec[k]          = add_mod(u, v, mod); 
                // v2[i] = neg_mod(v, mod)
                // v5[i] = vec[k + tt]     = sub_mod(u, v, mod);


                // STORE:
                "vse32.v v4, 0(%[vec_low_ptr])\n"     
                "vse32.v v5, 0(%[vec_high_ptr])\n"     

                // AGGIORNAMENTO PUNTATORI:
                "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
                "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
                "add %[vec_low_ptr], %[vec_low_ptr], t1\n"      // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
                "add %[vec_high_ptr], %[vec_high_ptr], t1\n"    // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 

                // LOOP:
                "j 1b\n"                                    // salta alla label "1" (b = backward)
                "2:\n"                                      // etichetta (label) di fine loop
                
                : [n_rimanenti] "+r"(n_rimanenti), [vec_low_ptr] "+r"(vec_low_ptr), [vec_high_ptr] "+r"(vec_high_ptr)                                                    // list output operands 
                : [s] "r" (s), [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1)
                : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "memory"
            );
        }
    }
    return;    
}




void cve2_ntt_ct_bar_seal(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec, uint32_t *v)
{
    int n                  = parms->coeff_count;               // n_rimanenti = n = coeff_count  
    int logn               = parms->logn;                      // logn        = log2(n)
    uint32_t q             = parms->curr_modulus->value;       // q           = modulus value
    uint32_t q_meno1       = q-1;
    int h = 1;
    int tt = n / 2;
    int n_rimanenti;                            // n_rimanenti = n
    Modulus *mod = parms->curr_modulus;         // struct Modulus che contiene il valore del modulo e i costanti per la barrett reduction
    


    for (size_t i = 0; i < logn; i++, h *= 2, tt /= 2)  // rounds
    {
        for (size_t j = 0, kstart = 0; j < h; j++, kstart += 2 * tt)  // groups
        {
            n_rimanenti = tt;
            uint32_t s = ntt_roots[h + j]; 
            uint32_t *vec_low_ptr  = &vec[kstart];
            uint32_t *vec_high_ptr = &vec[kstart + tt];
            uint32_t *v_ptr = &v[0];    // reset v_ptr
            

            for (size_t k = 0; k < tt; k++)  
            {
                v[k] = mul_mod(vec_high_ptr[k], s, mod);
            }

            // ALGORITHM FOR + BUTTERFLY SENZA MUL_MOD:
            asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
                "1:\n"                                  // etichetta (label) di inizio loop
                "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                        // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

                // SET VL:
                "vsetvli t0, %[n_rimanenti], e32, m1\n"
                
                // LOAD:
                "vle32.v v1, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]
                "vle32.v v3, 0(%[v_ptr])\n"             // v3[i] = V = mul_mod(vec[k + tt], s, mod);

                // A QUESTO PUNTO:
                // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U = vec[k]

                // ADD_MOD      vec[k] = add_mod(u, v, mod);       
                // 1) ADD_NOCARRY_UINT32:
                "vadd.vv v4, v1, v3\n"                  // v4 = v1 + v3 = U + V*S mod Q
                // 2) SHIFT_RESULT:
                "vmsgtu.vx v0, v4, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                        // v0[i] = 0                             se v4[i] <= q-1                                      
                "vsub.vx v2, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                "vand.vx v2, v2, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                "vsub.vv v4, v2, v4\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                        // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                
                // A QUESTO PUNTO:
                // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U = vec[k]
                // v4[i] = add_mod(u, v, mod);    



                // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
                // 1) NEG_MOD:
                "vmsgtu.vx v0, v3, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                            // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
                "vsub.vx v2, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                            // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
                "vsub.vx v5, v3, %[q]\n"    // v5[i] = q - v3
                "vand.vv v2, v2, v5\n"      // se v2[i] = 0xFFFFFFFF -> v2[i] = q - v3
                                            // se v2[i] = 0x00000000 -> v2[i] = 0
                // A QUESTO PUNTO:
                // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U = vec[k]
                // v4[i] = add_mod(u, v, mod); 
                // v2[i] = neg_mod(v, mod)

                // 2) ADD_MOD:
                // 2.1) ADD_NOCARRY_UINT32:
                "vadd.vv v5, v1, v2\n"                  // v5 = v1 + v2
                // 2.2) SHIFT_RESULT:
                "vmsgtu.vx v0, v5, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v5[i] >  q-1 
                                                        // v0[i] = 0                             se v5[i] <= q-1                                      
                "vsub.vx v6, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                "vand.vx v6, v6, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v6[i] = q & v1 = q & 0x00000000 = 0                                  
                "vsub.vv v5, v6, v5\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                        // v5[i] = v5 - v6 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                // A QUESTO PUNTO:
                // v3[i] = V               = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U               = vec[k]
                // v4[i] = vec[k]          = add_mod(u, v, mod); 
                // v2[i] = neg_mod(v, mod)
                // v5[i] = vec[k + tt]     = sub_mod(u, v, mod);


                // STORE:
                "vse32.v v4, 0(%[vec_low_ptr])\n"     
                "vse32.v v5, 0(%[vec_high_ptr])\n"     

                // AGGIORNAMENTO PUNTATORI:
                "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
                "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
                "add %[v_ptr], %[v_ptr], t1\n"                  // v       = v       + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
                "add %[vec_low_ptr], %[vec_low_ptr], t1\n"      // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
                "add %[vec_high_ptr], %[vec_high_ptr], t1\n"    // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 

                // LOOP:
                "j 1b\n"                                    // salta alla label "1" (b = backward)
                "2:\n"                                      // etichetta (label) di fine loop
                
                : [n_rimanenti] "+r"(n_rimanenti), [v_ptr] "+r" (v_ptr), [vec_low_ptr] "+r"(vec_low_ptr), [vec_high_ptr] "+r"(vec_high_ptr)                                                    // list output operands 
                : [q] "r" (q), [q_meno1] "r" (q_meno1)
                : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "memory"
            );
        }
    }
    return;   
}







/////////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////////
//                                        M 4                                              //
/////////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////////
void cve2_ntt_ct_m4(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec){
    int n                  = parms->coeff_count;               // n_rimanenti = n = coeff_count  
    int logn               = parms->logn;                      // logn        = log2(n)
    uint32_t q             = parms->curr_modulus->value;       // q           = modulus value
    uint32_t q_meno1       = q-1;
    uint32_t const_ratio_0 = parms->curr_modulus->const_ratio[0];
    uint32_t const_ratio_1 = parms->curr_modulus->const_ratio[1];
    int h = 1;
    int tt = n / 2;
    

    const uint32_t *ntt_roots_ptr = ntt_roots;  // puntatore alla RAM del vettore input                         
    const uint32_t *vec_ptr = vec;              // puntatore alla RAM del vettore input   
    int n_rimanenti;                            // n_rimanenti = n

    for (size_t i = 0; i < logn; i++, h *= 2, tt /= 2)  // rounds
    {
        for (size_t j = 0, kstart = 0; j < h; j++, kstart += 2 * tt)  // groups
        {
            n_rimanenti = tt;
            uint32_t s = ntt_roots[h + j]; 
            uint32_t *vec_low_ptr  = &vec[kstart];
            uint32_t *vec_high_ptr = &vec[kstart + tt];


            // ALGORITHM BUTTERFLY :
            asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
                "1:\n"                                  // etichetta (label) di inizio loop
                "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                        // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

                // SET VL:
                "vsetvli t0, %[n_rimanenti], e32, m4\n"

                // LOAD:
                "vle32.v v8, 0(%[vec_high_ptr])\n"          // v8 = V = vec[k + tt]
                
                // MUL MOD:     V = mul_mod(vec[k + tt], s, mod);
                // 1) MUL WIDE:
                "vmul.vx v4, v8, %[s]\n"                  // v4 = 32LSB( V*S )   diventa input_0 nella barett
                "vmulhu.vx v8, v8, %[s]\n"                // v8 = 32MSB( V*S )   diventa input_1 nella barrett
                // 2) BARRETT:
                // ROUND 1:
                "vmulhu.vx v12, v4, %[const_ratio_0]\n"  // v12 = right_hw      = input_0 * const_ratio_0         
                "vmul.vx v16, v4, %[const_ratio_1]\n"    // v16 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
                "vmulhu.vx v20, v4, %[const_ratio_1]\n"  // v20 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
                "vadd.vv v24, v12, v16\n"                // v24 = middle_low    = right_hw + middle_temp_0
                "vmsgtu.vv v0, v12, v24\n"               // v0  = mid_low_carry = 1 (se v12>v24)
                "vadd.vv v20, v20, v0\n"                 // v20 = middle_hw     = middle_temp_1 + mid_low_carry
                // ROUND 2:
                "vmul.vx v16, v8, %[const_ratio_0]\n"    // v16 = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
                "vmulhu.vx v12, v8, %[const_ratio_0]\n"  // v12 = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
                "vadd.vv v28, v24, v16\n"                // v28 = middle_2_low    = middle_low + middle_2_temp_0
                "vmsgtu.vv v0, v24, v28\n"               // v0  = mid_2_low_carry = 1 (se v6>v9)
                "vadd.vv v24, v12, v0\n"                 // v24 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
                "vmul.vx v28, v8, %[const_ratio_1]\n"    // v28 = tmp = 32LSB( input_1 * const_ratio_1 )
                "vadd.vv v28, v28, v20\n"                // v28 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
                "vadd.vv v28, v28, v24\n"                // v28 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
                // BARRETT SUBTRACTION:
                "vmul.vx v28, v28, %[q]\n"               // v28 = tmp = 32LSB( tmp * q )
                "vsub.vv v28, v28, v4\n"                 // v28 = tmp = input_0 - tmp
                // SHIFT RESULT ( su tmp = v11 ):
                "vmsgtu.vx v0, v28, %[q_meno1]\n"       // v0[i]  = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                        // v0[i]  = 0                             se v11[i] <= q-1                                      
                "vsub.vx v4, v0, x0\n"                  // v4[i]  = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v4[i]  = 0 - 0 = 0x00000000       se v0[i] = 0 
                "vand.vx v8, v4, %[q]\n"                // v8[i]  = q & v1 = q & 0xFFFFFFFF = q
                                                        // v8[i]  = q & v1 = q & 0x00000000 = 0                                  
                "vsub.vv v12, v8, v28\n"                // v12[i] = v28 - v8 =  a[i]-q = a[i]-q
                                                        // v12[i] = v28 - v8 =  a[i]-0 = a[i]

                                                        // v12[i] = V = mul_mod(vec[k + tt], s, mod);

                // LOAD:
                "vle32.v v4, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]

                // A QUESTO PUNTO:
                // v12[i] = V = mul_mod(vec[k + tt], s, mod);
                // v4[i]  = U = vec[k]

                // ADD_MOD      vec[k] = add_mod(u, v, mod);       
                // 1) ADD_NOCARRY_UINT32:
                "vadd.vv v16, v4, v12\n"                  // v16 = v4 + v12 = U + V*S mod Q
                // 2) SHIFT_RESULT:
                "vmsgtu.vx v0, v16, %[q_meno1]\n"       // v0[i]  = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                        // v0[i]  = 0                             se v4[i] <= q-1                                      
                "vsub.vx v8, v0, x0\n"                  // v8[i]  = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v8[i]  = 0 - 0 = 0x00000000       se v0[i] = 0 
                "vand.vx v8, v8, %[q]\n"                // v8[i]  = q & v1 = q & 0xFFFFFFFF = q
                                                        // v8[i]  = q & v1 = q & 0x00000000 = 0                                  
                "vsub.vv v16, v8, v16\n"                // v16[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                        // v16[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                
                // A QUESTO PUNTO:
                // v12[i] = V = mul_mod(vec[k + tt], s, mod);
                // v4[i]  = U = vec[k]
                // v16[i] = add_mod(u, v, mod);    



                // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
                // 1) NEG_MOD:
                "vmsgtu.vx v0, v12, x0\n"   // se v12[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                            // se v12[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
                "vsub.vx v8, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                            // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
                "vsub.vx v20, v12, %[q]\n"  // v20[i] = q - v3
                "vand.vv v8, v8, v20\n"     // se v8[i] = 0xFFFFFFFF -> v8[i] = q - v3
                                            // se v8[i] = 0x00000000 -> v8[i] = 0
                // A QUESTO PUNTO:
                // v12[i] = V = mul_mod(vec[k + tt], s, mod);
                // v4[i]  = U = vec[k]
                // v16[i] = add_mod(u, v, mod); 
                // v8[i]  = neg_mod(v, mod)

                // 2) ADD_MOD:
                // 2.1) ADD_NOCARRY_UINT32:
                "vadd.vv v20, v4, v8\n"                  // v20 = v4 + v8
                // 2.2) SHIFT_RESULT:
                "vmsgtu.vx v0, v20, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v5[i] >  q-1 
                                                         // v0[i] = 0                             se v5[i] <= q-1                                      
                "vsub.vx v24, v0, x0\n"                  // v24[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                         // v24[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                "vand.vx v24, v24, %[q]\n"               // v24[i] = q & v1 = q & 0xFFFFFFFF = q
                                                         // v24[i] = q & v1 = q & 0x00000000 = 0                                  
                "vsub.vv v20, v24, v20\n"                // v20[i] = v20 - v24 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                         // v20[i] = v20 - v24 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                // A QUESTO PUNTO:
                // v12[i] = V               = mul_mod(vec[k + tt], s, mod);
                // v4[i]  = U               = vec[k]
                // v16[i] = vec[k]          = add_mod(u, v, mod); 
                // v8[i]  = neg_mod(v, mod)
                // v20[i] = vec[k + tt]     = sub_mod(u, v, mod);


                // STORE:
                "vse32.v v16, 0(%[vec_low_ptr])\n"     // store in vec_low_ptr  perchè ntt è in-place
                "vse32.v v20, 0(%[vec_high_ptr])\n"    // store in vec_high_ptr perchè ntt è in-place 

                // AGGIORNAMENTO PUNTATORI:
                "sub %[n_rimanenti], %[n_rimanenti], t0\n"     // n_rim   = n_rim - t0   = n_rim - vl  
                "slli t1, t0, 2\n"                             // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
                "add %[vec_low_ptr], %[vec_low_ptr], t1\n"     // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
                "add %[vec_high_ptr], %[vec_high_ptr], t1\n"   // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 

                // LOOP:
                "j 1b\n"                                    // salta alla label "1" (b = backward)
                "2:\n"                                      // etichetta (label) di fine loop
                
                : [n_rimanenti] "+r"(n_rimanenti), [vec_low_ptr] "+r"(vec_low_ptr), [vec_high_ptr] "+r"(vec_high_ptr)                                                    // list output operands 
                : [s] "r" (s), [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1)
                : "t0", "t1", "v0", "v4", "v8", "v12", "v16", "v20", "v24", "v28", "memory"
            );
        }
    }
    return;   
}



void cve2_ntt_ct_bar_seal_m4(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec, uint32_t *v)
{
    int n                  = parms->coeff_count;               // n_rimanenti = n = coeff_count  
    int logn               = parms->logn;                      // logn        = log2(n)
    uint32_t q             = parms->curr_modulus->value;       // q           = modulus value
    uint32_t q_meno1       = q-1;
    int h = 1;
    int tt = n / 2;
    int n_rimanenti;                            // n_rimanenti = n
    Modulus *mod = parms->curr_modulus;         // struct Modulus che contiene il valore del modulo e i costanti per la barrett reduction
    


    for (size_t i = 0; i < logn; i++, h *= 2, tt /= 2)  // rounds
    {
        for (size_t j = 0, kstart = 0; j < h; j++, kstart += 2 * tt)  // groups
        {
            n_rimanenti = tt;
            uint32_t s = ntt_roots[h + j]; 
            uint32_t *vec_low_ptr  = &vec[kstart];
            uint32_t *vec_high_ptr = &vec[kstart + tt];
            uint32_t *v_ptr = &v[0];    // reset v_ptr
            

            for (size_t k = 0; k < tt; k++)  
            {
                v[k] = mul_mod(vec_high_ptr[k], s, mod);
            }

            // ALGORITHM FOR + BUTTERFLY SENZA MUL_MOD:
            asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
                "1:\n"                                  // etichetta (label) di inizio loop
                "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                        // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

                // SET VL:
                "vsetvli t0, %[n_rimanenti], e32, m4\n"
                
                // LOAD:
                "vle32.v v4, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]
                "vle32.v v12, 0(%[v_ptr])\n"             // v3[i] = V = mul_mod(vec[k + tt], s, mod);

                // A QUESTO PUNTO:
                // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U = vec[k]

                // ADD_MOD      vec[k] = add_mod(u, v, mod);       
                // 1) ADD_NOCARRY_UINT32:
                "vadd.vv v16, v4, v12\n"                  // v4 = v1 + v3 = U + V*S mod Q
                // 2) SHIFT_RESULT:
                "vmsgtu.vx v0, v16, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                        // v0[i] = 0                             se v4[i] <= q-1                                      
                "vsub.vx v8, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                "vand.vx v8, v8, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                "vsub.vv v16, v8, v16\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                        // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                
                // A QUESTO PUNTO:
                // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U = vec[k]
                // v4[i] = add_mod(u, v, mod);    



                // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
                // 1) NEG_MOD:
                "vmsgtu.vx v0, v12, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                            // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
                "vsub.vx v8, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                            // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
                "vsub.vx v20, v12, %[q]\n"    // v5[i] = q - v3
                "vand.vv v8, v8, v20\n"      // se v2[i] = 0xFFFFFFFF -> v2[i] = q - v3
                                            // se v2[i] = 0x00000000 -> v2[i] = 0
                // A QUESTO PUNTO:
                // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U = vec[k]
                // v4[i] = add_mod(u, v, mod); 
                // v2[i] = neg_mod(v, mod)

                // 2) ADD_MOD:
                // 2.1) ADD_NOCARRY_UINT32:
                "vadd.vv v20, v4, v8\n"                  // v5 = v1 + v2
                // 2.2) SHIFT_RESULT:
                "vmsgtu.vx v0, v20, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v5[i] >  q-1 
                                                        // v0[i] = 0                             se v5[i] <= q-1                                      
                "vsub.vx v24, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                "vand.vx v24, v24, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v6[i] = q & v1 = q & 0x00000000 = 0                                  
                "vsub.vv v20, v24, v20\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                        // v5[i] = v5 - v6 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                // A QUESTO PUNTO:
                // v3[i] = V               = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U               = vec[k]
                // v4[i] = vec[k]          = add_mod(u, v, mod); 
                // v2[i] = neg_mod(v, mod)
                // v5[i] = vec[k + tt]     = sub_mod(u, v, mod);


                // STORE:
                "vse32.v v16, 0(%[vec_low_ptr])\n"     
                "vse32.v v20, 0(%[vec_high_ptr])\n"     

                // AGGIORNAMENTO PUNTATORI:
                "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
                "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
                "add %[v_ptr], %[v_ptr], t1\n"                  // v       = v       + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
                "add %[vec_low_ptr], %[vec_low_ptr], t1\n"      // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
                "add %[vec_high_ptr], %[vec_high_ptr], t1\n"    // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 

                // LOOP:
                "j 1b\n"                                    // salta alla label "1" (b = backward)
                "2:\n"                                      // etichetta (label) di fine loop
                
                : [n_rimanenti] "+r"(n_rimanenti), [v_ptr] "+r" (v_ptr), [vec_low_ptr] "+r"(vec_low_ptr), [vec_high_ptr] "+r"(vec_high_ptr)                                                    // list output operands 
                : [q] "r" (q), [q_meno1] "r" (q_meno1)
                : "t0", "t1", "v0", "v4", "v8", "v12", "v16", "v20", "v24", "memory"
            );
        }
    }
    return;
}







/////////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////////
//                                  M1 GATHER                                              //
/////////////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////////////
CVE2_NOINLINE void cve2_gather_load(uint32_t *restrict start_addr, uint32_t *restrict u_gathered, uint32_t *restrict v_gathered, uint32_t *restrict ntt_roots, uint32_t *restrict ntt_roots_gathered, int tt, int h){
    for(int j=0; j<h; j++){
        int kstart = j*2*tt;
        for(int z=0; z<tt; z++){
            int index = j*tt + z;
            u_gathered[index] = start_addr[kstart +z];           // gather di U
            v_gathered[index] = start_addr[kstart +z + tt];      // gather di V
            ntt_roots_gathered[index]   = ntt_roots[h + j];                      // gather dei roots
        }
    }
}

CVE2_NOINLINE void cve2_strided_load(uint32_t *start_addr, uint32_t *u_gathered, uint32_t *v_gathered, int tt, int n){
    const uint32_t *start_addr_u_ptr   = start_addr;                
    const uint32_t *start_addr_v_ptr   = start_addr + tt;                
    const uint32_t *u_gathered_ptr   = u_gathered;                
    const uint32_t *v_gathered_ptr   = v_gathered;                
    int n_rimanenti_strided = n/2;
    uint32_t stride_byte = 8;


    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti_strided], 2f\n"     // se n_rimanenti_strided  > 0  continua 
                                                // se n_rimanenti_strided <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti_strided], e32, m1\n"
        
        // LOAD STRIDED di U e V:
        "vlse32.v v1, 0(%[start_addr_u_ptr]), %[stride_byte]\n"    // v1[i] = a con stride
        "vlse32.v v2, 0(%[start_addr_v_ptr]), %[stride_byte]\n"    // v2[i] = a con stride


        // STORE:
        "vse32.v v1, 0(%[u_gathered_ptr])\n"
        "vse32.v v2, 0(%[v_gathered_ptr])\n"     
        

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti_strided], %[n_rimanenti_strided], t0\n"
        // a_ptr avanza di:  vl * stride_byte
        "mul t1, t0, %[stride_byte]\n"
        "add %[start_addr_u_ptr], %[start_addr_u_ptr], t1\n"
        "add %[start_addr_v_ptr], %[start_addr_v_ptr], t1\n"
        // b_ptr avanza di: vl * sizeof(elemento)
        "slli t1, t0, 2\n"
        "add %[u_gathered_ptr], %[u_gathered_ptr], t1\n"
        "add %[v_gathered_ptr], %[v_gathered_ptr], t1\n"

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti_strided] "+r"(n_rimanenti_strided), [start_addr_u_ptr] "+r" (start_addr_u_ptr), [start_addr_v_ptr] "+r" (start_addr_v_ptr), [u_gathered_ptr] "+r" (u_gathered_ptr), [v_gathered_ptr] "+r" (v_gathered_ptr)
        : [stride_byte] "r" (stride_byte)
        : "t0", "t1", "v1", "v2", "memory"
    );
}


// SERVE STORE PERCHE' LAVORANDO SU PIU' GRUPPI ADESSO HO:
// VETTORE U_finale = contiene risultati di tutte le add_mod dei vari gruppi = add, add, add, add, ...
// VETTORE V_finale = contiene risultati di tutte le sub_mod dei vari grupp  = sub, sub, sub, sub, ...
// DEVO FARE SCATTER STORE PER RIMETTERE TUTTO NELL'ORDINE GIUSTO IN VEC     = add, add | sub, sub | add, add | sub, sub | ...
CVE2_NOINLINE void cve2_scatter_store(uint32_t *restrict vec, uint32_t *restrict u_gathered, uint32_t *restrict v_gathered, int h, int tt) {
    for (int j = 0; j < h; j++) {
        int kstart = j * 2 * tt;

        for (int z = 0; z < tt; z++) {
            int index = j * tt + z;

            vec[kstart + z]      = u_gathered[index];
            vec[kstart + tt + z] = v_gathered[index];
        }
    }
}



CVE2_NOINLINE void cve2_kernel_start(int n, Modulus *restrict mod, uint32_t q, uint32_t q_meno1, const uint32_t ntt_root, uint32_t *restrict vec){
    //int n                  = parms->coeff_count;               // n_rimanenti = n = coeff_count  
    //uint32_t q             = parms->curr_modulus->value;       // q           = modulus value
    //uint32_t q_meno1       = q-1;
    ///int h = 1;
    int tt = n / 2;
    int n_rimanenti = tt;                            // n_rimanenti = n
    //Modulus *mod = parms->curr_modulus;         // struct Modulus che contiene il valore del modulo e i costanti per la barrett reduction
    
    
    uint32_t s = ntt_root; 
    uint32_t *restrict vec_low_ptr  = &vec[0];
    uint32_t *restrict vec_high_ptr = &vec[tt];
    //uint32_t *restrict v_ptr = &v[0];    // reset v_ptr
    

    for (int k = 0; k < tt; k++)  
    {
        vec_high_ptr[k] = mul_mod(vec_high_ptr[k], s, mod);
    }

    uint32_t *restrict v_ptr = &vec_high_ptr[0];    // reset v_ptr

    
    // ALGORITHM FOR + BUTTERFLY SENZA MUL_MOD:
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"
        
        // LOAD:
        "vle32.v v1, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]
        "vle32.v v3, 0(%[v_ptr])\n"             // v3[i] = V = mul_mod(vec[k + tt], s, mod);

        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]

        // ADD_MOD      vec[k] = add_mod(u, v, mod);       
        // 1) ADD_NOCARRY_UINT32:
        "vadd.vv v4, v1, v3\n"                  // v4 = v1 + v3 = U + V*S mod Q
        // 2) SHIFT_RESULT:
        "vmsgtu.vx v0, v4, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                // v0[i] = 0                             se v4[i] <= q-1                                      
        "vsub.vx v2, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v2, v2, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v4, v2, v4\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        
        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]
        // v4[i] = add_mod(u, v, mod);    



        // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
        // 1) NEG_MOD:
        "vmsgtu.vx v0, v3, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                    // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
        "vsub.vx v2, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                    // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
        "vsub.vx v5, v3, %[q]\n"    // v5[i] = q - v3
        "vand.vv v2, v2, v5\n"      // se v2[i] = 0xFFFFFFFF -> v2[i] = q - v3
                                    // se v2[i] = 0x00000000 -> v2[i] = 0
        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]
        // v4[i] = add_mod(u, v, mod); 
        // v2[i] = neg_mod(v, mod)

        // 2) ADD_MOD:
        // 2.1) ADD_NOCARRY_UINT32:
        "vadd.vv v5, v1, v2\n"                  // v5 = v1 + v2
        // 2.2) SHIFT_RESULT:
        "vmsgtu.vx v0, v5, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v5[i] >  q-1 
                                                // v0[i] = 0                             se v5[i] <= q-1                                      
        "vsub.vx v6, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v6, v6, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v6[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v5, v6, v5\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v5[i] = v5 - v6 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        // A QUESTO PUNTO:
        // v3[i] = V               = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U               = vec[k]
        // v4[i] = vec[k]          = add_mod(u, v, mod); 
        // v2[i] = neg_mod(v, mod)
        // v5[i] = vec[k + tt]     = sub_mod(u, v, mod);


        // STORE:
        "vse32.v v4, 0(%[vec_low_ptr])\n"     
        "vse32.v v5, 0(%[vec_high_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[v_ptr], %[v_ptr], t1\n"                  // v       = v       + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[vec_low_ptr], %[vec_low_ptr], t1\n"      // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[vec_high_ptr], %[vec_high_ptr], t1\n"    // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [v_ptr] "+r" (v_ptr), [vec_low_ptr] "+r"(vec_low_ptr), [vec_high_ptr] "+r"(vec_high_ptr)                                                    // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1)
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "memory"
    );
    return;
}




CVE2_NOINLINE void cve2_kernel_middle_1(Modulus *restrict mod, uint32_t q, uint32_t q_meno1, const uint32_t ntt_root, uint32_t *restrict vec, int tt, int kstart){
    //uint32_t q             = parms->curr_modulus->value;       // q           = modulus value
    //uint32_t q_meno1       = q-1;
    //Modulus *mod = parms->curr_modulus;         // struct Modulus che contiene il valore del modulo e i costanti per la barrett reduction
    
    
    //uint32_t s = ntt_root; 
    int n_rimanenti = tt;
    uint32_t * restrict vec_low_ptr  = &vec[kstart];
    uint32_t *restrict vec_high_ptr = &vec[kstart+tt];
    //uint32_t *restrict v_ptr = &v[0];    // reset v_ptr
    

    for (int k = 0; k < tt; k++)  
    {
        vec_high_ptr[k] = mul_mod(vec_high_ptr[k], ntt_root, mod);
    }
    uint32_t *restrict v_ptr = &vec_high_ptr[0];    // reset v_ptr


    // ALGORITHM FOR + BUTTERFLY SENZA MUL_MOD:
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"
        
        // LOAD:
        "vle32.v v1, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]
        "vle32.v v3, 0(%[v_ptr])\n"             // v3[i] = V = mul_mod(vec[k + tt], s, mod);

        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]

        // ADD_MOD      vec[k] = add_mod(u, v, mod);       
        // 1) ADD_NOCARRY_UINT32:
        "vadd.vv v4, v1, v3\n"                  // v4 = v1 + v3 = U + V*S mod Q
        // 2) SHIFT_RESULT:
        "vmsgtu.vx v0, v4, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                // v0[i] = 0                             se v4[i] <= q-1                                      
        "vsub.vx v2, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v2, v2, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v4, v2, v4\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        
        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]
        // v4[i] = add_mod(u, v, mod);    



        // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
        // 1) NEG_MOD:
        "vmsgtu.vx v0, v3, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                    // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
        "vsub.vx v2, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                    // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
        "vsub.vx v5, v3, %[q]\n"    // v5[i] = q - v3
        "vand.vv v2, v2, v5\n"      // se v2[i] = 0xFFFFFFFF -> v2[i] = q - v3
                                    // se v2[i] = 0x00000000 -> v2[i] = 0
        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]
        // v4[i] = add_mod(u, v, mod); 
        // v2[i] = neg_mod(v, mod)

        // 2) ADD_MOD:
        // 2.1) ADD_NOCARRY_UINT32:
        "vadd.vv v5, v1, v2\n"                  // v5 = v1 + v2
        // 2.2) SHIFT_RESULT:
        "vmsgtu.vx v0, v5, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v5[i] >  q-1 
                                                // v0[i] = 0                             se v5[i] <= q-1                                      
        "vsub.vx v6, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v6, v6, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v6[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v5, v6, v5\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v5[i] = v5 - v6 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        // A QUESTO PUNTO:
        // v3[i] = V               = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U               = vec[k]
        // v4[i] = vec[k]          = add_mod(u, v, mod); 
        // v2[i] = neg_mod(v, mod)
        // v5[i] = vec[k + tt]     = sub_mod(u, v, mod);


        // STORE:
        "vse32.v v4, 0(%[vec_low_ptr])\n"     
        "vse32.v v5, 0(%[vec_high_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[v_ptr], %[v_ptr], t1\n"                  // v       = v       + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[vec_low_ptr], %[vec_low_ptr], t1\n"      // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[vec_high_ptr], %[vec_high_ptr], t1\n"    // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [v_ptr] "+r" (v_ptr), [vec_low_ptr] "+r"(vec_low_ptr), [vec_high_ptr] "+r"(vec_high_ptr)                                                    // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1)
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "memory"
    );
    return;
}




CVE2_NOINLINE void cve2_kernel_middle_2(int n_rimanenti, Modulus *restrict mod, uint32_t q, uint32_t q_meno1, const uint32_t *restrict ntt_root_gathered, uint32_t *restrict u_gathered, uint32_t *restrict v_gathered){
    //uint32_t q             = parms->curr_modulus->value;       // q           = modulus value
    //uint32_t q_meno1       = q-1;
    //Modulus *mod = parms->curr_modulus;         // struct Modulus che contiene il valore del modulo e i costanti per la barrett reduction
    
    //int n_rimanenti = parms->coeff_count / 2;
    const uint32_t *restrict s_ptr        = &ntt_root_gathered[0]; 
    uint32_t *restrict vec_low_ptr  = &u_gathered[0];
    uint32_t *restrict vec_high_ptr = &v_gathered[0];
    //uint32_t *restrict v_ptr = &v[0];    // reset v_ptr
    

    for (int k = 0; k < n_rimanenti; k++)  
    {
        vec_high_ptr[k] = mul_mod(vec_high_ptr[k], s_ptr[k], mod);
    }
    uint32_t *restrict v_ptr = &vec_high_ptr[0];    // reset v_ptr


    // ALGORITHM FOR + BUTTERFLY SENZA MUL_MOD:
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"
        
        // LOAD:
        "vle32.v v1, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]
        "vle32.v v3, 0(%[v_ptr])\n"             // v3[i] = V = mul_mod(vec[k + tt], s, mod);

        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]

        // ADD_MOD      vec[k] = add_mod(u, v, mod);       
        // 1) ADD_NOCARRY_UINT32:
        "vadd.vv v4, v1, v3\n"                  // v4 = v1 + v3 = U + V*S mod Q
        // 2) SHIFT_RESULT:
        "vmsgtu.vx v0, v4, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                // v0[i] = 0                             se v4[i] <= q-1                                      
        "vsub.vx v2, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v2, v2, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v4, v2, v4\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        
        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]
        // v4[i] = add_mod(u, v, mod);    



        // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
        // 1) NEG_MOD:
        "vmsgtu.vx v0, v3, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                    // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
        "vsub.vx v2, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                    // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
        "vsub.vx v5, v3, %[q]\n"    // v5[i] = q - v3
        "vand.vv v2, v2, v5\n"      // se v2[i] = 0xFFFFFFFF -> v2[i] = q - v3
                                    // se v2[i] = 0x00000000 -> v2[i] = 0
        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]
        // v4[i] = add_mod(u, v, mod); 
        // v2[i] = neg_mod(v, mod)

        // 2) ADD_MOD:
        // 2.1) ADD_NOCARRY_UINT32:
        "vadd.vv v5, v1, v2\n"                  // v5 = v1 + v2
        // 2.2) SHIFT_RESULT:
        "vmsgtu.vx v0, v5, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v5[i] >  q-1 
                                                // v0[i] = 0                             se v5[i] <= q-1                                      
        "vsub.vx v6, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v6, v6, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v6[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v5, v6, v5\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v5[i] = v5 - v6 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        // A QUESTO PUNTO:
        // v3[i] = V               = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U               = vec[k]
        // v4[i] = vec[k]          = add_mod(u, v, mod); 
        // v2[i] = neg_mod(v, mod)
        // v5[i] = vec[k + tt]     = sub_mod(u, v, mod);


        // STORE:
        "vse32.v v4, 0(%[vec_low_ptr])\n"     
        "vse32.v v5, 0(%[vec_high_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[v_ptr], %[v_ptr], t1\n"                  // v       = v       + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[vec_low_ptr], %[vec_low_ptr], t1\n"      // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[vec_high_ptr], %[vec_high_ptr], t1\n"    // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [v_ptr] "+r" (v_ptr), [vec_low_ptr] "+r"(vec_low_ptr), [vec_high_ptr] "+r"(vec_high_ptr)                                                    // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1)
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "memory"
    );
    return;
}




void cve2_ntt_ct_gather(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec, uint32_t *v, uint32_t *u_gathered, uint32_t *v_gathered, uint32_t *ntt_roots_gathered){
    int n                  = parms->coeff_count;               // n_rimanenti = n = coeff_count  
    int logn               = parms->logn;                      // logn        = log2(n)
    int h = 1;
    int tt = n / 2;

    Modulus *mod = parms->curr_modulus;         // struct Modulus che contiene il valore del modulo e i costanti per la barrett reduction
    uint32_t q = mod->value;
    uint32_t q_meno1 = q - 1;
    int n_half = n / 2;

    for (int i = 0; i < logn; i++, h *=2, tt /= 2)  // rounds
    {
        // fondere caso i=0 e i=1,2,3 usando un'unica funzione
        if (i == 0){
            uint32_t ntt_root = ntt_roots[h];
            cve2_kernel_start(n, mod, q, q_meno1, ntt_root, vec);
        }
        else if (i > 0 && i <= 3){
            for (int j = 0, kstart = 0; j < h; j++, kstart += 2 * tt)  // groups
            {
                uint32_t ntt_root = ntt_roots[h+j];
                // cve2_kernel_middle_1(Modulus *restrict mod, uint32_t q, uint32_t q_meno1, const uint32_t ntt_root, uint32_t *restrict vec, uint32_t *restrict v, int tt, int kstart){
                cve2_kernel_middle_1(mod, q, q_meno1, ntt_root, vec, tt, kstart);
            }
        }
        else if (i > 3 && i < logn-1){
            cve2_gather_load(vec, u_gathered, v_gathered, ntt_roots, ntt_roots_gathered, tt, h);
            //cve2_kernel_middle_2(parms, ntt_roots_gathered, v, u_gathered, v_gathered);
            cve2_kernel_middle_2(n_half, mod, q, q_meno1, ntt_roots_gathered, u_gathered, v_gathered);
            cve2_scatter_store(vec, u_gathered, v_gathered, h, tt);
        }
        else{
            
            cve2_strided_load(vec, u_gathered, v_gathered, tt, n);
            // QUI POSSO PASSARE NTT_ROOTS PERCHE' SONO CONSECUTIVE
            //cve2_kernel_middle_2(parms, &ntt_roots[n/2], v, u_gathered, v_gathered);
            cve2_kernel_middle_2(n_half, mod, q, q_meno1, &ntt_roots[n/2], u_gathered, v_gathered);
            cve2_scatter_store(vec, u_gathered, v_gathered, h, tt);
            
            /*
            // FUNZIONA: versione alternativa
            cve2_gather_load(vec, u_gathered, v_gathered, ntt_roots, ntt_roots_gathered, n_groups, tt, h);
            cve2_kernel_middle_2(parms, ntt_roots_gathered, vec, v, u_gathered, v_gathered);
            cve2_scatter_store(vec, u_gathered, v_gathered, h, tt);
            */
        }
    }
}


/*
void cve2_ntt_ct_hybrid(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec, uint32_t *v)
{
    int n                  = parms->coeff_count;               // n_rimanenti = n = coeff_count  
    int logn               = parms->logn;                      // logn        = log2(n)
    uint32_t q             = parms->curr_modulus->value;       // q           = modulus value
    uint32_t q_meno1       = q-1;
    int h = 1;
    int tt = n / 2;
    int n_rimanenti;                            // n_rimanenti = n
    Modulus *mod = parms->curr_modulus;         // struct Modulus che contiene il valore del modulo e i costanti per la barrett reduction
    int n_group;
    int VLAMX = VLEN/32;

    for (size_t i = 0; i < logn; i++, h *= 2, tt /= 2)  // rounds
    {    
        if (tt < THRESHOLD) {
            for (size_t j = 0, kstart = 0; j < h; j++, kstart += 2 * tt)  // groups
            {
                n_rimanenti = tt;
                uint32_t s = ntt_roots[h + j]; 
                uint32_t *vec_low_ptr  = &vec[kstart];
                uint32_t *vec_high_ptr = &vec[kstart + tt];
                uint32_t *v_ptr = &v[0];    // reset v_ptr
                

                for (size_t k = 0; k < tt; k++)  
                {
                    v[k] = mul_mod(vec_high_ptr[k], s, mod);
                }

                // ALGORITHM FOR + BUTTERFLY SENZA MUL_MOD:
                asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
                    "1:\n"                                  // etichetta (label) di inizio loop
                    "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                            // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

                    // SET VL:
                    "vsetvli t0, %[n_rimanenti], e32, m1\n"
                    
                    // LOAD:
                    "vle32.v v1, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]
                    "vle32.v v3, 0(%[v_ptr])\n"             // v3[i] = V = mul_mod(vec[k + tt], s, mod);

                    // A QUESTO PUNTO:
                    // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                    // v1[i] = U = vec[k]

                    // ADD_MOD      vec[k] = add_mod(u, v, mod);       
                    // 1) ADD_NOCARRY_UINT32:
                    "vadd.vv v4, v1, v3\n"                  // v4 = v1 + v3 = U + V*S mod Q
                    // 2) SHIFT_RESULT:
                    "vmsgtu.vx v0, v4, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                            // v0[i] = 0                             se v4[i] <= q-1                                      
                    "vsub.vx v2, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                            // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                    "vand.vx v2, v2, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                            // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                    "vsub.vv v4, v2, v4\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                            // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                    
                    // A QUESTO PUNTO:
                    // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                    // v1[i] = U = vec[k]
                    // v4[i] = add_mod(u, v, mod);    



                    // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
                    // 1) NEG_MOD:
                    "vmsgtu.vx v0, v3, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                                // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
                    "vsub.vx v2, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                                // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
                    "vsub.vx v5, v3, %[q]\n"    // v5[i] = q - v3
                    "vand.vv v2, v2, v5\n"      // se v2[i] = 0xFFFFFFFF -> v2[i] = q - v3
                                                // se v2[i] = 0x00000000 -> v2[i] = 0
                    // A QUESTO PUNTO:
                    // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                    // v1[i] = U = vec[k]
                    // v4[i] = add_mod(u, v, mod); 
                    // v2[i] = neg_mod(v, mod)

                    // 2) ADD_MOD:
                    // 2.1) ADD_NOCARRY_UINT32:
                    "vadd.vv v5, v1, v2\n"                  // v5 = v1 + v2
                    // 2.2) SHIFT_RESULT:
                    "vmsgtu.vx v0, v5, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v5[i] >  q-1 
                                                            // v0[i] = 0                             se v5[i] <= q-1                                      
                    "vsub.vx v6, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                            // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                    "vand.vx v6, v6, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                            // v6[i] = q & v1 = q & 0x00000000 = 0                                  
                    "vsub.vv v5, v6, v5\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                            // v5[i] = v5 - v6 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                    // A QUESTO PUNTO:
                    // v3[i] = V               = mul_mod(vec[k + tt], s, mod);
                    // v1[i] = U               = vec[k]
                    // v4[i] = vec[k]          = add_mod(u, v, mod); 
                    // v2[i] = neg_mod(v, mod)
                    // v5[i] = vec[k + tt]     = sub_mod(u, v, mod);


                    // STORE:
                    "vse32.v v4, 0(%[vec_low_ptr])\n"     
                    "vse32.v v5, 0(%[vec_high_ptr])\n"     

                    // AGGIORNAMENTO PUNTATORI:
                    "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
                    "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
                    "add %[v_ptr], %[v_ptr], t1\n"                  // v       = v       + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
                    "add %[vec_low_ptr], %[vec_low_ptr], t1\n"      // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
                    "add %[vec_high_ptr], %[vec_high_ptr], t1\n"    // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 

                    // LOOP:
                    "j 1b\n"                                    // salta alla label "1" (b = backward)
                    "2:\n"                                      // etichetta (label) di fine loop
                    
                    : [n_rimanenti] "+r"(n_rimanenti), [v_ptr] "+r" (v_ptr), [vec_low_ptr] "+r"(vec_low_ptr), [vec_high_ptr] "+r"(vec_high_ptr)                                                    // list output operands 
                    : [q] "r" (q), [q_meno1] "r" (q_meno1)
                    : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "memory"
                );
            }
        }
        else {
            n_group = h*tt/VLAMX;
            for (int j=0; j < n_group; j++){
                uint32_t *vec_low_ptr  = &vec[j*n_group];
                uint32_t *vec_high_ptr = &vec[j*n_group + tt];
                uint32_t *v_ptr = &v[0];    // reset v_ptr
                uint32_t s = ntt_roots[h + j]; 

                for (size_t k = 0; k < VLAMX; k++)  
                {
                    v[k] = mul_mod(vec_high_ptr[k], s, mod);
                }

                // ALGORITHM FOR + BUTTERFLY SENZA MUL_MOD:
                asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
                    //"1:\n"                                  // etichetta (label) di inizio loop
                    //"blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                            // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

                    // SET VL:
                    "vsetvli t0, %[VLAMX], e32, m1\n"
                    
                    // LOAD:
                    "vle32.v v1, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]
                    "vle32.v v3, 0(%[v_ptr])\n"             // v3[i] = V = mul_mod(vec[k + tt], s, mod);

                    // A QUESTO PUNTO:
                    // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                    // v1[i] = U = vec[k]

                    // ADD_MOD      vec[k] = add_mod(u, v, mod);       
                    // 1) ADD_NOCARRY_UINT32:
                    "vadd.vv v4, v1, v3\n"                  // v4 = v1 + v3 = U + V*S mod Q
                    // 2) SHIFT_RESULT:
                    "vmsgtu.vx v0, v4, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                            // v0[i] = 0                             se v4[i] <= q-1                                      
                    "vsub.vx v2, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                            // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                    "vand.vx v2, v2, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                            // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                    "vsub.vv v4, v2, v4\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                            // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                    
                    // A QUESTO PUNTO:
                    // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                    // v1[i] = U = vec[k]
                    // v4[i] = add_mod(u, v, mod);    



                    // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
                    // 1) NEG_MOD:
                    "vmsgtu.vx v0, v3, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                                // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
                    "vsub.vx v2, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                                // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
                    "vsub.vx v5, v3, %[q]\n"    // v5[i] = q - v3
                    "vand.vv v2, v2, v5\n"      // se v2[i] = 0xFFFFFFFF -> v2[i] = q - v3
                                                // se v2[i] = 0x00000000 -> v2[i] = 0
                    // A QUESTO PUNTO:
                    // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                    // v1[i] = U = vec[k]
                    // v4[i] = add_mod(u, v, mod); 
                    // v2[i] = neg_mod(v, mod)

                    // 2) ADD_MOD:
                    // 2.1) ADD_NOCARRY_UINT32:
                    "vadd.vv v5, v1, v2\n"                  // v5 = v1 + v2
                    // 2.2) SHIFT_RESULT:
                    "vmsgtu.vx v0, v5, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v5[i] >  q-1 
                                                            // v0[i] = 0                             se v5[i] <= q-1                                      
                    "vsub.vx v6, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                            // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                    "vand.vx v6, v6, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                            // v6[i] = q & v1 = q & 0x00000000 = 0                                  
                    "vsub.vv v5, v6, v5\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                            // v5[i] = v5 - v6 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                    // A QUESTO PUNTO:
                    // v3[i] = V               = mul_mod(vec[k + tt], s, mod);
                    // v1[i] = U               = vec[k]
                    // v4[i] = vec[k]          = add_mod(u, v, mod); 
                    // v2[i] = neg_mod(v, mod)
                    // v5[i] = vec[k + tt]     = sub_mod(u, v, mod);


                    // STORE:
                    "vse32.v v4, 0(%[vec_low_ptr])\n"     
                    "vse32.v v5, 0(%[vec_high_ptr])\n"     

                    // AGGIORNAMENTO PUNTATORI:
                    //"sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
                    //"slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
                    //"add %[v_ptr], %[v_ptr], t1\n"                  // v       = v       + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
                    //"add %[vec_low_ptr], %[vec_low_ptr], t1\n"      // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
                    //"add %[vec_high_ptr], %[vec_high_ptr], t1\n"    // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 

                    // LOOP:
                    //"j 1b\n"                                    // salta alla label "1" (b = backward)
                    //"2:\n"                                      // etichetta (label) di fine loop
                    
                    : [n_rimanenti] "+r"(n_rimanenti), [v_ptr] "+r" (v_ptr), [vec_low_ptr] "+r"(vec_low_ptr), [vec_high_ptr] "+r"(vec_high_ptr)                                                    // list output operands 
                    : [VLAMX] "r" (VLAMX), [q] "r" (q), [q_meno1] "r" (q_meno1)
                    : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "memory"
                );
            }    
        }
    }
    return;   
}
*/
