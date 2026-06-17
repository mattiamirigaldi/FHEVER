#include "kernels.h"
#include "../../SEAL_embedded/lib/parameters.h"     // per Parms
#include "../../SEAL_embedded/lib/ntt.h"            // per ntt_inpl()
#include "../../SEAL_embedded/lib/uintmodarith.h"   // per mul_mod()


#define CVE2_NOINLINE __attribute__((noinline))

#define VRF_BASE_ADDR   0x00070000u
#define VRF_ELEMS       128u
#define VRF_WORD_SIZE   4u
#define VRF_VEC_BYTES   (VRF_ELEMS * VRF_WORD_SIZE)
#define VRF_REG_ADDR(vreg) ((volatile uint32_t *)(VRF_BASE_ADDR + ((vreg) * VRF_VEC_BYTES)))


#define CVE2_VRF_BASE_REG 8
#define CVE2_VRF_VLMAX_WORDS 128
#define CVE2_VRF_BUFFER_WORDS ((32 - CVE2_VRF_BASE_REG) * CVE2_VRF_VLMAX_WORDS)




__attribute__((noinline)) void profile_SEAL_ntt_inpl(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec) {
    ntt_inpl(parms, ntt_roots, vec);
    return;
}



// TO DO:
// TOGLI:
// const uint32_t *ntt_roots_ptr = ntt_roots;  // puntatore alla RAM del vettore input                         
// const uint32_t *vec_ptr = vec;              // puntatore alla RAM del vettore input 
void cve2_ntt_ct(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec) {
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




void cve2_ntt_ct_bar_seal(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec, uint32_t *v) {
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



void cve2_ntt_ct_bar_seal_m4(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec, uint32_t *v) {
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
CVE2_NOINLINE int cve2_gather_load_vrf(uint32_t *restrict vec, const uint32_t *restrict ntt_roots, int j_start, int tt, int h, Modulus *restrict mod, int vreg_u, int vreg_v){
    volatile uint32_t *restrict vrf_u = VRF_REG_ADDR(vreg_u);
    volatile uint32_t *restrict vrf_v = VRF_REG_ADDR(vreg_v);

    int groups_per_vreg = 128 / tt;
    if (groups_per_vreg < 1) {
        groups_per_vreg = 1;
    }

    int groups_left = h - j_start;

    int groups_now = groups_per_vreg;
    if (groups_now > groups_left) {
        groups_now = groups_left;
    }

    volatile uint32_t *restrict u_dst = vrf_u;
    volatile uint32_t *restrict v_dst = vrf_v;

    for (int g = 0; g < groups_now; g++) {

        int j = j_start + g;
        int kstart = j * 2 * tt;

        uint32_t root = ntt_roots[h + j];

        uint32_t *restrict u_src = &vec[kstart];
        uint32_t *restrict v_src = &vec[kstart + tt];

        for (int z = 0; z < tt; z++) {
            *u_dst++ = u_src[z];
            *v_dst++ = mul_mod(v_src[z], root, mod);
        }
    }

    asm volatile("" ::: "memory");

    return groups_now * tt;
}


// LENTO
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


// MESSA IN KERNEL_END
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




CVE2_NOINLINE void cve2_kernel_start(Modulus *restrict mod, uint32_t q, uint32_t q_meno1, const uint32_t ntt_root, uint32_t *restrict vec, int tt, int kstart){
    // VERSIONE ORIGINALE: risultato della mul_mod viene salvato in RAM dentro vec_high_ptr e poi caricato in  VRF con load vettoriale
    int n_rimanenti = tt;

    uint32_t *restrict vec_low_ptr  = &vec[kstart];
    uint32_t *restrict vec_high_ptr = &vec[kstart + tt];

    for (int k = 0; k < tt; k++) {
        vec_high_ptr[k] = mul_mod(vec_high_ptr[k], ntt_root, mod);
    }

    uint32_t *restrict v_ptr = vec_high_ptr;

    asm volatile(
        "1:\n"
        "blez %[n_rimanenti], 2f\n"

        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        "vle32.v v1, 0(%[vec_low_ptr])\n"
        "vle32.v v3, 0(%[v_ptr])\n"

        // add_mod: vec_low = u + v mod q
        "vadd.vv v4, v1, v3\n"
        "vmsgtu.vx v0, v4, %[q_meno1]\n"
        "vsub.vx v2, v0, x0\n"
        "vand.vx v2, v2, %[q]\n"
        "vsub.vv v4, v2, v4\n"

        // neg_mod(v)
        "vmsgtu.vx v0, v3, x0\n"
        "vsub.vx v2, v0, x0\n"
        "vsub.vx v5, v3, %[q]\n"
        "vand.vv v2, v2, v5\n"

        // sub_mod: vec_high = u - v mod q
        "vadd.vv v5, v1, v2\n"
        "vmsgtu.vx v0, v5, %[q_meno1]\n"
        "vsub.vx v6, v0, x0\n"
        "vand.vx v6, v6, %[q]\n"
        "vsub.vv v5, v6, v5\n"

        "vse32.v v4, 0(%[vec_low_ptr])\n"
        "vse32.v v5, 0(%[vec_high_ptr])\n"

        "sub %[n_rimanenti], %[n_rimanenti], t0\n"
        "slli t1, t0, 2\n"
        "add %[v_ptr], %[v_ptr], t1\n"
        "add %[vec_low_ptr], %[vec_low_ptr], t1\n"
        "add %[vec_high_ptr], %[vec_high_ptr], t1\n"

        "j 1b\n"
        "2:\n"

        : [n_rimanenti] "+r"(n_rimanenti),
          [v_ptr] "+r"(v_ptr),
          [vec_low_ptr] "+r"(vec_low_ptr),
          [vec_high_ptr] "+r"(vec_high_ptr)
        : [q] "r"(q),
          [q_meno1] "r"(q_meno1)
        : "t0", "t1",
          "v0", "v1", "v2", "v3", "v4", "v5", "v6",
          "memory"
    );
    
    
    
    /* VERSIONE LENTA: risultato della mul_mod viene salvato direttamente in VRF (con operaz scalari) 
    int n_rimanenti = tt;

    uint32_t *restrict vec_low_ptr  = &vec[kstart];
    uint32_t *restrict vec_high_ptr = &vec[kstart + tt];

    volatile uint32_t *restrict vrf_v3 = VRF_REG_ADDR(3);

    while (n_rimanenti > 0) {

        int vl = n_rimanenti;

        if (vl > CVE2_VRF_VLMAX_WORDS) {
            vl = CVE2_VRF_VLMAX_WORDS;
        }

        
         // Calcolo scalare:
         //
         // v3[k] = mul_mod(vec_high_ptr[k], ntt_root, mod)
         //
         // Però il risultato NON viene salvato in RAM dentro vec_high_ptr.
         // Viene scritto direttamente nella VRF, registro vettoriale v3.
         //
        for (int k = 0; k < vl; k++) {
            vrf_v3[k] = mul_mod(vec_high_ptr[k], ntt_root, mod);
        }

        asm volatile(
            "vsetvli t0, %[vl], e32, m1\n"

            //
             // Carico solo u dalla RAM.
             //
             // v1 = u
             // v3 = v * ntt_root mod q
             //
             // v3 è già stato scritto nella VRF dal for scalare sopra.
             //
            "vle32.v v1, 0(%[vec_low_ptr])\n"

            // add_mod: vec_low = u + v mod q
            "vadd.vv v4, v1, v3\n"
            "vmsgtu.vx v0, v4, %[q_meno1]\n"
            "vsub.vx v2, v0, x0\n"
            "vand.vx v2, v2, %[q]\n"
            "vsub.vv v4, v2, v4\n"

            // neg_mod(v)
            "vmsgtu.vx v0, v3, x0\n"
            "vsub.vx v2, v0, x0\n"
            "vsub.vx v5, v3, %[q]\n"
            "vand.vv v2, v2, v5\n"

            // sub_mod: vec_high = u - v mod q
            "vadd.vv v5, v1, v2\n"
            "vmsgtu.vx v0, v5, %[q_meno1]\n"
            "vsub.vx v6, v0, x0\n"
            "vand.vx v6, v6, %[q]\n"
            "vsub.vv v5, v6, v5\n"

            // Store finale nella posizione corretta di vec
            "vse32.v v4, 0(%[vec_low_ptr])\n"
            "vse32.v v5, 0(%[vec_high_ptr])\n"

            :
            : [vl] "r"(vl),
              [vec_low_ptr] "r"(vec_low_ptr),
              [vec_high_ptr] "r"(vec_high_ptr),
              [q] "r"(q),
              [q_meno1] "r"(q_meno1)
            : "t0",
              "v0", "v1", "v2", "v3", "v4", "v5", "v6",
              "memory"
        );

        n_rimanenti -= vl;
        vec_low_ptr  += vl;
        vec_high_ptr += vl;
    }
    */
    
    
}



// INUTILE: perchè fa la stessa cosa di cve2_kernel_start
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



CVE2_NOINLINE void cve2_kernel_middle_2_vrf(int vl, uint32_t q, uint32_t q_meno1, uint32_t *restrict vec, int j_start, int tt){
    // VERSIONE ORIGINALE: v4 e v4 vengono salvati in RAM con vse32.v e poi gatherati da RAM vs RAM con istruzioni scalari
    volatile uint32_t *restrict vrf_u = VRF_REG_ADDR(1);
    volatile uint32_t *restrict vrf_v = VRF_REG_ADDR(3);

    //
     // vrf_u = U
     // vrf_v = V già moltiplicato:
     //
     //     V = mul_mod(vec[k + tt], root, mod)
     //
     // Dopo questa asm:
     //
     //     vrf_u = add_mod(U, V)
     //     vrf_v = sub_mod(U, V)
     //

    asm volatile(
        "vsetvli t0, %[vl], e32, m1\n"

        // COMMENTANDO LE DUE LOAD OTTENGO: 478011 cycles
        //"vle32.v v1, 0(%[vrf_u])\n"            // COMMENTA PERCHE GATHER_LOAD_VRF CARICA GIA' "u" GATHERATO IN VRF IN v1
        //"vle32.v v3, 0(%[vrf_v])\n"            // COMMENTA PERCHE GATHER_LOAD_VRF CARICA GIA' "v" GATHERATO IN VRF IN v3

        // add_mod(U, V)
        "vadd.vv v4, v1, v3\n"

        "vmsgtu.vx v0, v4, %[q_meno1]\n"
        "vsub.vx v2, v0, x0\n"
        "vand.vx v2, v2, %[q]\n"
        "vsub.vv v4, v2, v4\n"

        // neg_mod(V)
        "vmsgtu.vx v0, v3, x0\n"
        "vsub.vx v2, v0, x0\n"
        "vsub.vx v5, v3, %[q]\n"
        "vand.vv v2, v2, v5\n"

        // sub_mod(U, V)
        "vadd.vv v5, v1, v2\n"

        "vmsgtu.vx v0, v5, %[q_meno1]\n"
        "vsub.vx v6, v0, x0\n"
        "vand.vx v6, v6, %[q]\n"
        "vsub.vv v5, v6, v5\n"

        //
         // Store dei risultati direttamente nei due VRF originali.
         // Così evito VRF_REG_ADDR(4) e VRF_REG_ADDR(5).
         //
        "vse32.v v4, 0(%[vrf_u])\n"
        "vse32.v v5, 0(%[vrf_v])\n"

        :
        : [vl] "r"(vl),
          [q] "r"(q),
          [q_meno1] "r"(q_meno1),
          [vrf_u] "r"(vrf_u),
          [vrf_v] "r"(vrf_v)
        : "t0",
          "v0", "v1", "v2", "v3", "v4", "v5", "v6",
          "memory"
    );

     //
     // Scatter store ottimizzata:
     //
     // Non uso scatter vettoriale, che non hai.
     // Però per ogni gruppo copio blocchi contigui con vle32/vse32.
     //
     // Quindi:
     //
     // VRF compatto:
     //   add add add add | add add add add | ...
     //   sub sub sub sub | sub sub sub sub | ...
     //
     // vec:
     //   add add add add | sub sub sub sub | add add add add | sub sub sub sub | ...
     //

    int groups_now = vl / tt;

    volatile uint32_t *restrict src_u = vrf_u;
    volatile uint32_t *restrict src_v = vrf_v;

    uint32_t *restrict dst_u = &vec[j_start * 2 * tt];
    uint32_t *restrict dst_v = dst_u + tt;

    uint32_t src_step_byte = (uint32_t)(tt * 4);
    uint32_t dst_step_byte = (uint32_t)(2 * tt * 4);

    asm volatile(
        "vsetvli t0, %[tt], e32, m1\n"

        "1:\n"
        "blez %[groups_now], 2f\n"

        // load contigua dal VRF
        "vle32.v v4, 0(%[src_u])\n"
        "vle32.v v5, 0(%[src_v])\n"

        // store contigua dentro vec
        "vse32.v v4, 0(%[dst_u])\n"
        "vse32.v v5, 0(%[dst_v])\n"

        // src_u/src_v avanzano di tt elementi
        "add %[src_u], %[src_u], %[src_step_byte]\n"
        "add %[src_v], %[src_v], %[src_step_byte]\n"
        // dst_u/dst_v avanzano al prossimo gruppo
        "add %[dst_u], %[dst_u], %[dst_step_byte]\n"
        "add %[dst_v], %[dst_v], %[dst_step_byte]\n"

        "addi %[groups_now], %[groups_now], -1\n"

        "j 1b\n"

        "2:\n"

        : [groups_now] "+r"(groups_now),
          [src_u] "+r"(src_u),
          [src_v] "+r"(src_v),
          [dst_u] "+r"(dst_u),
          [dst_v] "+r"(dst_v)
        : [tt] "r"(tt),
          [src_step_byte] "r"(src_step_byte),
          [dst_step_byte] "r"(dst_step_byte)
        : "t0", "v4", "v5", "memory"
    );

    /* VERSIONE LENTA: v4 e v5 vengono salvati direttamente in RAM ma questo richiede una lw e sw scalari quindi è lenta (479064 cycles)
    volatile uint32_t *restrict vrf_add = VRF_REG_ADDR(4); // v4
    volatile uint32_t *restrict vrf_sub = VRF_REG_ADDR(5); // v5

    int groups_now = vl / tt;

    uint32_t *restrict dst_u = &vec[j_start * 2 * tt];
    uint32_t *restrict dst_v = dst_u + tt;

    uint32_t dst_step_byte = (uint32_t)(2 * tt * 4);

    asm volatile(
        "vsetvli t0, %[vl], e32, m1\n"

        //
         // Assumo:
         //   v1 = U
         //   v3 = V già moltiplicato
         //

        // add_mod(U, V)
        "vadd.vv v4, v1, v3\n"

        "vmsgtu.vx v0, v4, %[q_meno1]\n"
        "vsub.vx v2, v0, x0\n"
        "vand.vx v2, v2, %[q]\n"
        "vsub.vv v4, v2, v4\n"

        // neg_mod(V)
        "vmsgtu.vx v0, v3, x0\n"
        "vsub.vx v2, v0, x0\n"
        "vsub.vx v5, v3, %[q]\n"
        "vand.vv v2, v2, v5\n"

        // sub_mod(U, V)
        "vadd.vv v5, v1, v2\n"

        "vmsgtu.vx v0, v5, %[q_meno1]\n"
        "vsub.vx v6, v0, x0\n"
        "vand.vx v6, v6, %[q]\n"
        "vsub.vv v5, v6, v5\n"

        //
         // Ora:
         //   VRF_REG_ADDR(4) contiene v4 = add_mod(U,V)
         //   VRF_REG_ADDR(5) contiene v5 = sub_mod(U,V)
         //
         // Faccio store scalare gatherata:
         //
         //   src_add -> VRF v4
         //   src_sub -> VRF v5
         //
         //   dst_u -> vec blocco U
         //   dst_v -> vec blocco V
         //

        "mv t1, %[src_add]\n"
        "mv t2, %[src_sub]\n"

        "1:\n"
        "blez %[groups_now], 3f\n"

        "mv t3, %[tt]\n"
        "mv t4, %[dst_u]\n"
        "mv t5, %[dst_v]\n"

        "2:\n"
        "blez t3, 4f\n"

        // carico add da VRF v4 e salvo in vec
        "lw t6, 0(t1)\n"
        "sw t6, 0(t4)\n"
        

        // carico sub da VRF v5 e salvo in vec
        "lw t6, 0(t2)\n"
        "sw t6, 0(t5)\n"

        "addi t1, t1, 4\n"
        "addi t2, t2, 4\n"

        "addi t4, t4, 4\n"
        "addi t5, t5, 4\n"

        "addi t3, t3, -1\n"
        "j 2b\n"

        "4:\n"
        "add %[dst_u], %[dst_u], %[dst_step_byte]\n"
        "add %[dst_v], %[dst_v], %[dst_step_byte]\n"

        "addi %[groups_now], %[groups_now], -1\n"
        "j 1b\n"

        "3:\n"

        : [groups_now] "+r"(groups_now),
          [dst_u] "+r"(dst_u),
          [dst_v] "+r"(dst_v)
        : [vl] "r"(vl),
          [tt] "r"(tt),
          [q] "r"(q),
          [q_meno1] "r"(q_meno1),
          [src_add] "r"(vrf_add),
          [src_sub] "r"(vrf_sub),
          [dst_step_byte] "r"(dst_step_byte)
        : "t0",
          "t1", "t2", "t3", "t4", "t5", "t6",
          "v0", "v1", "v2", "v3", "v4", "v5", "v6",
          "memory"
    );
    */
}


// LENTO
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

                        
CVE2_NOINLINE void cve2_kernel_end(int n_half, Modulus *restrict mod, uint32_t q, uint32_t q_meno1, const uint32_t *restrict ntt_root_gathered, uint32_t *restrict vec, uint32_t *restrict u_gathered, uint32_t *restrict v_gathered){
    // VERSIONE NUOVA: risultato della mul_mod viene salvato direttamente in VRF (con operaz scalari) ed è più veloce: 477586 cycles
    uint32_t *restrict vec_even_ptr = &vec[0];

    uint32_t *restrict u_ptr = &u_gathered[0];
    uint32_t *restrict v_ptr = &v_gathered[0];

    const uint32_t *restrict s_ptr = ntt_root_gathered;

    volatile uint32_t *restrict vrf_v3 = VRF_REG_ADDR(3);

    uint32_t stride_byte = 8;

    int done = 0;

    while (done < n_half) {

        int vl = n_half - done;
        if (vl > CVE2_VRF_VLMAX_WORDS) {
            vl = CVE2_VRF_VLMAX_WORDS;
        }

        //
         // Scrivo direttamente nel VRF fisico di v3:
         //
         // v3[k] = mul_mod(vec[2*(done+k)+1], root[done+k])
         //
        for (int k = 0; k < vl; k++) {
            vrf_v3[k] = mul_mod(vec[2 * (done + k) + 1],
                                s_ptr[done + k],
                                mod);
        }

        asm volatile(
            // SET VL = vl
            "vsetvli t0, %[vl], e32, m1\n"

            // LOAD STRIDED DI U DA vec: vec[0], vec[2], vec[4], ...
            "vlse32.v v1, 0(%[vec_even_ptr]), %[stride_byte]\n"

            /*
             * ATTENZIONE:
             * NON faccio più:
             *
             *   vle32.v v3, 0(%[v_ptr])
             *
             * perché v3 è già stato scritto direttamente nel VRF.
             */

            // ADD_MOD: u_gathered = U + V mod q
            "vadd.vv v4, v1, v3\n"

            "vmsgtu.vx v0, v4, %[q_meno1]\n"
            "vsub.vx v2, v0, x0\n"
            "vand.vx v2, v2, %[q]\n"
            "vsub.vv v4, v2, v4\n"

            // SUB_MOD: v_gathered = U - V mod q

            // NEG_MOD(V)
            "vmsgtu.vx v0, v3, x0\n"
            "vsub.vx v2, v0, x0\n"
            "vsub.vx v5, v3, %[q]\n"
            "vand.vv v2, v2, v5\n"

            // ADD_MOD(U, neg_mod(V))
            "vadd.vv v5, v1, v2\n"

            "vmsgtu.vx v0, v5, %[q_meno1]\n"
            "vsub.vx v6, v0, x0\n"
            "vand.vx v6, v6, %[q]\n"
            "vsub.vv v5, v6, v5\n"

            // STORE CONSECUTIVA DEI RISULTATI
            "vse32.v v4, 0(%[u_ptr])\n"
            "vse32.v v5, 0(%[v_ptr])\n"

            :
            : [vl] "r"(vl),
              [vec_even_ptr] "r"(vec_even_ptr),
              [u_ptr] "r"(u_ptr),
              [v_ptr] "r"(v_ptr),
              [q] "r"(q),
              [q_meno1] "r"(q_meno1),
              [stride_byte] "r"(stride_byte)
            : "t0",
              "v0", "v1", "v2", "v3", "v4", "v5", "v6",
              "memory"
        );

        done += vl;

        vec_even_ptr += 2 * vl;
        u_ptr += vl;
        v_ptr += vl;
    }

    return;


    /* VERSIONE ORIGINALE: risultato della mul_mod viene salvato in RAM (più lento: 478011 cycles)
    uint32_t *restrict vec_even_ptr = &vec[0];   // vec[0], vec[2], vec[4], ...
    uint32_t *restrict vec_odd_ptr  = &vec[1];   // vec[1], vec[3], vec[5], ...

    uint32_t *restrict u_ptr = &u_gathered[0];
    uint32_t *restrict v_ptr = &v_gathered[0];

    const uint32_t *restrict s_ptr = ntt_root_gathered;

    //
     // Ultimo round: tt = 1
     //
     // U = vec[2*k]
     // V = vec[2*k + 1]
     // s = ntt_roots[n/2 + k]
     //
     // mul_mod resta scalare.
     // Salvo il risultato della moltiplicazione in v_gathered[k],
     // così non modifico vec prima della scatter_store.
     //
    for (int k = 0; k < n_half; k++) {
        v_gathered[k] = mul_mod(vec[2*k + 1], s_ptr[k], mod);
    }

    int n_rimanenti = n_half;
    uint32_t stride_byte = 8;

    asm volatile(
        "1:\n"
        "blez %[n_rimanenti], 2f\n"

        // SET VL
        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        // LOAD STRIDED DI U DA vec
        "vlse32.v v1, 0(%[vec_even_ptr]), %[stride_byte]\n"

        // LOAD CONSECUTIVA DI V GIA' MOLTIPLICATO
        "vle32.v v3, 0(%[v_ptr])\n"

        // ADD_MOD: u_gathered[k] = add_mod(U, V, mod)
        "vadd.vv v4, v1, v3\n"

        "vmsgtu.vx v0, v4, %[q_meno1]\n"
        "vsub.vx v2, v0, x0\n"
        "vand.vx v2, v2, %[q]\n"
        "vsub.vv v4, v2, v4\n"

        // SUB_MOD: v_gathered[k] = sub_mod(U, V, mod)

        // NEG_MOD(V)
        "vmsgtu.vx v0, v3, x0\n"
        "vsub.vx v2, v0, x0\n"
        "vsub.vx v5, v3, %[q]\n"
        "vand.vv v2, v2, v5\n"

        // ADD_MOD(U, neg_mod(V))
        "vadd.vv v5, v1, v2\n"

        "vmsgtu.vx v0, v5, %[q_meno1]\n"
        "vsub.vx v6, v0, x0\n"
        "vand.vx v6, v6, %[q]\n"
        "vsub.vv v5, v6, v5\n"

        // STORE CONSECUTIVA IN u_gathered / v_gathered
        "vse32.v v4, 0(%[u_ptr])\n"
        "vse32.v v5, 0(%[v_ptr])\n"

        // UPDATE
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"

        // vec_even_ptr avanza di vl * 8 byte
        "mul t1, t0, %[stride_byte]\n"
        "add %[vec_even_ptr], %[vec_even_ptr], t1\n"

        // u_ptr e v_ptr avanzano di vl * 4 byte
        "slli t1, t0, 2\n"
        "add %[u_ptr], %[u_ptr], t1\n"
        "add %[v_ptr], %[v_ptr], t1\n"

        "j 1b\n"

        "2:\n"

        : [n_rimanenti] "+r"(n_rimanenti),
          [vec_even_ptr] "+r"(vec_even_ptr),
          [u_ptr] "+r"(u_ptr),
          [v_ptr] "+r"(v_ptr)
        : [q] "r"(q),
          [q_meno1] "r"(q_meno1),
          [stride_byte] "r"(stride_byte)
        : "t0", "t1",
          "v0", "v1", "v2", "v3", "v4", "v5", "v6",
          "memory"
    );

    return;
    */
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
        // FUNZIONA: più veloce e più pulito perchè uso una sola funzione (514087 cycles)
        if (i <= SOGLIA) {
            for (int j = 0, kstart = 0; j < h; j++, kstart += 2 * tt){
                uint32_t ntt_root = ntt_roots[h + j];
                cve2_kernel_start(mod, q, q_meno1, ntt_root, vec, tt, kstart);
            }
        }

        /* FUNZIONA: versione originale con 2 funzioni inutili (515095 cycles -> 480091 con soglia 7)
        // fondere caso i=0 e i=1,2,3 usando un'unica funzione
        if (i == 0){
            uint32_t ntt_root = ntt_roots[h];
            cve2_kernel_start(n, mod, q, q_meno1, ntt_root, vec);
        }
        else if (i > 0 && i <= 3){
            for (int j = 0, kstart = 0; j < h; j++, kstart += 2 * tt)  // groups
            {
                uint32_t ntt_root = ntt_roots[h+j];
                cve2_kernel_middle_1(mod, q, q_meno1, ntt_root, vec, tt, kstart);
            }
        }
        */

        else if (i > SOGLIA && i < logn-1){
            
            // FUNZIONA: più veloce (515095 cycles)
            // - FACCIO GATHER LOAD DA RAM vs VRF
            // - APPLICO kernel_middle_2 (già load in VRF, lavoro, store in VRF)
            // - FACCIO SCATTER STORE DA VRF vs RAM 
            int groups_per_vreg = 128 / tt;
            if (groups_per_vreg < 1) {
                groups_per_vreg = 1;
            }
            for (int j_start = 0; j_start < h; j_start += groups_per_vreg) {

                int vl = cve2_gather_load_vrf(vec, ntt_roots, j_start, tt, h, mod, 1, 3);
                cve2_kernel_middle_2_vrf(vl, q, q_meno1, vec, j_start, tt);
            }
            
                    

            /* FUNZIONA: versione originale (538431 cycles)
            // - FACCIO GATHER LOAD DA RAM vs RAM
            // - APPLICO kernel_middle_2 (load da RAM vs VRF, lavoro, store in VRF)
            // - FACCIO SCATTER STORE DA VRF vs RAM
            cve2_gather_load(vec, u_gathered, v_gathered, ntt_roots, ntt_roots_gathered, tt, h);
            cve2_kernel_middle_2(n_half, mod, q, q_meno1, ntt_roots_gathered, u_gathered, v_gathered);
            cve2_scatter_store(vec, u_gathered, v_gathered, h, tt);
            */
        }

        else{
            // FUNZIONA: più veloce 538431 cycles
            cve2_kernel_end(n_half, mod, q, q_meno1, &ntt_roots[n/2], vec, u_gathered, v_gathered);
            cve2_scatter_store(vec, u_gathered, v_gathered, h, tt);

            /* FUNZIONA: versione originale (542166 cycles)
            cve2_strided_load(vec, u_gathered, v_gathered, tt, n);
            // QUI POSSO PASSARE NTT_ROOTS PERCHE' SONO CONSECUTIVE
            //cve2_kernel_middle_2(parms, &ntt_roots[n/2], v, u_gathered, v_gathered);
            cve2_kernel_middle_2(n_half, mod, q, q_meno1, &ntt_roots[n/2], u_gathered, v_gathered);
            cve2_scatter_store(vec, u_gathered, v_gathered, h, tt);
            */

            /* FUNZIONA: versione alternativa
            cve2_gather_load(vec, u_gathered, v_gathered, ntt_roots, ntt_roots_gathered, n_groups, tt, h);
            cve2_kernel_middle_2(parms, ntt_roots_gathered, vec, v, u_gathered, v_gathered);
            cve2_scatter_store(vec, u_gathered, v_gathered, h, tt);
            */
        }
    }
}




////////////////////
//    FULL VRF    //
////////////////////
CVE2_NOINLINE void cve2_copy_vrf_to_ram(uint32_t *restrict dst_ram, const uint32_t *restrict src_vrf, int n) {
    int n_rimanenti = n;

    asm volatile(
        "1:\n"
        "blez %[n_rimanenti], 2f\n"

        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        "vle32.v v7, 0(%[src_vrf])\n"
        "vse32.v v7, 0(%[dst_ram])\n"

        "sub %[n_rimanenti], %[n_rimanenti], t0\n"

        "slli t1, t0, 2\n"
        "add %[src_vrf], %[src_vrf], t1\n"
        "add %[dst_ram], %[dst_ram], t1\n"

        "j 1b\n"
        "2:\n"

        : [n_rimanenti] "+r"(n_rimanenti),
          [src_vrf] "+r"(src_vrf),
          [dst_ram] "+r"(dst_ram)
        :
        : "t0", "t1", "v7", "memory"
    );
}

CVE2_NOINLINE void cve2_copy_ram_to_vrf(uint32_t *restrict dst_vrf, const uint32_t *restrict src_ram, int n) {
    int n_rimanenti = n;

    asm volatile(
        "1:\n"
        "blez %[n_rimanenti], 2f\n"

        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        "vle32.v v7, 0(%[src_ram])\n"
        "vse32.v v7, 0(%[dst_vrf])\n"

        "sub %[n_rimanenti], %[n_rimanenti], t0\n"

        "slli t1, t0, 2\n"
        "add %[src_ram], %[src_ram], t1\n"
        "add %[dst_vrf], %[dst_vrf], t1\n"

        "j 1b\n"
        "2:\n"

        : [n_rimanenti] "+r"(n_rimanenti),
          [src_ram] "+r"(src_ram),
          [dst_vrf] "+r"(dst_vrf)
        :
        : "t0", "t1", "v7", "memory"
    );
}

CVE2_NOINLINE void cve2_ntt_full_vrf_only(const Parms *parms, const uint32_t *restrict ntt_roots, uint32_t *restrict vec) {
    int n    = parms->coeff_count;
    int logn = parms->logn;

    Modulus *restrict mod = parms->curr_modulus;

    uint32_t q       = mod->value;
    uint32_t q_meno1 = q - 1;

    uint32_t *restrict vec_vrf =
        (uint32_t *)VRF_REG_ADDR(CVE2_VRF_BASE_REG);

    cve2_copy_ram_to_vrf(vec_vrf, vec, n);

    int h  = 1;
    int tt = n / 2;

    for (int i = 0; i < logn; i++, h *= 2, tt /= 2) {

        for (int j = 0, kstart = 0; j < h; j++, kstart += 2 * tt) {

            uint32_t ntt_root = ntt_roots[h + j];

            cve2_kernel_start(
                mod,
                q,
                q_meno1,
                ntt_root,
                vec_vrf,
                tt,
                kstart
            );
        }
    }
    cve2_copy_vrf_to_ram(vec, vec_vrf, n);
}

CVE2_NOINLINE int cve2_gather_load_vrf_from_vrf(uint32_t *restrict vec_vrf, const uint32_t *restrict ntt_roots, int j_start, int tt, int h, Modulus *restrict mod, int vreg_u, int vreg_v) {
    volatile uint32_t *restrict vrf_u = VRF_REG_ADDR(vreg_u);
    volatile uint32_t *restrict vrf_v = VRF_REG_ADDR(vreg_v);

    int groups_per_vreg = 128 / tt;
    if (groups_per_vreg < 1) {
        groups_per_vreg = 1;
    }

    int groups_left = h - j_start;

    int groups_now = groups_per_vreg;
    if (groups_now > groups_left) {
        groups_now = groups_left;
    }

    volatile uint32_t *restrict u_dst = vrf_u;
    volatile uint32_t *restrict v_dst = vrf_v;

    for (int g = 0; g < groups_now; g++) {

        int j = j_start + g;
        int kstart = j * 2 * tt;

        uint32_t root = ntt_roots[h + j];

        uint32_t *restrict u_src = &vec_vrf[kstart];
        uint32_t *restrict v_src = &vec_vrf[kstart + tt];

        for (int z = 0; z < tt; z++) {
            *u_dst++ = u_src[z];
            *v_dst++ = mul_mod(v_src[z], root, mod);
        }
    }

    asm volatile("" ::: "memory");

    return groups_now * tt;
}

CVE2_NOINLINE void cve2_kernel_middle_2_vrf_to_vrf(int vl,uint32_t q, uint32_t q_meno1,uint32_t *restrict vec_vrf, int j_start, int tt) {
    volatile uint32_t *restrict vrf_u = VRF_REG_ADDR(1);
    volatile uint32_t *restrict vrf_v = VRF_REG_ADDR(3);

    asm volatile(
        "vsetvli t0, %[vl], e32, m1\n"

        "vle32.v v1, 0(%[vrf_u])\n"
        "vle32.v v3, 0(%[vrf_v])\n"

        "vadd.vv v4, v1, v3\n"

        "vmsgtu.vx v0, v4, %[q_meno1]\n"
        "vsub.vx v2, v0, x0\n"
        "vand.vx v2, v2, %[q]\n"
        "vsub.vv v4, v2, v4\n"

        "vmsgtu.vx v0, v3, x0\n"
        "vsub.vx v2, v0, x0\n"
        "vsub.vx v5, v3, %[q]\n"
        "vand.vv v2, v2, v5\n"

        "vadd.vv v5, v1, v2\n"

        "vmsgtu.vx v0, v5, %[q_meno1]\n"
        "vsub.vx v6, v0, x0\n"
        "vand.vx v6, v6, %[q]\n"
        "vsub.vv v5, v6, v5\n"

        "vse32.v v4, 0(%[vrf_u])\n"
        "vse32.v v5, 0(%[vrf_v])\n"

        :
        : [vl] "r"(vl),
          [q] "r"(q),
          [q_meno1] "r"(q_meno1),
          [vrf_u] "r"(vrf_u),
          [vrf_v] "r"(vrf_v)
        : "t0",
          "v0", "v1", "v2", "v3", "v4", "v5", "v6",
          "memory"
    );

    int groups_now = vl / tt;

    volatile uint32_t *restrict src_u = vrf_u;
    volatile uint32_t *restrict src_v = vrf_v;

    uint32_t *restrict dst_u = &vec_vrf[j_start * 2 * tt];
    uint32_t *restrict dst_v = dst_u + tt;

    uint32_t src_step_byte = (uint32_t)(tt * 4);
    uint32_t dst_step_byte = (uint32_t)(2 * tt * 4);

    asm volatile(
        "vsetvli t0, %[tt], e32, m1\n"

        "1:\n"
        "blez %[groups_now], 2f\n"

        "vle32.v v4, 0(%[src_u])\n"
        "vle32.v v5, 0(%[src_v])\n"

        "vse32.v v4, 0(%[dst_u])\n"
        "vse32.v v5, 0(%[dst_v])\n"

        "add %[src_u], %[src_u], %[src_step_byte]\n"
        "add %[src_v], %[src_v], %[src_step_byte]\n"

        "add %[dst_u], %[dst_u], %[dst_step_byte]\n"
        "add %[dst_v], %[dst_v], %[dst_step_byte]\n"

        "addi %[groups_now], %[groups_now], -1\n"

        "j 1b\n"
        "2:\n"

        : [groups_now] "+r"(groups_now),
        [src_u] "+r"(src_u),
          [src_v] "+r"(src_v),
          [dst_u] "+r"(dst_u),
          [dst_v] "+r"(dst_v)
        : [tt] "r"(tt),
          [src_step_byte] "r"(src_step_byte),
          [dst_step_byte] "r"(dst_step_byte)
        : "t0", "v4", "v5", "memory"
    );
}
// LENTA:
CVE2_NOINLINE void cve2_ntt_full_vrf(const Parms *parms, const uint32_t *restrict ntt_roots, uint32_t *restrict vec) {
    int n    = parms->coeff_count;
    int logn = parms->logn;

    Modulus *restrict mod = parms->curr_modulus;

    uint32_t q       = mod->value;
    uint32_t q_meno1 = q - 1;

    uint32_t *restrict vec_vrf =
        (uint32_t *)VRF_REG_ADDR(CVE2_VRF_BASE_REG);

    cve2_copy_ram_to_vrf(vec_vrf, vec, n);

    int h  = 1;
    int tt = n / 2;

    for (int i = 0; i < logn; i++, h *= 2, tt /= 2) {

        if (i <= SOGLIA) {

            for (int j = 0, kstart = 0; j < h; j++, kstart += 2 * tt) {

                uint32_t ntt_root = ntt_roots[h + j];

                cve2_kernel_start(
                    mod,
                    q,
                    q_meno1,
                    ntt_root,
                    vec_vrf,
                    tt,
                    kstart
                );
            }

        } else {

            for (int j_start = 0; j_start < h; ) {

                int vl = cve2_gather_load_vrf_from_vrf(
                    vec_vrf,
                    ntt_roots,
                    j_start,
                    tt,
                    h,
                    mod,
                    1,
                    3
                );

                cve2_kernel_middle_2_vrf_to_vrf(
                    vl,
                    q,
                    q_meno1,
                    vec_vrf,
                    j_start,
                    tt
                );

                int groups_done = vl / tt;
                j_start += groups_done;
            }
        }
    }

    cve2_copy_vrf_to_ram(vec, vec_vrf, n);
}





////////////////////
//     VICUNA     //
////////////////////
void vicuna_ntt_ct(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec) {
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
                
                
                "li t5, 1\n"                                                
                "vadd.vx v5, v5, t5, v0.t\n"
                //"vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
                
                // 2.2) ROUND 2:
                "vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
                "vmulhu.vx v8, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
                "vadd.vv v9, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
                "vmsgtu.vv v0, v6, v9\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
                
                "vadd.vx v8, v8, t5, v0.t\n" 
                ////"vmv.v.v v10, v8\n"
                ////"li t5, 1\n"                                                
                ////"vadd.vx v10, v8, t5, v0.t\n" 
                //"vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
                
                "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
                "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
                
                "vadd.vv v11, v11, v8\n"
                ////"vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
                
                // 2.3) BARRETT SUBTRACTION:
                "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
                
                "vsub.vv v11, v1, v11\n"
                //"vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp
                
                // 2.4) SHIFT RESULT ( su tmp = v11 ):
                "vmsgtu.vx v0, v11, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                        // v0[i] = 0                             se v11[i] <= q-1   
                                                        
                
                ////"vmv.v.i v1, 0\n"
                ////"vmerge.vxm v1, v1, %[q], v0\n"//TRUCCO TOLGO VANDVX Q
                //"vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                //"vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                
                "vsub.vx v11, v11, %[q], v0.t\n" // TRUCCO MATTIA                                                                                
                ////"vsub.vv v3, v11, v1\n"
                //"vsub.vv v3, v2, v11\n"                 // v3[i] = v11 - v2  =  a[i]-q = a[i]-q
                                                        // v3[i] = v11 - v2  =  a[i]-0 = a[i]
                                                        // v3[i] = V = mul_mod(vec[k + tt], s, mod);

                // LOAD:
                "vle32.v v1, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]

                // A QUESTO PUNTO:
                // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U = vec[k]

                // ADD_MOD      vec[k] = add_mod(u, v, mod);       
                // 1) ADD_NOCARRY_UINT32:
                "vadd.vv v4, v1, v11\n"  
                ////"vadd.vv v4, v1, v3\n"                  // v4 = v1 + v3 = U + V*S mod Q
                
                // 2) SHIFT_RESULT:
                "vmsgtu.vx v0, v4, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                        // v0[i] = 0                             se v4[i] <= q-1                                      
                
                ////"vmv.v.i v2, 0\n"
                ////"vmerge.vxm v2, v2, %[q], v0\n" //TRUCCO TOLGO VANDVX Q
                //"vsub.vx v2, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                //"vand.vx v2, v2, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                
                "vsub.vx v4, v4, %[q], v0.t\n" // TRUCCO MATTIA                                                                                
                ////"vsub.vv v4, v4, v2\n"
                //"vsub.vv v4, v2, v4\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                        // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                
                // A QUESTO PUNTO:
                // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U = vec[k]
                // v4[i] = add_mod(u, v, mod);    



                // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
                // 1) NEG_MOD:
                "vmsgtu.vx v0, v11, x0\n"
                ////"vmsgtu.vx v0, v3, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                            // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
                
                "vmv.v.i v2, 0\n"
                ////"vmerge.vim v2, v2, -1, v0\n" 
                //"vsub.vx v2, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                            // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
                
                
                ////"vrsub.vx v5, v11, %[q]\n"
                ////"vrsub.vx v5, v3, %[q]\n"
                //"vsub.vx v5, v3, %[q]\n"    // v5[i] = q - v3

                "vrsub.vx v2, v11, %[q], v0.t\n" // TRUCCO MATTIA CON VRSUB                                                                                                            
                ////"vand.vv v2, v2, v5\n"      // se v2[i] = 0xFFFFFFFF -> v2[i] = q - v3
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
                
                ////"vmv.v.i v6, 0\n"
                ////"vmerge.vxm v6, v6, %[q], v0\n" // TRUCCO TOLGO VANDVX Q
                //"vsub.vx v6, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                //"vand.vx v6, v6, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v6[i] = q & v1 = q & 0x00000000 = 0                                  
                
                "vsub.vx v5, v5, %[q], v0.t\n" // TRUCCO MATTIA                                                                                                                                                     
                ////"vsub.vv v5, v5, v6\n"
                //"vsub.vv v5, v6, v5\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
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
                : "t0", "t1", "t5", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "memory"
            );

            /* VERSIONE VECCHIA SENZA TRUCCO MATTIA:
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
                
                
                "li t5, 1\n"                                                
                "vadd.vx v5, v5, t5, v0.t\n"
                //"vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
                
                // 2.2) ROUND 2:
                "vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
                "vmulhu.vx v8, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
                "vadd.vv v9, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
                "vmsgtu.vv v0, v6, v9\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
                
                "vmv.v.v v10, v8\n"
                "li t5, 1\n"                                                
                "vadd.vx v10, v8, t5, v0.t\n" 
                //"vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
                
                "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
                "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
                "vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
                // 2.3) BARRETT SUBTRACTION:
                "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
                
                "vsub.vv v11, v1, v11\n"
                //"vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp
                
                // 2.4) SHIFT RESULT ( su tmp = v11 ):
                "vmsgtu.vx v0, v11, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                        // v0[i] = 0                             se v11[i] <= q-1                                      
                "vmv.v.i v1, 0\n"
                "vmerge.vxm v1, v1, %[q], v0\n"//TRUCCO TOLGO VANDVX Q
                //"vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                //"vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                
                "vsub.vv v3, v11, v1\n"
                //"vsub.vv v3, v2, v11\n"                 // v3[i] = v11 - v2  =  a[i]-q = a[i]-q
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
                
                "vmv.v.i v2, 0\n"
                "vmerge.vxm v2, v2, %[q], v0\n" //TRUCCO TOLGO VANDVX Q
                //"vsub.vx v2, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                //"vand.vx v2, v2, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v2[i] = q & v1 = q & 0x00000000 = 0                                  
                
                "vsub.vv v4, v4, v2\n"
                //"vsub.vv v4, v2, v4\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                        // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
                
                // A QUESTO PUNTO:
                // v3[i] = V = mul_mod(vec[k + tt], s, mod);
                // v1[i] = U = vec[k]
                // v4[i] = add_mod(u, v, mod);    



                // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
                // 1) NEG_MOD:
                "vmsgtu.vx v0, v3, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                            // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
                
                "vmv.v.i v2, 0\n"
                "vmerge.vim v2, v2, -1, v0\n" 
                //"vsub.vx v2, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                            // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
                
                "vrsub.vx v5, v3, %[q]\n"
                //"vsub.vx v5, v3, %[q]\n"    // v5[i] = q - v3
                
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
                
                "vmv.v.i v6, 0\n"
                "vmerge.vxm v6, v6, %[q], v0\n" // TRUCCO TOLGO VANDVX Q
                //"vsub.vx v6, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                        // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
                //"vand.vx v6, v6, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                        // v6[i] = q & v1 = q & 0x00000000 = 0                                  
                
                "vsub.vv v5, v5, v6\n"
                //"vsub.vv v5, v6, v5\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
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
                : "t0", "t1", "t5", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "memory"
            );
            */
        }
    }
    return;    
}





CVE2_NOINLINE void vicuna_kernel_start(Modulus *restrict mod, uint32_t q, uint32_t q_meno1, const uint32_t ntt_root, uint32_t *restrict vec, int tt, int kstart){
    int n_rimanenti = tt;
    uint32_t *restrict vec_low_ptr  = &vec[kstart];
    uint32_t *restrict vec_high_ptr = &vec[kstart + tt];
    uint32_t const_ratio_0 = mod->const_ratio[0];
    uint32_t const_ratio_1 = mod->const_ratio[1];

    asm volatile(
        "1:\n"
        "blez %[n_rimanenti], 2f\n"

        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        // LOAD:
        "vle32.v v2, 0(%[vec_high_ptr])\n"          // v2 = V = vec[k + tt]
        
        // MUL MOD:     V = mul_mod(vec[k + tt], s, mod);
        // 1) MUL WIDE:
        "vmul.vx v1, v2, %[ntt_root]\n"                  // v1 = 32LSB( V*S )   diventa input_0 nella barett
        "vmulhu.vx v2, v2, %[ntt_root]\n"                // v2 = 32MSB( V*S )   diventa input_1 nella barrett
        // 2) BARRETT:
        // 2.1) ROUND 1:
        "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        
        
        "li t5, 1\n"                                                
        "vadd.vx v5, v5, t5, v0.t\n"
        //"vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
        
        // 2.2) ROUND 2:
        "vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v8, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v9, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v9\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        
        "vadd.vx v8, v8, t5, v0.t\n" 
        ////"vmv.v.v v10, v8\n"
        ////"li t5, 1\n"                                                
        ////"vadd.vx v10, v8, t5, v0.t\n" 
        //"vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        
        "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        
        "vadd.vv v11, v11, v8\n"
        ////"vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
        
        // 2.3) BARRETT SUBTRACTION:
        "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        
        "vsub.vv v11, v1, v11\n"
        //"vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp
        
        // 2.4) SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v11, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1   
                                                
        
        ////"vmv.v.i v1, 0\n"
        ////"vmerge.vxm v1, v1, %[q], v0\n"//TRUCCO TOLGO VANDVX Q
        //"vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        //"vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v11, v11, %[q], v0.t\n" // TRUCCO MATTIA                                                                                
        ////"vsub.vv v3, v11, v1\n"
        //"vsub.vv v3, v2, v11\n"                 // v3[i] = v11 - v2  =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2  =  a[i]-0 = a[i]
                                                // v3[i] = V = mul_mod(vec[k + tt], s, mod);

        // LOAD:
        "vle32.v v1, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]

        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]

        // ADD_MOD      vec[k] = add_mod(u, v, mod);       
        // 1) ADD_NOCARRY_UINT32:
        "vadd.vv v4, v1, v11\n"  
        ////"vadd.vv v4, v1, v3\n"                  // v4 = v1 + v3 = U + V*S mod Q
        
        // 2) SHIFT_RESULT:
        "vmsgtu.vx v0, v4, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                // v0[i] = 0                             se v4[i] <= q-1                                      
        
        ////"vmv.v.i v2, 0\n"
        ////"vmerge.vxm v2, v2, %[q], v0\n" //TRUCCO TOLGO VANDVX Q
        //"vsub.vx v2, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        //"vand.vx v2, v2, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v4, v4, %[q], v0.t\n" // TRUCCO MATTIA                                                                                
        ////"vsub.vv v4, v4, v2\n"
        //"vsub.vv v4, v2, v4\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        
        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]
        // v4[i] = add_mod(u, v, mod);    



        // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
        // 1) NEG_MOD:
        "vmsgtu.vx v0, v11, x0\n"
        ////"vmsgtu.vx v0, v3, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                    // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
        
        "vmv.v.i v2, 0\n"
        ////"vmerge.vim v2, v2, -1, v0\n" 
        //"vsub.vx v2, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                    // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
        
        
        ////"vrsub.vx v5, v11, %[q]\n"
        ////"vrsub.vx v5, v3, %[q]\n"
        //"vsub.vx v5, v3, %[q]\n"    // v5[i] = q - v3

        "vrsub.vx v2, v11, %[q], v0.t\n" // TRUCCO MATTIA CON VRSUB                                                                                                            
        ////"vand.vv v2, v2, v5\n"      // se v2[i] = 0xFFFFFFFF -> v2[i] = q - v3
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
        
        ////"vmv.v.i v6, 0\n"
        ////"vmerge.vxm v6, v6, %[q], v0\n" // TRUCCO TOLGO VANDVX Q
        //"vsub.vx v6, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        //"vand.vx v6, v6, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v6[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v5, v5, %[q], v0.t\n" // TRUCCO MATTIA                                                                                                                                                     
        ////"vsub.vv v5, v5, v6\n"
        //"vsub.vv v5, v6, v5\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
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
        : [ntt_root] "r" (ntt_root), [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1)
        : "t0", "t1", "t5", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "memory"
    );
}

CVE2_NOINLINE void vicuna_kernel_middle_2_vrf(Modulus *restrict mod, uint32_t q, uint32_t q_meno1, const uint32_t *restrict ntt_roots, uint32_t *restrict vec, int j_start, int tt, int h, int groups_now, size_t vector_length){
    uint32_t const_ratio_0 = mod->const_ratio[0];
    uint32_t const_ratio_1 = mod->const_ratio[1];

    size_t vl = groups_now * tt;

    uint32_t idx_u[vl];
    uint32_t idx_v[vl];
    uint32_t roots_vec[vl];

    for (size_t l = 0; l < vl; l++) {
        int group  = l / tt;
        int offset = l % tt;

        int j = j_start + group;

        uint32_t base = j * 2 * tt;

        idx_u[l] = 4 * (base + offset);
        idx_v[l] = 4 * (base + tt + offset);

        roots_vec[l] = ntt_roots[h + j];
    }

    asm volatile(
        "vsetvli t0, %[vl], e32, m1\n"

        // ROOT: 
        "vle32.v v15, (%[roots_vec])\n"

        // LOAD DEGLI INDICI PER GATHER LOAD:
        "vle32.v v9,  (%[idx_v])\n"
        // LOAD V
        "vluxei32.v v2, (%[vec]), v9\n"

        // ALGORITHM:
        // MUL MOD:     V = mul_mod(vec[k + tt], s, mod);
        // 1) MUL WIDE:
        "vmul.vv v1, v2, v15\n"                  // v1 = 32LSB( V*S )   diventa input_0 nella barett
        "vmulhu.vv v2, v2, v15\n"                // v2 = 32MSB( V*S )   diventa input_1 nella barrett
        // 2) BARRETT:
        // 2.1) ROUND 1:
        "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        
        
        "li t5, 1\n"                                                
        "vadd.vx v5, v5, t5, v0.t\n"
        //"vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
        
        // 2.2) ROUND 2:
        "vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v8, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v10, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v10\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        
        "vadd.vx v8, v8, t5, v0.t\n" 
        ////"vmv.v.v v10, v8\n"
        ////"li t5, 1\n"                                                
        ////"vadd.vx v10, v8, t5, v0.t\n" 
        //"vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        
        "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        
        "vadd.vv v11, v11, v8\n"
        ////"vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
        
        // 2.3) BARRETT SUBTRACTION:
        "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        
        "vsub.vv v11, v1, v11\n"
        //"vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp
        
        // 2.4) SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v11, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1   
                                                
        
        ////"vmv.v.i v1, 0\n"
        ////"vmerge.vxm v1, v1, %[q], v0\n"//TRUCCO TOLGO VANDVX Q
        //"vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        //"vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v11, v11, %[q], v0.t\n" // TRUCCO MATTIA                                                                                
        ////"vsub.vv v3, v11, v1\n"
        //"vsub.vv v3, v2, v11\n"                 // v3[i] = v11 - v2  =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2  =  a[i]-0 = a[i]
                                                // v3[i] = V = mul_mod(vec[k + tt], s, mod);

        // LOAD DEGLI INDICI PER GATHER LOAD:
        "vle32.v v8,  (%[idx_u])\n"
        // LOAD:
        "vluxei32.v v1, (%[vec]), v8\n"
        //"vle32.v v1, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]

        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]

        // ADD_MOD      vec[k] = add_mod(u, v, mod);       
        // 1) ADD_NOCARRY_UINT32:
        "vadd.vv v4, v1, v11\n"  
        ////"vadd.vv v4, v1, v3\n"                  // v4 = v1 + v3 = U + V*S mod Q
        
        // 2) SHIFT_RESULT:
        "vmsgtu.vx v0, v4, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                // v0[i] = 0                             se v4[i] <= q-1                                      
        
        ////"vmv.v.i v2, 0\n"
        ////"vmerge.vxm v2, v2, %[q], v0\n" //TRUCCO TOLGO VANDVX Q
        //"vsub.vx v2, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        //"vand.vx v2, v2, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v4, v4, %[q], v0.t\n" // TRUCCO MATTIA                                                                                
        ////"vsub.vv v4, v4, v2\n"
        //"vsub.vv v4, v2, v4\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        
        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]
        // v4[i] = add_mod(u, v, mod);    



        // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
        // 1) NEG_MOD:
        "vmsgtu.vx v0, v11, x0\n"
        ////"vmsgtu.vx v0, v3, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                    // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
        
        "vmv.v.i v2, 0\n"
        ////"vmerge.vim v2, v2, -1, v0\n" 
        //"vsub.vx v2, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                    // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
        
        
        ////"vrsub.vx v5, v11, %[q]\n"
        ////"vrsub.vx v5, v3, %[q]\n"
        //"vsub.vx v5, v3, %[q]\n"    // v5[i] = q - v3

        "vrsub.vx v2, v11, %[q], v0.t\n" // TRUCCO MATTIA CON VRSUB                                                                                                            
        ////"vand.vv v2, v2, v5\n"      // se v2[i] = 0xFFFFFFFF -> v2[i] = q - v3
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
        
        ////"vmv.v.i v6, 0\n"
        ////"vmerge.vxm v6, v6, %[q], v0\n" // TRUCCO TOLGO VANDVX Q
        //"vsub.vx v6, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        //"vand.vx v6, v6, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v6[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v5, v5, %[q], v0.t\n" // TRUCCO MATTIA                                                                                                                                                     
        ////"vsub.vv v5, v5, v6\n"
        //"vsub.vv v5, v6, v5\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v5[i] = v5 - v6 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        // A QUESTO PUNTO:
        // v3[i] = V               = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U               = vec[k]
        // v4[i] = vec[k]          = add_mod(u, v, mod); 
        // v2[i] = neg_mod(v, mod)
        // v5[i] = vec[k + tt]     = sub_mod(u, v, mod);

        // GATHER STORE:
        "vsuxei32.v v4, (%[vec]), v8\n"
        "vsuxei32.v v5, (%[vec]), v9\n"

        :
        : [vl] "r"(vl), [vec] "r"(vec), [idx_u] "r"(idx_u), [idx_v] "r"(idx_v), [roots_vec] "r"(roots_vec), [q] "r"(q),
          [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
        : "t0", "t5", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v14", "v15", "memory"
    );
}

CVE2_NOINLINE void vicuna_kernel_end(Modulus *restrict mod, uint32_t q, uint32_t q_meno1, const uint32_t *restrict ntt_roots_end, uint32_t *restrict vec, int n_half){
    uint32_t const_ratio_0 = mod->const_ratio[0];
    uint32_t const_ratio_1 = mod->const_ratio[1];
    
    uintptr_t stride_byte = 2 * sizeof(uint32_t);

    int n_rimanenti = n_half;

    uint32_t *vec_even_ptr = vec;
    uint32_t *vec_odd_ptr  = vec + 1;

    const uint32_t *root_ptr = ntt_roots_end;

    asm volatile(
        "1:\n"
        "blez %[n_rimanenti], 2f\n"

        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        // LOAD ROOTS
        "vle32.v v15, (%[root_ptr])\n"

        // LOAD U e V
        "vlse32.v v2, (%[vec_odd_ptr]),  %[stride_byte]\n"

        // ALGORITHM:
        // MUL MOD:     V = mul_mod(vec[k + tt], s, mod);
        // 1) MUL WIDE:
        "vmul.vv v1, v2, v15\n"                  // v1 = 32LSB( V*S )   diventa input_0 nella barett
        "vmulhu.vv v2, v2, v15\n"                // v2 = 32MSB( V*S )   diventa input_1 nella barrett
        // 2) BARRETT:
        // 2.1) ROUND 1:
        "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        
        
        "li t5, 1\n"                                                
        "vadd.vx v5, v5, t5, v0.t\n"
        //"vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
        
        // 2.2) ROUND 2:
        "vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v8, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v10, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v10\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        
        "vadd.vx v8, v8, t5, v0.t\n" 
        ////"vmv.v.v v10, v8\n"
        ////"li t5, 1\n"                                                
        ////"vadd.vx v10, v8, t5, v0.t\n" 
        //"vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        
        "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        
        "vadd.vv v11, v11, v8\n"
        ////"vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
        
        // 2.3) BARRETT SUBTRACTION:
        "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        
        "vsub.vv v11, v1, v11\n"
        //"vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp
        
        // 2.4) SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v11, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1   
                                                
        
        ////"vmv.v.i v1, 0\n"
        ////"vmerge.vxm v1, v1, %[q], v0\n"//TRUCCO TOLGO VANDVX Q
        //"vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        //"vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v11, v11, %[q], v0.t\n" // TRUCCO MATTIA                                                                                
        ////"vsub.vv v3, v11, v1\n"
        //"vsub.vv v3, v2, v11\n"                 // v3[i] = v11 - v2  =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2  =  a[i]-0 = a[i]
                                                // v3[i] = V = mul_mod(vec[k + tt], s, mod);

        
        // LOAD:
        "vlse32.v v1, (%[vec_even_ptr]), %[stride_byte]\n"
        //"vle32.v v1, 0(%[vec_low_ptr])\n"       // v1[i] = U = vec[k]

        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]

        // ADD_MOD      vec[k] = add_mod(u, v, mod);       
        // 1) ADD_NOCARRY_UINT32:
        "vadd.vv v4, v1, v11\n"  
        ////"vadd.vv v4, v1, v3\n"                  // v4 = v1 + v3 = U + V*S mod Q
        
        // 2) SHIFT_RESULT:
        "vmsgtu.vx v0, v4, %[q_meno1]\n"        // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v4[i] >  q-1 
                                                // v0[i] = 0                             se v4[i] <= q-1                                      
        
        ////"vmv.v.i v2, 0\n"
        ////"vmerge.vxm v2, v2, %[q], v0\n" //TRUCCO TOLGO VANDVX Q
        //"vsub.vx v2, v0, x0\n"                  // v2[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v2[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        //"vand.vx v2, v2, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v4, v4, %[q], v0.t\n" // TRUCCO MATTIA                                                                                
        ////"vsub.vv v4, v4, v2\n"
        //"vsub.vv v4, v2, v4\n"                  // v4[i] = v4 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v4[i] = v4 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        
        // A QUESTO PUNTO:
        // v3[i] = V = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U = vec[k]
        // v4[i] = add_mod(u, v, mod);    



        // SUB_MOD      vec[k+tt] = sub_mod(u, v, mod);
        // 1) NEG_MOD:
        "vmsgtu.vx v0, v11, x0\n"
        ////"vmsgtu.vx v0, v3, x0\n"    // se v3[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                    // se v3[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
        
        "vmv.v.i v2, 0\n"
        ////"vmerge.vim v2, v2, -1, v0\n" 
        //"vsub.vx v2, v0, x0\n"      // se v0[i] =  1 -> v2[i]= 0 - v0 = 0 - 1 = 0xFFFFFFFF
                                    // se v0[i] =  0 -> v2[i]= 0 - v0 = 0 - 0 = 0x00000000
        
        
        ////"vrsub.vx v5, v11, %[q]\n"
        ////"vrsub.vx v5, v3, %[q]\n"
        //"vsub.vx v5, v3, %[q]\n"    // v5[i] = q - v3

        "vrsub.vx v2, v11, %[q], v0.t\n" // TRUCCO MATTIA CON VRSUB                                                                                                            
        ////"vand.vv v2, v2, v5\n"      // se v2[i] = 0xFFFFFFFF -> v2[i] = q - v3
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
        
        ////"vmv.v.i v6, 0\n"
        ////"vmerge.vxm v6, v6, %[q], v0\n" // TRUCCO TOLGO VANDVX Q
        //"vsub.vx v6, v0, x0\n"                  // v6[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v6[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        //"vand.vx v6, v6, %[q]\n"                // v6[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v6[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v5, v5, %[q], v0.t\n" // TRUCCO MATTIA                                                                                                                                                     
        ////"vsub.vv v5, v5, v6\n"
        //"vsub.vv v5, v6, v5\n"                  // v5[i] = v5 - v6 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v5[i] = v5 - v6 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        // A QUESTO PUNTO:
        // v3[i] = V               = mul_mod(vec[k + tt], s, mod);
        // v1[i] = U               = vec[k]
        // v4[i] = vec[k]          = add_mod(u, v, mod); 
        // v2[i] = neg_mod(v, mod)
        // v5[i] = vec[k + tt]     = sub_mod(u, v, mod);


        // Store strided
        "vsse32.v v4, (%[vec_even_ptr]), %[stride_byte]\n"
        "vsse32.v v5, (%[vec_odd_ptr]),  %[stride_byte]\n"

        // Avanzamento puntatori
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"

        "slli t1, t0, 3\n"
        "add %[vec_even_ptr], %[vec_even_ptr], t1\n"
        "add %[vec_odd_ptr],  %[vec_odd_ptr],  t1\n"

        "slli t2, t0, 2\n"
        "add %[root_ptr], %[root_ptr], t2\n"

        "j 1b\n"
        "2:\n"

        : [n_rimanenti] "+r"(n_rimanenti), [vec_even_ptr] "+r"(vec_even_ptr), [vec_odd_ptr] "+r"(vec_odd_ptr), [root_ptr] "+r"(root_ptr)
        : [stride_byte] "r"(stride_byte), [q] "r"(q), [q_meno1] "r"(q_meno1), [const_ratio_0] "r"(const_ratio_0), [const_ratio_1] "r"(const_ratio_1)
        : "t0", "t1", "t2", "t5", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v10", "v11", "v12", "v14", "v15", "memory"
    );
}


void vicuna_ntt_ct_gather(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec, uint32_t *v, size_t vector_length){
    int n    = parms->coeff_count;
    int logn = parms->logn;
    int h  = 1;
    int tt = n / 2;
    Modulus *mod = parms->curr_modulus;
    uint32_t q = mod->value;
    uint32_t q_meno1 = q - 1;

    for (int i = 0; i < logn; i++, h *= 2, tt /= 2) {

        if (i <= SOGLIA) {
            for (int j = 0, kstart = 0; j < h; j++, kstart += 2 * tt) {
                uint32_t ntt_root = ntt_roots[h + j];
                vicuna_kernel_start(mod, q, q_meno1, ntt_root, vec, tt, kstart);
            }

        } else if (i < logn - 1) {
            int groups_per_vreg = vector_length / tt;
            if (groups_per_vreg < 1) {
                groups_per_vreg = 1;
            }
            for (int j_start = 0; j_start < h; j_start += groups_per_vreg) {
                int groups_now = h - j_start;
                if (groups_now > groups_per_vreg) {
                    groups_now = groups_per_vreg;
                }
                vicuna_kernel_middle_2_vrf(mod, q, q_meno1, ntt_roots, vec, j_start, tt, h, groups_now, vector_length);
            }

        } else {
            vicuna_kernel_end(mod, q, q_meno1, &ntt_roots[n / 2], vec, n / 2);
        }
    }
}