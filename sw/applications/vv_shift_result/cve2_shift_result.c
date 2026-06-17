#include "kernels.h"
#include "../../SEAL_embedded/lib/modulo.h"         // per funzione shift_result() 
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus



__attribute__((noinline)) void profile_SEAL_shift_result(uint32_t *a, uint32_t *shift_seal, uint32_t q, int n) {
    for(int i = 0; i < n; i++) {
            shift_seal[i] = shift_result(a[i], q);
    }
    return;
}



void cve2_shift_result(const uint32_t *shift, const uint32_t *a, const uint32_t q, int n) {

    int n_rimanenti = n;                        
    int vl;                                     // # elementi registro vettoriale                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    uint32_t *shift_ptr = shift;                // puntatore alla RAM del vettore sum (risultato)
    uint32_t q_meno1 = q-1;                     // q-1 così mediante vmsgtu.vx so quando v1 >= q (vmsgtu.vx restituisce 1 quando > e non >=) 

    while (n_rimanenti > 0)                     // uso while e non for per evitare di conoscere # iterazioni che dipende da n (cambia) e VLMAX (fisso)
    {
        if (n_rimanenti < VLMAX){                                     
            vl = n_rimanenti;                                 
        }
        else{
            vl = VLMAX;                                 
        }

        asm volatile(                                           // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
            // SET VL:
            "vsetvli t0, %[vl], e32, m1\n"                      // t0 = VL -> vettori composti da vl elementi da 32 bit ciascuno
            

            // LOAD VECTORS FROM RAM TO VRF:
            "vle32.v v1, 0(%[a_ptr])\n"                         // v1[i] = a[i] carica il vettore a nel registro v1 (dalla memoria puntata da a1)
            


            // ALGORITHM:
            "vmv.v.x v2, %[q]\n"                // v2[i] = q (per ogni i)
            "vmv.v.x v3, x0\n"                  // v3[i] = 0 (per ogni i)

            "vmsgtu.vx v0, v1, %[q_meno1]\n"    // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v1[i] >  q-1 
                                                // v0[i] = 0                             se v1[i] <= q-1       
                        
            "vsub.vv v4, v0, v3\n"              // v4[i] = 0 - 1 = 0xFFFFFFFF     se v0[i] = 1 
                                                // v4[i] = 0 - 0 = 0x00000000     se v0[i] = 0 

            "vand.vv v5, v2, v4\n"              // v5[i] = v4 & v2 = q & 0xFFFFFFFF = q
                                                // v5[i] = v4 & v2 = q & 0x00000000 = 0
         
            "vsub.vv v6, v5, v1\n"              // v6[i] = v1 - v5 =  a[i]-q = a[i]-q
                                                // v6[i] = v1 - v5 =  a[i]-0 = a[i]
           
            
            // STORE VECTORS FROM VRF TO RAM:
            "vse32.v v6, 0(%[shift_ptr])\n"                        // salva il vettore v6 nella RAM puntata da shift_ptr (*shift)


            : [vl] "+r"(vl)                                                 // list output operands 
            : [a_ptr] "r"(a_ptr), [shift_ptr] "r"(shift_ptr), [q] "r"(q), [q_meno1] "r"(q_meno1)    // list input operands 
            : "t0", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "memory"      // clobbered registers (quelli che vengono modificati all'interno dell'asm ()
        );


        n_rimanenti = n_rimanenti - vl;
        a_ptr = a_ptr + vl;
        shift_ptr = shift_ptr + vl;                                
    }

    return;  
}


void cve2_shift_result_subvx_asm_vset(const uint32_t *shift, const uint32_t *a, const uint32_t q, int n) {
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    uint32_t *shift_ptr = shift;                // puntatore alla RAM del vettore sum (risultato)
    uint32_t q_meno1 = q-1;                     // q-1 così mediante vmsgtu.vx so quando v1 >= q (vmsgtu.vx restituisce 1 quando > e non >=) 

    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        // LOOP:
        "1:\n"                              // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"         // se n_rimanenti  > 0  continua 
                                            // se n_rimanenti <= 0  salta alla label "2" (f=forward)
        
        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"      // t0 = min(n_rimanenti, VLMAX) = # elementi
        "vle32.v v1, 0(%[a_ptr])\n"         // v1[i] = a[i] 
        "vmsgtu.vx v0, v1, %[q_meno1]\n"    // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v1[i] >  q-1 
                                            // v0[i] = 0                             se v1[i] <= q-1                                      
        "vsub.vx v4, v0, x0\n"              // v4[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                            // v4[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v5, v4, %[q]\n"            // v5[i] = q & v4 = q & 0xFFFFFFFF = q
                                            // v5[i] = q & v4 = q & 0x00000000 = 0                                  
        "vsub.vv v6, v5, v1\n"              // v6[i] = v1 - v5 =  a[i]-q = a[i]-q
                                            // v6[i] = v1 - v5 =  a[i]-0 = a[i]
        "vse32.v v6, 0(%[shift_ptr])\n"     // salva il vettore v6 nella RAM puntata da shift_ptr (*shift)
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                  // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[shift_ptr], %[shift_ptr], t1\n"          // shift_ptr = shift_ptr + vl

        // LOOP:
        "j 1b\n"                            // salta alla label "1" (b = backward)
        "2:\n"                              // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [shift_ptr] "+r"(shift_ptr)   // list output operands 
        : [q] "r"(q), [q_meno1] "r"(q_meno1)    // list input operands 
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "memory"      // clobbered registers (quelli che vengono modificati all'interno dell'asm ()
    );

    return; 
}


   
void cve2_shift_result_subvx_4lmul(const uint32_t *shift, const uint32_t *a, const uint32_t q, int n){
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    uint32_t *shift_ptr = shift;                // puntatore alla RAM del vettore sum (risultato)
    uint32_t q_meno1 = q-1;                     // q-1 così mediante vmsgtu.vx so quando v1 >= q (vmsgtu.vx restituisce 1 quando > e non >=) 

    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        // LOOP:
        "1:\n"                              // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"         // se n_rimanenti  > 0  continua 
                                            // se n_rimanenti <= 0  salta alla label "2" (f=forward)
        
        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m4\n"      // t0 = min(n_rimanenti, VLMAX) = # elementi
        "vle32.v v4, 0(%[a_ptr])\n"         // v1[i] = a[i] 
        "vmsgtu.vx v0, v4, %[q_meno1]\n"    // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v1[i] >  q-1 
                                            // v0[i] = 0                             se v1[i] <= q-1                                      
        "vsub.vx v8, v0, x0\n"              // v4[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                            // v4[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        "vand.vx v12, v8, %[q]\n"           // v5[i] = q & v4 = q & 0xFFFFFFFF = q
                                            // v5[i] = q & v4 = q & 0x00000000 = 0                                  
        "vsub.vv v16, v12, v4\n"            // v6[i] = v1 - v5 =  a[i]-q = a[i]-q
                                            // v6[i] = v1 - v5 =  a[i]-0 = a[i]
        "vse32.v v16, 0(%[shift_ptr])\n"     // salva il vettore v6 nella RAM puntata da shift_ptr (*shift)
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                  // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[shift_ptr], %[shift_ptr], t1\n"          // shift_ptr = shift_ptr + vl

        // LOOP:
        "j 1b\n"                            // salta alla label "1" (b = backward)
        "2:\n"                              // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [shift_ptr] "+r"(shift_ptr)   // list output operands 
        : [q] "r"(q), [q_meno1] "r"(q_meno1)    // list input operands 
        : "t0", "t1", "v0", "v4", "v8", "v12", "v16", "memory"      // clobbered registers (quelli che vengono modificati all'interno dell'asm ()
    );

    return; 
}




void vicuna_shift_result(const uint32_t *shift, const uint32_t *a, const uint32_t q, int n) {
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    uint32_t *shift_ptr = shift;                // puntatore alla RAM del vettore sum (risultato)
    uint32_t q_meno1 = q-1;                     // q-1 così mediante vmsgtu.vx so quando v1 >= q (vmsgtu.vx restituisce 1 quando > e non >=) 

    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        // LOOP:
        "1:\n"                              // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"         // se n_rimanenti  > 0  continua 
                                            // se n_rimanenti <= 0  salta alla label "2" (f=forward)
        
        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"      // t0 = min(n_rimanenti, VLMAX) = # elementi
        "vle32.v v1, 0(%[a_ptr])\n"         // v1[i] = a[i] 
        "vmsgtu.vx v0, v1, %[q_meno1]\n"    // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v1[i] >  q-1 
                                            // v0[i] = 0                             se v1[i] <= q-1                                      
        ////"vmv.v.i v4, 0\n"
        ////"vmerge.vim v4, v4, -1, v0\n"
        // vmv e vmerge sostituiscono vsub.vx
        //"vsub.vx v4, v0, x0\n"            // v4[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                            // v4[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        
        ////"vand.vx v5, v4, %[q]\n"            // v5[i] = q & v4 = q & 0xFFFFFFFF = q
                                            // v5[i] = q & v4 = q & 0x00000000 = 0         

        "vsub.vx v1, v1, %[q], v0.t\n" // TRUCCO MATTIA                                    
        ////"vsub.vv v6, v1, v5\n"
        // vsub ha source register invertiti
        //"vsub.vv v6, v5, v1\n"              // v6[i] = v1 - v5 =  a[i]-q = a[i]-q
                                            // v6[i] = v1 - v5 =  a[i]-0 = a[i]

        "vse32.v v1, 0(%[shift_ptr])\n"
        ////"vse32.v v6, 0(%[shift_ptr])\n"     // salva il vettore v6 nella RAM puntata da shift_ptr (*shift)
        
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                  // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[shift_ptr], %[shift_ptr], t1\n"          // shift_ptr = shift_ptr + vl

        // LOOP:
        "j 1b\n"                            // salta alla label "1" (b = backward)
        "2:\n"                              // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [shift_ptr] "+r"(shift_ptr)   // list output operands 
        : [q] "r"(q), [q_meno1] "r"(q_meno1)    // list input operands 
        : "t0", "t1", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "memory"      // clobbered registers (quelli che vengono modificati all'interno dell'asm ()
    );

    return; 
}


void vicuna_shift_result_4lmul(const uint32_t *shift, const uint32_t *a, const uint32_t q, int n){
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    uint32_t *shift_ptr = shift;                // puntatore alla RAM del vettore sum (risultato)
    uint32_t q_meno1 = q-1;                     // q-1 così mediante vmsgtu.vx so quando v1 >= q (vmsgtu.vx restituisce 1 quando > e non >=) 

    
    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        // LOOP:
        "1:\n"                              // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"         // se n_rimanenti  > 0  continua 
                                            // se n_rimanenti <= 0  salta alla label "2" (f=forward)
        
        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m4\n"      // t0 = min(n_rimanenti, VLMAX) = # elementi
        "vle32.v v4, 0(%[a_ptr])\n"         // v1[i] = a[i] 
        "vmsgtu.vx v0, v4, %[q_meno1]\n"    // v0[i] = 1 (attenzione non 0xFFFFFFFF) se v1[i] >  q-1 
                                            // v0[i] = 0                             se v1[i] <= q-1                                      
        
        ////"vmv.v.i v8, 0\n"
        ////"vmerge.vim v8, v8, -1, v0\n"
        // vmv e vmerge sostituiscono vsub.vx                                    
        //"vsub.vx v8, v0, x0\n"              // v4[i] = 0 - 1 = 0xFFFFFFFF       se v0[i] = 1 
                                            // v4[i] = 0 - 0 = 0x00000000       se v0[i] = 0 
        
        ////"vand.vx v12, v8, %[q]\n"           // v5[i] = q & v4 = q & 0xFFFFFFFF = q
                                            // v5[i] = q & v4 = q & 0x00000000 = 0                                  
        
        "vsub.vx v4, v4, %[q], v0.t\n" // TRUCCO MATTIA                                    
        ////"vsub.vv v16, v4, v12\n"
        // vsub ha source register invertiti
        //"vsub.vv v16, v12, v4\n"            // v6[i] = v1 - v5 =  a[i]-q = a[i]-q
                                            // v6[i] = v1 - v5 =  a[i]-0 = a[i]
        
        "vse32.v v4, 0(%[shift_ptr])\n"                                    
        ////"vse32.v v16, 0(%[shift_ptr])\n"     // salva il vettore v6 nella RAM puntata da shift_ptr (*shift)
        
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                  // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[shift_ptr], %[shift_ptr], t1\n"          // shift_ptr = shift_ptr + vl

        // LOOP:
        "j 1b\n"                            // salta alla label "1" (b = backward)
        "2:\n"                              // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [shift_ptr] "+r"(shift_ptr)   // list output operands 
        : [q] "r"(q), [q_meno1] "r"(q_meno1)    // list input operands 
        : "t0", "t1", "v0", "v4", "v8", "v12", "v16", "memory"      // clobbered registers (quelli che vengono modificati all'interno dell'asm ()
    );

    return; 
}