#include "kernels.h"
#include "../../SEAL_embedded/lib/modulo.h"         // per barrett_reduce_64input_32modulus()
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus
#include "../../SEAL_embedded/lib/defines.h"        // per versione che profila 3 round
#include "../../SEAL_embedded/lib/uintops.h"        // per versione che profila 3 round
#include "csr.h"                                    // per versione che profila 3 round


__attribute__((noinline)) void profile_SEAL_barrett_reduce_64input(const uint32_t *input_0, const uint32_t *input_1, uint32_t *bar_res_seal, const Modulus *modulus, int n) {
    uint32_t input[2];
    for(int i = 0; i < n; i++) {
            input[0] = input_0[i];
            input[1] = input_1[i];
            bar_res_seal[i] = barrett_reduce_64input_32modulus(input, modulus);
    }
    return;
}



// VERSION TO PROFILE EACH SINGLE ROUND
__attribute__((noinline)) void profile_SEAL_barrett_reduce_64input_3round(const uint32_t *input_0, const uint32_t *input_1, uint32_t *bar_res_seal, const Modulus *modulus, int n){
    uint32_t input[2];
    uint32_t cycles_round1_before, cycles_round1_after;
    uint32_t cycles_round2_before, cycles_round2_after;
    uint32_t cycles_round3_before, cycles_round3_after;
    uint32_t cycles_round1_N = 0;
    uint32_t cycles_round2_N = 0;
    uint32_t cycles_round3_N = 0;

    for(int i = 0; i < n; i++) {
            input[0] = input_0[i];
            input[1] = input_1[i];
            
            const uint32_t *const_ratio = modulus->const_ratio;

            CSR_READ(CSR_REG_MCYCLE, &cycles_round1_before);          // LETTURA CSR
            // -- Round 1
            uint32_t right_hw = mul_uint32_high(input[0], const_ratio[0]);
            uint32_t middle_temp[2];
            mul_uint32_wide(input[0], const_ratio[1], middle_temp);
            uint32_t middle_lw;
            uint32_t middle_lw_carry = add_uint32(right_hw, middle_temp[0], &middle_lw);
            uint32_t middle_hw       = middle_temp[1] + middle_lw_carry;
            CSR_READ(CSR_REG_MCYCLE, &cycles_round1_after);          // LETTURA CSR

            CSR_READ(CSR_REG_MCYCLE, &cycles_round2_before);          // LETTURA CSR
            // -- Round 2
            uint32_t middle2_temp[2];
            mul_uint32_wide(input[1], const_ratio[0], middle2_temp);
            uint32_t middle2_lw;
            uint32_t middle2_lw_carry = add_uint32(middle_lw, middle2_temp[0], &middle2_lw);
            uint32_t middle2_hw       = middle2_temp[1] + middle2_lw_carry;  // We don't need the carry
            uint32_t tmp = input[1] * const_ratio[1] + middle_hw + middle2_hw;
            CSR_READ(CSR_REG_MCYCLE, &cycles_round2_after);          // LETTURA CSR

            CSR_READ(CSR_REG_MCYCLE, &cycles_round3_before);          // LETTURA CSR
            // -- Barrett subtraction
            tmp = input[0] - tmp * modulus->value;
            bar_res_seal[i] = shift_result(tmp, modulus->value);
            CSR_READ(CSR_REG_MCYCLE, &cycles_round3_after);          // LETTURA CSR

            cycles_round1_N = cycles_round1_N + (cycles_round1_after - cycles_round1_before);
            cycles_round2_N = cycles_round2_N + (cycles_round2_after - cycles_round2_before);
            cycles_round3_N = cycles_round3_N + (cycles_round3_after - cycles_round3_before);
    }
    //printf("SEAL - ROUND 1 CYCLES:%d\n", cycles_round1_N);
    //printf("SEAL - ROUND 2 CYCLES:%d\n", cycles_round2_N);
    //printf("SEAL - ROUND 3 CYCLES:%d\n", cycles_round3_N);
    return;
}




// DOMANDA:
// 1) INPUT LO USO COME VETTORE 1 x 2xn: 32msb(i=0), 32lsb(i=0), 32msb(i=1), 32lsb(i=1), ...

//        O LO USO COME MATRICE n x 2  : 32msb(i=0), 32lsb(i=0)
//                                       32msb(i=1), 32lsb(i=1) 
//                                       ...       , ...

//        O LO USO COME MATRICE 2 x n  : 32msb(i=0), 32msb(i=1), 32msb(i=2), ...
//                                       32lsb(i=0), 32lsb(i=1), 32lsb(i=2), ...

//        o RICEVO 2 VETTORI CIASCUNO DA n: input0[i]= 32lsb    input1[i]=3
void cve2_barrett_reduce_64input_32modulus(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n)
{  
    int      n_rimanenti   = n;  
    uint32_t q             = modulus.value;
    uint32_t q_meno1       = q-1;
    uint32_t const_ratio_0 = modulus.const_ratio[0];
    uint32_t const_ratio_1 = modulus.const_ratio[1];
    
                          
    const uint32_t *input_0_ptr = input_0;      // puntatore alla RAM del vettore input   
    const uint32_t *input_1_ptr = input_1;      // puntatore alla RAM del vettore input   
    uint32_t       *bar_res_ptr = bar_res;      // puntatore alla RAM del vettore bar_res (risultato)
   
    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        // LOAD:
        "vle32.v v1, 0(%[input_0_ptr])\n"           // v1 = input_0                        
        "vle32.v v2, 0(%[input_1_ptr])\n"           // v2 = input_1

        // ALGORITHM:
        // ROUND 1:
        "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        "vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v8, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v9, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v9\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        "vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        "vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        "vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp

        // SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v11, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1                                      
        "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v3, v2, v11\n"                 // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2 =  a[i]-0 = a[i]

        // STORE:
        "vse32.v v3, 0(%[bar_res_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n" // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                         // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[input_0_ptr], %[input_0_ptr], t1\n"         // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[input_1_ptr], %[input_1_ptr], t1\n"         // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[bar_res_ptr], %[bar_res_ptr], t1\n"         // bar_res = bar_res + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [input_0_ptr] "+r"(input_0_ptr), [input_1_ptr] "+r"(input_1_ptr), [bar_res_ptr] "+r"(bar_res_ptr)                                                     // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1)
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "memory"
    );
    return;
}




void cve2_barrett_reduce_64input_32modulus_3round(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n)
{  
    int      n_rimanenti   = n;  
    uint32_t q             = modulus.value;
    uint32_t q_meno1       = q-1;
    uint32_t const_ratio_0 = modulus.const_ratio[0];
    uint32_t const_ratio_1 = modulus.const_ratio[1];
    
                          
    const uint32_t *input_0_ptr = input_0;      // puntatore alla RAM del vettore input   
    const uint32_t *input_1_ptr = input_1;      // puntatore alla RAM del vettore input   
    uint32_t       *bar_res_ptr = bar_res;      // puntatore alla RAM del vettore bar_res (risultato)
   
    uint32_t cycles_round1_before, cycles_round1_after;
    uint32_t cycles_round2_before, cycles_round2_after;
    uint32_t cycles_round3_before, cycles_round3_after;
    uint32_t cycles_round1_N = 0;
    uint32_t cycles_round2_N = 0;
    uint32_t cycles_round3_N = 0;

    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        // LOAD:
        "vle32.v v1, 0(%[input_0_ptr])\n"           // v1 = input_0                        
        "vle32.v v2, 0(%[input_1_ptr])\n"           // v2 = input_1

        // ALGORITHM:
        "csrr %[cycles_round1_before], mcycle\n"
        // ROUND 1:
        "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry
        "csrr %[cycles_round1_after], mcycle\n"

        "csrr %[cycles_round2_before], mcycle\n"
        // ROUND 2:
        "vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v8, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v9, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v9\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        "vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        "vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw
        "csrr %[cycles_round2_after], mcycle\n"

        "csrr %[cycles_round3_before], mcycle\n"
        // BARRETT SUBTRACTION:
        "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        "vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp
        
        // SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v11, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1                                      
        "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v3, v2, v11\n"                 // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2 =  a[i]-0 = a[i]
        "csrr %[cycles_round3_after], mcycle\n"

        // STORE:
        "vse32.v v3, 0(%[bar_res_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n" // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                         // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[input_0_ptr], %[input_0_ptr], t1\n"         // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[input_1_ptr], %[input_1_ptr], t1\n"         // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[bar_res_ptr], %[bar_res_ptr], t1\n"         // bar_res = bar_res + vl

        // DOVREI ACUCMULARE I CYCLES MA NON POSSO PERCH' ASM ACCETTA MAX 30 ARGOMENTI

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [input_0_ptr] "+r"(input_0_ptr), [input_1_ptr] "+r"(input_1_ptr), [bar_res_ptr] "+r"(bar_res_ptr),
          [cycles_round1_after] "+r"(cycles_round1_after), [cycles_round1_before] "+r"(cycles_round1_before),
          [cycles_round2_after] "+r"(cycles_round2_after), [cycles_round2_before] "+r"(cycles_round2_before),
          [cycles_round3_after] "+r"(cycles_round3_after), [cycles_round3_before] "+r"(cycles_round3_before)
        : [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1),
          [mcycle] "i" (CSR_REG_MCYCLE)
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "memory"
    );
    //printf("CVE2 - ROUND 1 CYCLES:%d\n", cycles_round1_after - cycles_round1_before);
    //printf("CVE2 - ROUND 2 CYCLES:%d\n", cycles_round2_after - cycles_round2_before);
    //printf("CVE2 - ROUND 3 CYCLES:%d\n", cycles_round3_after - cycles_round3_before);
    return;
}


//  SCRITTO OTTIMIZZANDO TEMPO DI VITA PER m4 (la numerazione non è la stessa del codice di m1, quello non ha tempo di vita ottimizzato)
void cve2_barrett_reduce_64input_32modulus_4mul(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n)
{  
    int      n_rimanenti   = n;  
    uint32_t q             = modulus.value;
    uint32_t q_meno1       = q-1;
    uint32_t const_ratio_0 = modulus.const_ratio[0];
    uint32_t const_ratio_1 = modulus.const_ratio[1];
    
                          
    const uint32_t *input_0_ptr = input_0;      // puntatore alla RAM del vettore input   
    const uint32_t *input_1_ptr = input_1;      // puntatore alla RAM del vettore input   
    uint32_t       *bar_res_ptr = bar_res;      // puntatore alla RAM del vettore bar_res (risultato)
   
    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m4\n"

        // LOAD:
        "vle32.v v4, 0(%[input_0_ptr])\n"           // v4 = input_0                        
        "vle32.v v8, 0(%[input_1_ptr])\n"           // v8 = input_1

        // ALGORITHM:
        // ROUND 1:
        "vmulhu.vx v12, v4, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v16, v4, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v20, v4, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v24, v12, v16\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v12, v24\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        "vadd.vv v20, v20, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        "vmul.vx v16, v8, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v12, v8, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v28, v24, v16\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v24, v28\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        "vadd.vv v24, v12, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        "vmul.vx v28, v8, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v28, v28, v20\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        "vadd.vv v28, v28, v24\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v28, v28, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        "vsub.vv v28, v28, v4\n"                // v11 = tmp = input_0 - tmp

        // SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v28, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1                                      
        "vsub.vx v4, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v8, v4, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v12, v8, v28\n"                 // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2 =  a[i]-0 = a[i]

        // STORE:
        "vse32.v v12, 0(%[bar_res_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n" // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                         // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[input_0_ptr], %[input_0_ptr], t1\n"         // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[input_1_ptr], %[input_1_ptr], t1\n"         // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[bar_res_ptr], %[bar_res_ptr], t1\n"         // bar_res = bar_res + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [input_0_ptr] "+r"(input_0_ptr), [input_1_ptr] "+r"(input_1_ptr), [bar_res_ptr] "+r"(bar_res_ptr)                                                     // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1)
        : "t0", "t1", "v0", "v4", "v8", "v12", "v16", "v20", "v24", "v28", "memory"
    );
    

    return;
}






void vicuna_barrett_reduce_64input_32modulus(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n)
{  
    int      n_rimanenti   = n;  
    uint32_t q             = modulus.value;
    uint32_t q_meno1       = q-1;
    uint32_t const_ratio_0 = modulus.const_ratio[0];
    uint32_t const_ratio_1 = modulus.const_ratio[1];
    
                          
    const uint32_t *input_0_ptr = input_0;      // puntatore alla RAM del vettore input   
    const uint32_t *input_1_ptr = input_1;      // puntatore alla RAM del vettore input   
    uint32_t       *bar_res_ptr = bar_res;      // puntatore alla RAM del vettore bar_res (risultato)
    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        // LOAD:
        "vle32.v v1, 0(%[input_0_ptr])\n"           // v1 = input_0                        
        "vle32.v v2, 0(%[input_1_ptr])\n"           // v2 = input_1

        // ALGORITHM:
        // ROUND 1:
        "vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        
        
        "li t5, 1\n"                                                
        "vadd.vx v5, v5, t5, v0.t\n"
        //"vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        "vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v8, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v9, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v9\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        
        "vadd.vx v8, v8, t5, v0.t\n"
        ////"vmv.v.v v10, v8\n"
        ////"vadd.vx v10, v10, t5, v0.t\n"
        //"vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        
        "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        
        "vadd.vv v11, v11, v8\n"
        ////"vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        
        "vsub.vv v11, v1, v11\n" 
        //"vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp

        // SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v11, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1                                      
        
        ////"vmv.v.i v1, 0\n"
        ////"vmerge.vim v1, v1, -1, v0\n"                                        
        //"vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        
        ////"vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        
        "vsub.vx v11, v11, %[q], v0.t\n" // TRUCCO MATTIA
        ////"vsub.vv v3, v11, v2\n" 
        //"vsub.vv v3, v2, v11\n"                 // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2 =  a[i]-0 = a[i]

        // STORE:
        "vse32.v v11, 0(%[bar_res_ptr])\n" 
        ////"vse32.v v3, 0(%[bar_res_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n" // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                         // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[input_0_ptr], %[input_0_ptr], t1\n"         // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[input_1_ptr], %[input_1_ptr], t1\n"         // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[bar_res_ptr], %[bar_res_ptr], t1\n"         // bar_res = bar_res + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [input_0_ptr] "+r"(input_0_ptr), [input_1_ptr] "+r"(input_1_ptr), [bar_res_ptr] "+r"(bar_res_ptr)                                                     // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1)
        : "t0", "t1", "t5", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "memory"
    );
    
    return;
}



//  SCRITTO OTTIMIZZANDO TEMPO DI VITA PER m4 (la numerazione non è la stessa del codice di m1, quello non ha tempo di vita ottimizzato)
void vicuna_barrett_reduce_64input_32modulus_4mul(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n)
{  
    int      n_rimanenti   = n;  
    uint32_t q             = modulus.value;
    uint32_t q_meno1       = q-1;
    uint32_t const_ratio_0 = modulus.const_ratio[0];
    uint32_t const_ratio_1 = modulus.const_ratio[1];
    
                          
    const uint32_t *input_0_ptr = input_0;      // puntatore alla RAM del vettore input   
    const uint32_t *input_1_ptr = input_1;      // puntatore alla RAM del vettore input   
    uint32_t       *bar_res_ptr = bar_res;      // puntatore alla RAM del vettore bar_res (risultato)
    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m4\n"

        // LOAD:
        "vle32.v v4, 0(%[input_0_ptr])\n"           // v4 = input_0                        
        "vle32.v v8, 0(%[input_1_ptr])\n"           // v8 = input_1

        // ALGORITHM:
        // ROUND 1:
        "vmulhu.vx v12, v4, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v16, v4, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v20, v4, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v24, v12, v16\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v12, v24\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        
        "li t5, 1\n"                                                
        "vadd.vx v20, v20, t5, v0.t\n" 
        //"vadd.vv v20, v20, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        "vmul.vx v16, v8, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vx v12, v8, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v28, v24, v16\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v24, v28\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        
        "vadd.vx v12, v12, t5, v0.t\n"
        ////"vmv.v.v v24, v12\n"
        ////"vadd.vx v24, v24, t5, v0.t\n"
        //"vadd.vv v24, v12, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        
        "vmul.vx v28, v8, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v28, v28, v20\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        
        "vadd.vv v28, v28, v12\n"
        ////"vadd.vv v28, v28, v24\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v28, v28, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        
        "vsub.vv v28, v4, v28\n"
        //"vsub.vv v28, v28, v4\n"                // v11 = tmp = input_0 - tmp

        // SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v28, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1                                      
        
        ////"vmv.v.i v4, 0\n"
        ////"vmerge.vim v4, v4, -1, v0\n" 
        //"vsub.vx v4, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        ////"vand.vx v8, v4, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0 

        "vsub.vx v28, v28, %[q], v0.t\n" // TRUCCO MATTIA
        ////"vsub.vv v12, v28, v8\n"
        //"vsub.vv v12, v8, v28\n"                 // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2 =  a[i]-0 = a[i]

        // STORE:
        "vse32.v v28, 0(%[bar_res_ptr])\n"     
        ////"vse32.v v12, 0(%[bar_res_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n" // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                         // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[input_0_ptr], %[input_0_ptr], t1\n"         // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[input_1_ptr], %[input_1_ptr], t1\n"         // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[bar_res_ptr], %[bar_res_ptr], t1\n"         // bar_res = bar_res + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [input_0_ptr] "+r"(input_0_ptr), [input_1_ptr] "+r"(input_1_ptr), [bar_res_ptr] "+r"(bar_res_ptr)                                                     // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1)
        : "t0", "t1", "t5", "v0", "v4", "v8", "v12", "v16", "v20", "v24", "v28", "memory"
    );

    return;
}



/* VERSIONE CON SHIFT INVECE CHE MUL
void cve2_barrett_reduce_64input_32modulus_shift(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n)
{
    int      n_rimanenti   = n;  
    uint32_t q             = modulus.value;
    uint32_t q_meno1       = q-1;
    uint32_t const_ratio_0 = modulus.const_ratio[0];
    uint32_t const_ratio_1 = modulus.const_ratio[1];
    
                          
    const uint32_t *input_0_ptr = input_0;      // puntatore alla RAM del vettore input   
    const uint32_t *input_1_ptr = input_1;      // puntatore alla RAM del vettore input   
    uint32_t       *bar_res_ptr = bar_res;      // puntatore alla RAM del vettore bar_res (risultato)
   
    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        // LOAD:
        "vle32.v v1, 0(%[input_0_ptr])\n"           // v1 = input_0                        
        "vle32.v v2, 0(%[input_1_ptr])\n"           // v2 = input_1

        // ALGORITHM:
        // ROUND 1:
        //"vmulhu.vx v3, v1, %[const_ratio_0]\n"  // v3 = right_hw      = input_0 * const_ratio_0         
        "vsrl.vi v3, v1, 27\n"                    // v3 = right_hw      = input_0 * const_ratio_0         
        "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vx v5, v1, %[const_ratio_1]\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        //"vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vsll.vi v7, v2, 5\n"                     // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 )
        //"vmulhu.vx v8, v2, %[const_ratio_0]\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vsrl.vi v8, v2, 27\n"                    // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v9, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v9\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        "vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        "vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        "vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp

        // SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v11, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1                                      
        "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v3, v2, v11\n"                 // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2 =  a[i]-0 = a[i]

        // STORE:
        "vse32.v v3, 0(%[bar_res_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n" // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                         // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[input_0_ptr], %[input_0_ptr], t1\n"         // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[input_1_ptr], %[input_1_ptr], t1\n"         // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[bar_res_ptr], %[bar_res_ptr], t1\n"         // bar_res = bar_res + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [input_0_ptr] "+r"(input_0_ptr), [input_1_ptr] "+r"(input_1_ptr), [bar_res_ptr] "+r"(bar_res_ptr)                                                     // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1)
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "memory"
    );
    return;
}
*/


// INUTILE:
void cve2_barrett_reduce_64input_32modulus_vmv(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n) {
    int      n_rimanenti   = n;  
    uint32_t q             = modulus.value;
    uint32_t q_meno1       = q-1;
    uint32_t const_ratio_0 = modulus.const_ratio[0];
    uint32_t const_ratio_1 = modulus.const_ratio[1];
    
                          
    const uint32_t *input_0_ptr = input_0;      // puntatore alla RAM del vettore input   
    const uint32_t *input_1_ptr = input_1;      // puntatore alla RAM del vettore input   
    uint32_t       *bar_res_ptr = bar_res;      // puntatore alla RAM del vettore bar_res (risultato)
   
    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "vmv.v.x v12, %[const_ratio_0]\n"       // v12 = const_ratio_0
        "vmv.v.x v13, %[const_ratio_1]\n"       // v13 = const_ratio_1

        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward) 

        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"

        // LOAD:
        "vle32.v v1, 0(%[input_0_ptr])\n"           // v1 = input_0                        
        "vle32.v v2, 0(%[input_1_ptr])\n"           // v2 = input_1

        // ALGORITHM:
        // ROUND 1:
        "vmulhu.vv v3, v1, v12\n"  // v3 = right_hw      = input_0 * const_ratio_0         // TO DO: VEDI SE FUNZIONA LA vmulhu.vX
        "vmul.vx v4, v1, %[const_ratio_1]\n"    // v4 = middle_temp_0 = 32LSB( input_0 * const_ratio_1 )
        "vmulhu.vv v5, v1, v13\n"  // v5 = middle_temp_1 = 32MSB( input_0 * const_ratio_1 ) 
        "vadd.vv v6, v3, v4\n"                  // v6 = middle_low    = right_hw + middle_temp_0
        "vmsgtu.vv v0, v3, v6\n"                // v0 = mid_low_carry = 1 (se v3>v6)
        "vadd.vv v5, v5, v0\n"                  // v5 = middle_hw     = middle_temp_1 + mid_low_carry

        // ROUND 2:
        "vmul.vx v7, v2, %[const_ratio_0]\n"    // v7  = middle_2_temp_0 = 32LSB( input_1 * const_ratio_0 ) 
        "vmulhu.vv v8, v2, v12\n"  // v8  = middle_2_temp_1 = 32MSB( input_1 * const_ratio_0 )
        "vadd.vv v9, v6, v7\n"                  // v9  = middle_2_low    = middle_low + middle_2_temp_0
        "vmsgtu.vv v0, v6, v9\n"                // v0  = mid_2_low_carry = 1 (se v6>v9)
        "vadd.vv v10, v8, v0\n"                 // v10 = middle_2_hw     = middle_2_temp_1 + mid_2_low_carry
        "vmul.vx v11, v2, %[const_ratio_1]\n"   // v11 = tmp = 32LSB( input_1 * const_ratio_1 )
        "vadd.vv v11, v11, v5\n"                // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw
        "vadd.vv v11, v11, v10\n"               // v11 = tmp = 32LSB( input_1 * const_ratio_1 ) + middle_hw + middle_2_hw

        // BARRETT SUBTRACTION:
        "vmul.vx v11, v11, %[q]\n"              // v11 = tmp = 32LSB( tmp * q )
        "vsub.vv v11, v11, v1\n"                // v11 = tmp = input_0 - tmp

        // SHIFT RESULT ( su tmp = v11 ):
        "vmsgtu.vx v0, v11, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v11[i] >  q-1 
                                                // v0[i] = 0                             se v11[i] <= q-1                                      
        "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v3, v2, v11\n"                 // v3[i] = v11 - v2 =  a[i]-q = a[i]-q
                                                // v3[i] = v11 - v2 =  a[i]-0 = a[i]

        // STORE:
        "vse32.v v3, 0(%[bar_res_ptr])\n"     

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n" // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                         // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[input_0_ptr], %[input_0_ptr], t1\n" // input_0 = input_0 + vl              =  input_0 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[input_1_ptr], %[input_1_ptr], t1\n" // input_1 = input_1 + vl              =  input_1 è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[bar_res_ptr], %[bar_res_ptr], t1\n" // bar_res = bar_res + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [input_0_ptr] "+r"(input_0_ptr), [input_1_ptr] "+r"(input_1_ptr), [bar_res_ptr] "+r"(bar_res_ptr)                                                     // list output operands 
        : [q] "r" (q), [q_meno1] "r" (q_meno1), [const_ratio_0] "r" (const_ratio_0), [const_ratio_1] "r" (const_ratio_1)
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v13", "memory"
    );
    return;
}