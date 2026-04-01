#include "kernels.h"
#include "../../SEAL_embedded/lib/uintops.h"

//////////////////////
// FUNZIONE SCALARE //
//////////////////////
__attribute__((noinline)) void profile_SEAL_add_uint_nocarry(uint32_t *a, uint32_t *b, uint32_t *sum_seal, int n) {
    for(int i = 0; i < n; i++) {
            add_uint_nocarry(a[i], b[i], &sum_seal[i]);
        }
    return;
}


/////////////////////////
// FUNZIONI VETTORIALI //
/////////////////////////

/** 
 * 
 * @brief Vectorized addition without carry of 2 uint32_t vectors of size n (n can be > VLMAX)
 * 
 * @details
 * Performs element-wise addition:
 *      sum[i] = a[i] + b[i]        for i in [0, n-1]
 * 
 * @param[out] sum  Pointer to output vector sum in memory RAM (size n)
 * @param[in] a     Pointer to input  vector a   in memory RAM (size n)
 * @param[in] b     Pointer to input  vector b   in memory RAM (size n)
 * @param[in] n     Size of the input and output vectors (number of elements)
 * 
 * Internal variables:
 * - n_rimanenti: number of remaining elements to process               (initially n,   decremented by vl in each iteration)
 * - vl         : number of processed elements in each iteration
 * - a_ptr      : pointer in memory RAM to current chunk of vector a    (initially a,   incremented by vl in each iteration)
 * - b_ptr      : pointer in memory RAM to current chunk of vector b    (initially b,   incremented by vl in each iteration)
 * - sum_ptr    : pointer in memory RAM to current chunk of vector sum  (initially sum, incremented by vl in each iteration)
 * 
 * Internal registers used:
 * - t0 : contains VL (vector length)
 * - v0 : contains vl elements of vector a 
 * - v1 : contains vl elements of vector b
 * - v2 : contains vl elements of vector sum 
*/
void cve2_add_nocarry_uint32(uint32_t *sum, const uint32_t *a, const uint32_t *b, int n){
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t *sum_ptr = sum;                    // puntatore alla RAM del vettore sum (risultato)
   

    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward)        

        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"      // t0 = vl = min(n_rimanenti, VLMAX)
        "vle32.v v0, 0(%[a_ptr])\n"                  // v0 = a[i]    (carica il vettore a nel registro v0 dalla RAM puntata da a_ptr)
        "vle32.v v1, 0(%[b_ptr])\n"                  // v1 = b[i]    (carica il vettore b nel registro v1 dalla RAM puntata da b_ptr)
        "vadd.vv v2, v0, v1\n"                       // v2 = v0 + v1 (pointwise addition senza carry)
        "vse32.v v2, 0(%[sum_ptr])\n"                // sum[i] = v2  (salva il vettore v2 nella RAM puntata da sum_ptr)
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"  // n_rim   = n_rim - t0  = n_rim - vl  
        "slli t1, t0, 2\n"                          // t1      = t0 * 4      = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"              // a_ptr   = a_ptr + vl               =  a_ptr   è puntatore a RAM quindi lo devo aggiornare usando il # di byte 
        "add %[b_ptr], %[b_ptr], t1\n"              // b_ptr   = b_ptr + vl               =  b_ptr   è puntatore a RAM quindi lo devo aggiornare usando il # di byte 
        "add %[sum_ptr], %[sum_ptr], t1\n"          // sum_ptr = sum_ptr + vl             =  sum_ptr è puntatore a RAM quindi lo devo aggiornare usando il # di byte 

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [sum_ptr] "+r"(sum_ptr)  // list output operands 
        :                                           // list input operands 
        : "t0", "t1", "v0", "v1", "v2", "memory"    // clobbered registers (quelli che vengono modificati all'interno dell'asm ()    
    );
  
    return;
}



void cve2_add_nocarry_uint32_4mul(uint32_t *sum, const uint32_t *a, const uint32_t *b, int n){
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t *sum_ptr = sum;                    // puntatore alla RAM del vettore sum (risultato)
   

    asm volatile(                               // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
        "1:\n"                                  // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"             // se n_rimanenti  > 0  continua 
                                                // se n_rimanenti <= 0  salta alla label "2" (f=forward)        

        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m4\n"     
        "vle32.v v0, 0(%[a_ptr])\n"                 
        "vle32.v v4, 0(%[b_ptr])\n"                        
        "vadd.vv v8, v0, v4\n"                             
        "vse32.v v8, 0(%[sum_ptr])\n"                      
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"  // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                          // t1      = t0 * 4       = vl * 4    = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"              // a_ptr   = a_ptr + vl               =  a_ptr   è puntatore a RAM quindi lo devo aggiornare usando il # di byte 
        "add %[b_ptr], %[b_ptr], t1\n"              // b_ptr   = b_ptr + vl               =  b_ptr   è puntatore a RAM quindi lo devo aggiornare usando il # di byte 
        "add %[sum_ptr], %[sum_ptr], t1\n"          // sum_ptr = sum_ptr + vl             =  sum_ptr è puntatore a RAM quindi lo devo aggiornare usando il # di byte 

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [sum_ptr] "+r"(sum_ptr)  // list output operands 
        :                                           // list input operands 
        : "t0", "t1", "v0", "v4", "v8", "memory"    // clobbered registers (quelli che vengono modificati all'interno dell'asm ()    
    );
  
    return;   
}







/*  
//////////////////////   VERSIONE VECCHIA CON: 
//  - WHILE IN C
//  - IF NEL WHILE
//  - HA BISOGNO DI #define VLMAX (non sfrutta il fatto che VSETVLI prende il min tra n_rimanenti e VLMAX)
void cve2_add_nocarry_uint32(uint32_t *sum, const uint32_t *a, const uint32_t *b, int n)
{  
    int n_rimanenti = n;                        
    int vl;                                     // # elementi registro vettoriale                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t *sum_ptr = sum;                    // puntatore alla RAM del vettore sum (risultato)
   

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
            "vle32.v v0, 0(%[a_ptr])\n"                         // carica il vettore a nel registro v1 (dalla memoria puntata da a1)
            "vle32.v v1, 0(%[b_ptr])\n"                         // carica il vettore b nel registro v2 (dalla memoria puntata da a2)


            // ALGORITHM:
            "vadd.vv v2, v0, v1\n"                             // v2 = v0 + v1 (pointwise addition senza carry)
            
            
            // STORE VECTORS FROM VRF TO RAM:
            "vse32.v v2, 0(%[sum_ptr])\n"                        // salva il vettore v2 nella RAM puntata da sum_ptr (*sum)


            : [vl] "+r"(vl)                                                     // list output operands 
            : [a_ptr] "r"(a_ptr), [b_ptr] "r"(b_ptr), [sum_ptr] "r"(sum_ptr)    // list input operands 
            : "t0", "v0", "v1", "v2", "memory"                                  // clobbered registers (quelli che vengono modificati all'interno dell'asm ()
        );


        n_rimanenti = n_rimanenti - vl;
        a_ptr = a_ptr + vl;
        b_ptr = b_ptr + vl;
        sum_ptr = sum_ptr + vl;                                
    }
    return;
}
*/





///////////////////////////////// VERSIONE 3 ASM CHE COMPILA TRANNE VADD.VV
/*
void cve2_add_nocarry_uint32(uint32_t *sum, const uint32_t *a, const uint32_t *b, int n)
{  
    int n_rimanenti = n;                        
    int vl;                                     // # elementi registro vettoriale                        
    uint32_t *a_ptr   = a;                      // puntatore alla RAM del vettore a   (addendo 1)
    uint32_t *b_ptr   = b;                      // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t *sum_ptr = sum;                    // puntatore alla RAM del vettore sum (risultato)
   

    while (n_rimanenti > 0)                     // uso while e non for per evitare di conoscere # iterazioni che dipende da n (cambia) e VLMAX (fisso)
    {
        if (n_rimanenti < VLMAX){                                     
            vl = n_rimanenti;                                 
        }
        else{
            vl = VLMAX;                                 
        }

        // setup and copy src operands to VRF
        asm volatile(                                           // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
            // Setto VL:
            "vsetvli t0, %[vl], e32, m1\n"                      // t0 = VL -> vettori composti da vl elementi da 32 bit ciascuno
            
            //"vle.v v0, 0(%[a_ptr])\n"                         // carica il vettore a nel registro v1 (dalla memoria puntata da a1)
            //"vle.v v1, 0(%[b_ptr])\n"                         // carica il vettore b nel registro v2 (dalla memoria puntata da a2)
            "li t2, 0\n"                                        // t2 = 0               = indirizzo VRF in cui mettere v0 
            "li t3, 1\n"                                 // t3 = t0 * 4 = VL * 4 = indirizzo VRF in cui mettere v1 (v1 viene allocato 4 byte dopo v0 nel VRF quindi VL*4)
            "xvle32.v t2, 0(%[a_ptr])\n"                        // carica nel VRF (partendo da indirizzo scritto in t0) il vettore "a" dalla RAM (indirizzo in a_ptr) 
            "xvle32.v t3, 0(%[b_ptr])\n"                        // carica nel VRF (partendo da indirizzo scritto in t0) il vettore "b" dalla RAM (indirizzo in a_ptr) 
            
            //"slli t1, t0, 2\n"                                // NON IN CVE2  // t1 = t0 * 4 (perchè ogni elemento è di 4 byte = 32 bit)
            //"add %[a_ptr], %[a_ptr], t1\n"                    // NON IN CVE2  // aggiorna il puntatore a1 per la prossima iterazione (a1 = a1 + vl)
            //"add %[b_ptr], %[b_ptr], t1\n"                    // NON IN CVE2  // aggiorna il puntatore a2 per la prossima iterazione (a2 = a2 + vl)

            : [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr)          // list output operands
            : [vl] "r"(vl)                                      // list input operands 
            : "t0", "t2", "t3", "memory"      // list clobbered registers (quelli che vengono modificati all'interno dell'asm ())
        );

        
        // cve2_add_nocarry_uint32 algorithm
        asm volatile(
            
            "vadd.vv v2, v0, v1\n"                            // NON IN CVE2  // v2 = v0 + v1 (pointwise addition senza carry)
            
            //"slli t1, t0, 3\n"                                  // t1 = t0*8 = VL*8 = indirizzo VRF in cui mettere v2 (v2 viene allocato 8 byte dopo v0 nel VRF quindi VL*8)
            //"vadd.vv t1, t2, t3\n"
            //"xvadd.vv t1, t2, t3\n"                            
                    
            
            :
            : 
            : "t0", "t1", "t2", "t3", "memory"
        );  
        
        
        // Store result from VRF to memory
        asm volatile(
            //"vse.v v2, (%[sum_ptr])\n"                        // salva il vettore v2 nella memoria puntata da sum_ptr (*sum)
            "slli t4, t0, 3\n"                                  // t4 = t0*8 = VL*8 = indirizzo VRF in cui mettere v2 (v2 viene allocato 8 byte dopo v0 nel VRF quindi VL*8)
            "xvse32.v t4, 0(%[sum_ptr])\n"                      // salva il vettore v2 nella memoria puntata da sum_ptr (*sum)

            //"add %[sum_ptr], %[sum_ptr], t1\n"                // NON IN CVE2      
            
            : [sum_ptr] "+r"(sum_ptr)
            : 
            : "t0", "t4", "memory"
        );


        n_rimanenti = n_rimanenti - vl;
        a_ptr = a_ptr + vl;
        b_ptr = b_ptr + vl;
        sum_ptr = sum_ptr + vl;                                
    }
    return;
}
*/


///////////////////////// VERSIONE PRECEDENTE
/*
void cve2_add_nocarry_uint32(uint32_t *sum, const uint32_t *a, const uint32_t *b, int n)
{  
    int n_rimanenti = n;                        
    int vl;                                     // # elementi registro vettoriale                        
    uint32_t *a_ptr   = a;                      // puntatore alla RAM del vettore a   (addendo 1)
    uint32_t *b_ptr   = b;                      // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t *sum_ptr = sum;                    // puntatore alla RAM del vettore sum (risultato)
   

    while (n_rimanenti > 0)                     // uso while e non for per evitare di conoscere # iterazioni che dipende da n (cambia) e VLMAX (fisso)
    {
        if (n_rimanenti < VLMAX){                                     
            vl = n_rimanenti;                                 
        }
        else{
            vl = VLMAX;                                 
        }

        // setup and copy src operands to VRF
        asm volatile(                                           // volatile dice al compilatore di non ottimizzare perchè lavoriamo sui registri  
            // Setto VL:
            "vsetvli t0, %[vl], e32, m1\n"                      // t0 = VL -> vettori composti da vl elementi da 32 bit ciascuno
            
            //"vle.v v0, 0(%[a_ptr])\n"                         // carica il vettore a nel registro v1 (dalla memoria puntata da a1)
            //"vle.v v1, 0(%[b_ptr])\n"                         // carica il vettore b nel registro v2 (dalla memoria puntata da a2)
            "li t2, 0\n"                                        // t2 = 0               = indirizzo VRF in cui mettere v0 
            "slli t3, t0, 2\n"                                  // t3 = t0 * 4 = VL * 4 = indirizzo VRF in cui mettere v1 (v1 viene allocato 4 byte dopo v0 nel VRF quindi VL*4)
            "xvle32.v t2, 0(%[a_ptr])\n"                        // carica nel VRF (partendo da indirizzo scritto in t0) il vettore "a" dalla RAM (indirizzo in a_ptr) 
            "xvle32.v t3, 0(%[b_ptr])\n"                        // carica nel VRF (partendo da indirizzo scritto in t0) il vettore "b" dalla RAM (indirizzo in a_ptr) 
            
            //"slli t1, t0, 2\n"                                // NON IN CVE2  // t1 = t0 * 4 (perchè ogni elemento è di 4 byte = 32 bit)
            //"add %[a_ptr], %[a_ptr], t1\n"                    // NON IN CVE2  // aggiorna il puntatore a1 per la prossima iterazione (a1 = a1 + vl)
            //"add %[b_ptr], %[b_ptr], t1\n"                    // NON IN CVE2  // aggiorna il puntatore a2 per la prossima iterazione (a2 = a2 + vl)

            : [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr)          // list output operands
            : [vl] "r"(vl)                                      // list input operands 
            : "t0", "t2", "t3", "memory"      // list clobbered registers (quelli che vengono modificati all'interno dell'asm ())
        );

        
        // cve2_add_nocarry_uint32 algorithm
        asm volatile(
            "vadd.vv v2, v0, v1\n"                            // NON IN CVE2  // v2 = v0 + v1 (pointwise addition senza carry)
            //"xvadd.vv t1"  // ATTENZIONE: DEVO USARE XVADD.VV VEDERE LINK CON TEORIA 
            :
            : 
            : "v2", "memory"
        );  
        
        
        // Store result from VRF to memory
        asm volatile(
            //"vse.v v2, (%[sum_ptr])\n"                        // salva il vettore v2 nella memoria puntata da sum_ptr (*sum)
            "slli t4, t0, 3\n"                                  // t4 = t0*8 = VL*8 = indirizzo VRF in cui mettere v2 (v2 viene allocato 8 byte dopo v0 nel VRF quindi VL*8)
            "xvse32.v t4, 0(%[sum_ptr])\n"                      // salva il vettore v2 nella memoria puntata da sum_ptr (*sum)

            //"add %[sum_ptr], %[sum_ptr], t1\n"                // NON IN CVE2      
            
            : [sum_ptr] "+r"(sum_ptr)
            : 
            : "t0", "t4", "memory"
        );


        n_rimanenti = n_rimanenti - vl;
        a_ptr = a_ptr + vl;
        b_ptr = b_ptr + vl;
        sum_ptr = sum_ptr + vl;                                
    }
    return;
}

*/