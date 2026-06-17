#include "kernels.h"
#include "../../SEAL_embedded/lib/uintmodarith.h"   // per la funzione SEAL: add_mod()
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus


__attribute__((noinline)) void profile_SEAL_add_mod(uint32_t *a, uint32_t *b, uint32_t *add_mod_seal, Modulus *q, int n) {
    for(int i = 0; i < n; i++) {
            //add_uint_nocarry(a[i], b[i], &sum_seal[i]);
            add_mod_seal[i] = add_mod(a[i], b[i], q);
    }
    return;
}


//VETTORIALE

// ATTENZIONE: questa è scritta in modo "quasi-in-place" ovvero dove possibile
//             ovvero dove possibile i risultati vengono riscritti in vettori precedentemente usati
//             quindi ho considerato anche il TEMPO DI VITA DI OGNI VETTORE
void cve2_add_mod(uint32_t *add_mod, const uint32_t *a, const uint32_t *b, const uint32_t q, int n) {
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
        "vsub.vx v1, v0, x0\n"                  // v1[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v1[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v2, v1, %[q]\n"                // v2[i] = q & v1 = q & 0xFFFFFFFF = q
                                                // v2[i] = q & v1 = q & 0x00000000 = 0                                  
        "vsub.vv v0, v2, v3\n"                  // v0[i] = v3 - v2 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v0[i] = v3 - v2 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        "vse32.v v0, 0(%[add_mod_ptr])\n"       // salva il vettore v2 nella RAM puntata da sum_ptr (*add_mod)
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




void cve2_add_mod_4mul(uint32_t *add_mod, const uint32_t *a, const uint32_t *b, const uint32_t q, int n) {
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
        "vsetvli t0, %[n_rimanenti], e32, m4\n" // t0 = min(n_rimanenti, VLMAX) = # elementi
        "vle32.v v4, 0(%[a_ptr])\n"             // v4 = a[i]
        "vle32.v v8, 0(%[b_ptr])\n"             // v8 = b[i]
        "vadd.vv v12, v4, v8\n"                 // v12 = v4 + v8 = a[i] + b[i]   (pointwise addition senza carry)
        // 2) SHIFT_RESULT:
        "vmsgtu.vx v0, v12, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v12[i] >  q-1 
                                                // v0[i] = 0                             se v12[i] <= q-1                                      
        "vsub.vx v4, v0, x0\n"                  // v4[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v4[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v8, v4, %[q]\n"                // v8[i] = q & v4 = q & 0xFFFFFFFF = q
                                                // v8[i] = q & v4 = q & 0x00000000 = 0                                  
        "vsub.vv v0, v8, v12\n"                 // v0[i] = v12 - v8 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v0[i] = v12 - v8 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        "vse32.v v0, 0(%[add_mod_ptr])\n"       // add_mod_ptr[i] = v12 (store in RAM puntata da *add_mod_ptr)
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



void vicuna_add_mod_4mul(uint32_t *add_mod, const uint32_t *a, const uint32_t *b, const uint32_t q, int n) {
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
        "vsetvli t0, %[n_rimanenti], e32, m4\n" // t0 = min(n_rimanenti, VLMAX) = # elementi
        "vle32.v v4, 0(%[a_ptr])\n"             // v4 = a[i]
        "vle32.v v8, 0(%[b_ptr])\n"             // v8 = b[i]
        "vadd.vv v12, v4, v8\n"                 // v12 = v4 + v8 = a[i] + b[i]   (pointwise addition senza carry)
        // 2) SHIFT_RESULT:
        "vmsgtu.vx v0, v12, %[q_meno1]\n"       // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v12[i] >  q-1 
                                                // v0[i] = 0                             se v12[i] <= q-1                                      
        
        ////"vmv.v.i v4, 0\n"
        ////"vmerge.vim v4, v4, -1, v0\n"
        //"vsub.vx v4, v0, x0\n"                  // v4[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                                // v4[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        ////"vand.vx v8, v4, %[q]\n"                // v8[i] = q & v4 = q & 0xFFFFFFFF = q
                                                // v8[i] = q & v4 = q & 0x00000000 = 0                                  
        
        "vsub.vx v12, v12, %[q], v0.t\n" // TRUCCO MATTIA                                        
        ////"vsub.vv v4, v12, v8\n"
        //"vsub.vv v0, v8, v12\n"                 // v0[i] = v12 - v8 =  (a[i]+b[i]) -q = (a[i]+b[i]) -q
                                                // v0[i] = v12 - v8 =  (a[i]+b[i]) -0 = (a[i]+b[i])
        "vse32.v v12, 0(%[add_mod_ptr])\n"
        ////"vse32.v v4, 0(%[add_mod_ptr])\n"       // add_mod_ptr[i] = v12 (store in RAM puntata da *add_mod_ptr)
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