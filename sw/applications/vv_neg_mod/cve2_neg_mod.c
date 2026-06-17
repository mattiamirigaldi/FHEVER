#include "kernels.h"
#include "../../SEAL_embedded/lib/uintmodarith.h"   // per funzione neg_mod() 
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus


__attribute__((noinline)) void profile_SEAL_neg_mod(uint32_t *a, uint32_t *neg_seal, Modulus *q, int n) {
    for(int i = 0; i < n; i++) {
            neg_seal[i] = neg_mod(a[i], q);
    }
    return;
}




void cve2_neg_mod(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n){
    int vl;                                     // # elementi registro vettoriale                        
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   
    uint32_t       *neg_ptr = neg;              // puntatore alla RAM del vettore neg
    
    

    asm volatile(
        "vsetvli t0, %[n_rimanenti], e32, m1\n"
        "vmv.v.x v5, x0\n"              // v5[i] = 0 (per ogni i)
        "vmv.v.x v2, %[q]\n"            // v2[i] = q (per ogni i)
        :
        : [q] "r"(q), [vl] "r"(vl), [n_rimanenti] "r"(n_rimanenti)
        : "v2", "v5", "memory"
    );
    
    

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
            "vle32.v v1, 0(%[a_ptr])\n"     // v1[i] = a[i] carica il vettore a nel registro v1 (dalla memoria puntata da a)
            


            // ALGORITHM: 
            "vmsgtu.vx v0, v1, x0\n"        // ATTENZIONE DEST DELLA "vmsgtu.vx" DEVE ESSERE V0       
                                            // se v1[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                            // se v1[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
            
            "vsub.vv v3, v0, v5\n"          // se v0[i] =  1 -> v3[i]= v5 - v0 = 0 - 1 = 0xFFFFFFFF
                                            // se v0[i] =  0 -> v3[i]= v5 - v0 = 0 - 0 = 0x00000000
            
            

            "vsub.vv v4, v1, v2\n"          // v4[i] = v2[i] - v1[i] =  q - a[i]
                                            // v4[i] = q - v1[i]     =  q - a[i]


            "vand.vv v6, v4, v3\n"          // se v3[i] = 0xFFFFFFFF -> v6[i] = v4[i] = q - a[i]
                                            // se v3[i] = 0x00000000 -> v6[i] = v4[i] = 0

            
            // STORE VECTORS FROM VRF TO RAM:
            "vse32.v v6, 0(%[neg_ptr])\n"   // salva il vettore v6 nella RAM puntata da neg_ptr (*neg)


            : [vl] "+r"(vl)                                             // list output operands 
            : [a_ptr] "r"(a_ptr), [neg_ptr] "r"(neg_ptr), [q] "r"(q)    // list input operands 
            : "t0", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "memory"  // clobbered registers (quelli che vengono modificati all'interno dell'asm ()
        );


        n_rimanenti = n_rimanenti - vl;
        a_ptr = a_ptr + vl;
        neg_ptr = neg_ptr + vl;                                
    }
    return;  
}



void cve2_neg_mod_subvx(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n){
    int vl;                                     // # elementi registro vettoriale
    int n_rimanenti = n;                                           
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   
    uint32_t       *neg_ptr = neg;              // puntatore alla RAM del vettore neg
    
    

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
            "vle32.v v1, 0(%[a_ptr])\n"     // v1[i] = a[i] carica il vettore a nel registro v1 (dalla memoria puntata da a)
            


            // ALGORITHM: 
            "vmsgtu.vx v0, v1, x0\n"        // ATTENZIONE DEST DELLA "vmsgtu.vx" DEVE ESSERE V0       
                                            // se v1[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                            // se v1[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
            
            "vsub.vx v3, v0, x0\n"          // se v0[i] =  1 -> v3[i]= v5 - v0 = 0 - 1 = 0xFFFFFFFF
                                            // se v0[i] =  0 -> v3[i]= v5 - v0 = 0 - 0 = 0x00000000
           
            

            "vsub.vx v4, v1, %[q]\n"        // v4[i] = v2[i] - v1[i] =  q - a[i]
                                            // v4[i] = q - v1[i]     =  q - a[i]


            "vand.vv v6, v4, v3\n"          // se v3[i] = 0xFFFFFFFF -> v6[i] = v4[i] = q - a[i]
                                            // se v3[i] = 0x00000000 -> v6[i] = v4[i] = 0

            
            // STORE VECTORS FROM VRF TO RAM:
            "vse32.v v6, 0(%[neg_ptr])\n"   // salva il vettore v6 nella RAM puntata da neg_ptr (*neg)


            : [vl] "+r"(vl)                                                 // list output operands 
            : [a_ptr] "r"(a_ptr), [neg_ptr] "r"(neg_ptr), [q] "r"(q)        // list input operands 
            : "t0", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "memory"      // clobbered registers (quelli che vengono modificati all'interno dell'asm ()
        );


        n_rimanenti = n_rimanenti - vl;
        a_ptr = a_ptr + vl;
        neg_ptr = neg_ptr + vl;                                
    }
    return;  
}


/////////////////////////////////////////////////////////////////////////
//// TRADUZIONE IN ASSEMBLY DI: WHILE, IF E AGGIORNAMENTO PUNTATORI  ////
/////////////////////////////////////////////////////////////////////////
void cve2_neg_mod_subvx_asm(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n){
    int vlmax = VLMAX;
    int vl    = 0;
    int n_rimanenti = n;
    const uint32_t *a_ptr = a;
    uint32_t     *neg_ptr = neg;
    

    asm volatile(
        // WHILE (n_rimanenti > 0)
        "1:\n"
        "blez %[n_rimanenti], 4f\n"                 // if (n_rimanenti <= 0) esci

        // if (n_rimanenti < VLMAX) vl = n_rimanenti; else vl = VLMAX;
        "blt %[n_rimanenti], %[vlmax], 2f\n"
        "mv %[vl], %[vlmax]\n"
        "j 3f\n"

        "2:\n"
        "mv %[vl], %[n_rimanenti]\n"

        // ALGORITHM:
        "3:\n"
        "vsetvli t0, %[vl], e32, m1\n"
        "vle32.v v1, 0(%[a_ptr])\n" 
        "vmsgtu.vx v0, v1, x0\n"
        "vsub.vx v3, v0, x0\n"
        "vsub.vx v4, v1, %[q]\n"
        "vand.vv v6, v4, v3\n"
        "vse32.v v6, 0(%[neg_ptr])\n"
 
        

        // AGGIORNAMENTO PUNTATORI:     
        "sub %[n_rimanenti], %[n_rimanenti], %[vl]\n"   // n_rimanenti = n_rimanenti - vl;
        "slli t1, %[vl], 2\n"                           // essendo uint32_t*, incremento di 4*vl byte
        "add %[a_ptr], %[a_ptr], t1\n"                  //a_ptr = a_ptr + vl;
        "add %[neg_ptr], %[neg_ptr], t1\n"              // neg_ptr = neg_ptr + vl;

        // TORNA ALL'INIZIO DEL WHILE
        "j 1b\n"

        // FINE
        "4:\n"
        : [vl] "+r"(vl), [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [neg_ptr] "+r"(neg_ptr)
        : [q] "r"(q), [vlmax] "r"(vlmax)
        : "t0", "t1", "v0", "v1", "v3", "v4", "v6", "memory"
    );
    return;
}



//////////////////////////////////////////////////////////////////////////////////////////////
//// VSETVLI PRNEDE IL MIN TRA n_rimanenti e VLMAX (evito di scrivere if di n_rimanenti)  ////
//////////////////////////////////////////////////////////////////////////////////////////////
void cve2_neg_mod_subvx_asm_vset(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n){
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
        "vsub.vx v3, v0, x0\n"
        "vsub.vx v4, v1, %[q]\n"
        "vand.vv v6, v4, v3\n"
        "vse32.v v6, 0(%[neg_ptr])\n"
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



void cve2_neg_mod_subvx_4lmul(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n){
    int n_rimanenti = n;
    const uint32_t *a_ptr = a;
    uint32_t *neg_ptr = neg;

    asm volatile(
        "1:\n"                              // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"         // se n_rimaneti   > 0  continua WHILE (n_rimanenti > 0)
                                            // se n_rimanenti <= 0  salta alla label "2" (f=forward)
        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m4\n" // t0 = min(n_rimanenti, VLMAX) = # elementi  con LMUL=4
        "vle32.v v4, 0(%[a_ptr])\n"             // v4-7   = a[i]
        "vmsgtu.vx v0, v4, x0\n"                // v0-3   = 0 o 1
        "vsub.vx v8, v0, x0\n"                  // v8-11  = 0 o 0xFFFFFFF
        "vsub.vx v12, v4, %[q]\n"               // v12-15 = q - a[i]
        "vand.vv v16, v12, v8\n"                // v16-19 = (q - a[i]) & v8-11
        "vse32.v v16, 0(%[neg_ptr])\n"

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"
        "slli t1, t0, 2\n"
        "add %[a_ptr], %[a_ptr], t1\n"
        "add %[neg_ptr], %[neg_ptr], t1\n"

        // loop
        "j 1b\n"
        "2:\n"

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [neg_ptr] "+r"(neg_ptr)
        : [q] "r"(q)
        : "t0", "t1", "v0", "v4", "v8", "v12", "v16", "memory"
    );
    return;
}

void cve2_neg_mod_struct(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n, cve2_utilvecs_t *utilvecs) {

    int n_rimanenti = n;                        
    int vl;                                     // # elementi registro vettoriale                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   
    uint32_t *neg_ptr = neg;                    // puntatore alla RAM del vettore neg
    uint32_t *q_vec_ptr    = utilvecs->q_vec;     // puntatore alla RAM del vettore q_vec
    uint32_t *zero_vec_ptr = utilvecs->zero_vec;  // puntatore alla RAM del vettore di zeri

    asm volatile(
        "vle32.v v5, 0(%[zero_vec_ptr])\n"
        "vle32.v v2, 0(%[q_vec_ptr])\n"
        :
        : [q_vec_ptr] "r"(q_vec_ptr), [zero_vec_ptr] "r"(zero_vec_ptr), [vl] "r"(vl)
        : "v2", "v5", "memory"
    );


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
            "vle32.v v1, 0(%[a_ptr])\n"     // v1[i] = a[i] carica il vettore a nel registro v1 (dalla memoria puntata da a)
            

            // ALGORITHM: 
            "vmsgtu.vx v0, v1, x0\n"        // ATTENZIONE DEST DELLA "vmsgtu.vx" DEVE ESSERE V0       
                                            // se v1[i] >  0 -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                            // se v1[i] <= 0 -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
            
            "vsub.vv v3, v0, v5\n"          // se v0[i] =  1 -> v3[i]= v5 - v0 = 0 - 1 = 0xFFFFFFFF
                                            // se v0[i] =  0 -> v3[i]= v5 - v0 = 0 - 0 = 0x00000000
            
            
            "vsub.vv v4, v1, v2\n"        // v4[i] = v2[i] - v1[i] =  q - a[i]
                                          // v4[i] = q - v1[i]     =  q - a[i]


            "vand.vv v6, v4, v3\n"          // se v3[i] = 0xFFFFFFFF -> v6[i] = v4[i] = q - a[i]
                                            // se v3[i] = 0x00000000 -> v6[i] = v4[i] = 0

            
            // STORE VECTORS FROM VRF TO RAM:
            "vse32.v v6, 0(%[neg_ptr])\n"   // salva il vettore v6 nella RAM puntata da neg_ptr (*neg)


            : [vl] "+r"(vl)                                             // list output operands 
            : [a_ptr] "r"(a_ptr), [neg_ptr] "r"(neg_ptr), [q] "r"(q)   // list input operands 
            : "t0", "v0", "v1", "v2","v3", "v4", "v5", "v6", "memory"        // clobbered registers (quelli che vengono modificati all'interno dell'asm ()
        );


        n_rimanenti = n_rimanenti - vl;
        a_ptr = a_ptr + vl;
        neg_ptr = neg_ptr + vl;                                
    }
    return;  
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


void vicuna_neg_mod_4mul(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n){
    int n_rimanenti = n;
    const uint32_t *a_ptr = a;
    uint32_t *neg_ptr = neg;

    asm volatile(
        "1:\n"                              // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n"         // se n_rimaneti   > 0  continua WHILE (n_rimanenti > 0)
                                            // se n_rimanenti <= 0  salta alla label "2" (f=forward)
        // ALGORITHM:
        "vsetvli t0, %[n_rimanenti], e32, m4\n" // t0 = min(n_rimanenti, VLMAX) = # elementi  con LMUL=4
        "vle32.v v4, 0(%[a_ptr])\n"             // v4-7   = a[i]
        "vmsgtu.vx v0, v4, x0\n"                // v0-3   = 0 o 1
        
        "vmv.v.i v8, 0\n"
        ////"vmerge.vim v8, v8, -1, v0\n"
        //"vsub.vx v8, v0, x0\n"                  // sostituisco con vmv e vmerge
        
        ////"vrsub.vx v12, v4, %[q]\n"               
        //"vsub.vx v12, v4, %[q]\n"               // sostituisco con vrsub 
        
        "vrsub.vx v8, v4, %[q], v0.t\n" //TRUCCO MATTIA CON VRSUB
        ////"vand.vv v16, v12, v8\n"                
        
        "vse32.v v8, 0(%[neg_ptr])\n"
        ////"vse32.v v16, 0(%[neg_ptr])\n"

        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"
        "slli t1, t0, 2\n"
        "add %[a_ptr], %[a_ptr], t1\n"
        "add %[neg_ptr], %[neg_ptr], t1\n"

        // loop
        "j 1b\n"
        "2:\n"

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [neg_ptr] "+r"(neg_ptr)
        : [q] "r"(q)
        : "t0", "t1", "v0", "v4", "v8", "v12", "v16", "memory"
    );
    return;
}






/*      VERSIONE VECCHIA
void cve2_neg_mod(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n){

    int n_rimanenti = n;                        
    int vl;                                     // # elementi registro vettoriale                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   
    uint32_t *neg_ptr = neg;                    // puntatore alla RAM del vettore neg
   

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
            


            // ALGORITHM:
            "vmv.v.x v5, x0\n"

            "vmv.v.x v1, %[q]\n"            // v1[i] = q (per ogni i)
            "vmsgtu.vx v2, v0, x0\n"        // se v0[i] >  0 -> v2[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                            // se v0[i] <= 0 -> v2[i]= 0 (è lequivalente vettoriale di set-greather-than)
            
            "vsub.vv v2, v5, v2\n"
            
            "vsub.vv v3, v1, v0\n"          // v3[i] = v1[i] - v0[i] =  q - a[i]
            "vand.vv v4, v3, v2\n"          // v4[i] = v3[i] & v2[i] = (q - a[i]) & 0xFFFFFFFF/0x00000000

            
            // STORE VECTORS FROM VRF TO RAM:
            "vse32.v v4, 0(%[neg_ptr])\n"                        // salva il vettore v2 nella RAM puntata da sum_ptr (*sum)


            : [vl] "+r"(vl)                                                     // list output operands 
            : [a_ptr] "r"(a_ptr), [neg_ptr] "r"(neg_ptr), [q] "r"(q)    // list input operands 
            : "t0", "v0", "v1", "v2", "v3", "v4", "memory"                                  // clobbered registers (quelli che vengono modificati all'interno dell'asm ()
        );


        n_rimanenti = n_rimanenti - vl;
        a_ptr = a_ptr + vl;
        neg_ptr = neg_ptr + vl;                                
    }

    return;  
}
*/