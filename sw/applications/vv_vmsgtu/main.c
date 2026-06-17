#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>









void generate_vecs(uint32_t *a, uint32_t *b, uint32_t *a_great_b, uint32_t *ris, int n, int testnum) {
    switch (testnum) {
        case 0: 
            for(int i = 0; i < n; i++) {
                a[i] = 0;                       // ADDENDO 1  + ADDENDO 2  =   CARRY   -   SOMMA
                b[i] = 0;                       //    |            |             |           |
                a_great_b[i] = 0;               // 0x00000000 + 0x00000000 = 0x00000000-0x00000000
                ris[i] = 0;                     // 0x00000000 + 0x00000000 = 0x00000000-0x00000000
            }
            break;
        case 1: 
            for(int i = 0; i < n; i++) {
                a[i] = 1;
                b[i] = 0;
                a_great_b[i] = 1;               // 0x00000001 + 0x00000000 = 0x00000000-0x00000001
                ris[i] = 2;                     // 0x00000001 + 0x00000000 = 0x00000001-0x00000001
            }
            break;
        case 2: 
            for(int i = 0; i < n; i++) {
                a[i] = 0;
                b[i] = 1;
                a_great_b[i] = 0;               // 0x0000000A + 0x0000000A = 0x00000000-0x00000014
                ris[i] = 0;                     // 0x0000000A + 0x0000000A = 0x00000014-0x00000014
            }
            break;
        
        case 3: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0x00000001;
                a_great_b[i] = 1;               // 0xFFFFFFFF + 0x00000001 = 0x00000001-0x00000000
                ris[i] = 0;                     // 0xFFFFFFFF + 0x00000001 = 0x00000001-0x00000000
            }
            break;
        case 4: 
            for(int i = 0; i < n; i++) {
                a[i] = 0x00000001;
                b[i] = 0xFFFFFFFF;
                a_great_b[i] = 0;               // 0xFFFFFFFF + 0x00000002 = 0x00000001-0x00000001
                ris[i] = 1;                     // 0xFFFFFFFF + 0x00000002 = 0x00000001-0x00000001
            }
            break;
        
        default: break;       
    }    
}


void compare_vecs(uint32_t *a, uint32_t *a_ref, int n) {
    for(int i = 0; i < n; i++) {
        if (a[i] != a_ref[i]) {
            printf("%d: %"PRIu32" %" PRIu32" \n", i, a[i], a_ref[i]);
            return;
        }
    }
    //printf("Test superato!\n");
    //printf("Y\n");
}


void vmsgtu_vv(uint32_t *a_great_b, const uint32_t *a, const uint32_t *b, int n)
{
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    uint32_t *a_great_b_ptr = a_great_b;        // puntatore alla RAM del vettore a_great_b (risultato)

    asm volatile(
        "1:\n"                      // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n" // se n_rimanenti  > 0  continua 
                                    // se n_rimanenti <= 0  salta alla label "2" (f=forward)

        // ALGORTIHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"         
        "vle32.v v1, 0(%[a_ptr])\n"                     
        "vle32.v v2, 0(%[b_ptr])\n"                     
        
        "vmv.v.i v3, 0\n"
        "vmsgtu.vv v0, v1, v2\n"                        // ATTENZIONE DEST DELLA "vmsgtu.vv" DEVE ESSERE V0       
                                                        // se v1[i] >  v2[i] -> v0[i]= 1 (attenzione: non 0xFFFFFFFF) 
                                                        // se v1[i] <= v2[i] -> v0[i]= 0 (è lequivalente vettoriale di set-greather-than)
        "vmerge.vim v3, v3, 1, v0\n"
       
       
        "vse32.v v3, 0(%[a_great_b_ptr])\n"
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"          // n_rim     = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                                  // t1        = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                      // a_ptr     = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte
        "add %[b_ptr], %[b_ptr], t1\n"                      // b_ptr     = b_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte  
        "add %[a_great_b_ptr], %[a_great_b_ptr], t1\n"      // a_great_b_ptr = a_great_b_ptr + vl

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [a_great_b_ptr] "+r"(a_great_b_ptr)
        : [n] "r"(n)
        : "t0", "t1", "v0", "v1", "v2", "v3", "memory"
    );
    return;
}


void usa_carry(const uint32_t *a, const uint32_t *b, const uint32_t *ris, int n)
{
    int n_rimanenti = n;                        
    const uint32_t *a_ptr   = a;                // puntatore alla RAM del vettore a   (addendo 1)
    const uint32_t *b_ptr   = b;                // puntatore alla RAM del vettore b   (addendo 2)
    const uint32_t *ris_ptr = ris;              // puntatore alla RAM del vettore ris (risultato)

    asm volatile(
        "1:\n"                      // etichetta (label) di inizio loop
        "blez %[n_rimanenti], 2f\n" // se n_rimanenti  > 0  continua 
                                    // se n_rimanenti <= 0  salta alla label "2" (f=forward)

        // ALGORTIHM:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"         
        "vle32.v v1, 0(%[a_ptr])\n"                     
        "vle32.v v2, 0(%[b_ptr])\n"                     
        
        "vmsgtu.vv v0, v1, v2\n"                        // ATTENZIONE DEST DELLA "vmsgtu.vv" DEVE ESSERE V0       
                                                        // se v1[i] >  v2[i] -> v0[i]= 1    su 1 bit e non su 32bit 
                                                        // se v1[i] <= v2[i] -> v0[i]= 0    su 1 bit e non su 32bit 
        
        // SE OGNI BIT DI V0 LO VOGLIO ESPANDERE SU 32BIT:
        //"vmv.v.i v3, 0\n"
        //"vmerge.vim v3, v3, 1, v0\n"      // 1 o -1                                                
        
        // SE V0 LO VOGLIO USARE COME VETTORE DI CARRY:
        "vmv.v.v v3, v1\n"
        "li t5, 1\n"                                                
        "vadd.vx v3, v1, t5, v0.t\n"             // v3[i] = v1[i] + 1 se v0[i] = 1 (cioè se v1[i] > v2[i]) altrimenti v3[i] = v1[i]
        
        "vse32.v v3, 0(%[ris])\n"
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"          // n_rim     = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                                  // t1        = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[a_ptr], %[a_ptr], t1\n"                      // a_ptr     = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte
        "add %[b_ptr], %[b_ptr], t1\n"                      // b_ptr     = b_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte  
        "add %[ris], %[ris], t1\n"
    

        // LOOP:
        "j 1b\n"                                    // salta alla label "1" (b = backward)
        "2:\n"                                      // etichetta (label) di fine loop

        : [n_rimanenti] "+r"(n_rimanenti), [a_ptr] "+r"(a_ptr), [b_ptr] "+r"(b_ptr), [ris] "+r"(ris)
        : [n] "r"(n)
        : "t0", "t1", "t5", "v0", "v1", "v2", "v3", "memory"
    );
    return;
}







int main(int argc, char *argv[])
{
    volatile int n_runtime = 1024;
    // ALLOCAZIONE DINAMICA DEI VETTORI (che quindi vanno nel heap):
    uint32_t *a             = (uint32_t *) malloc(n_runtime * sizeof(uint32_t));   
    uint32_t *b             = (uint32_t *) malloc(n_runtime * sizeof(uint32_t));
    uint32_t *a_great_b     = (uint32_t *) malloc(n_runtime * sizeof(uint32_t));
    uint32_t *a_great_b_ref = (uint32_t *) malloc(n_runtime * sizeof(uint32_t));
    uint32_t *ris           = (uint32_t *) malloc(n_runtime * sizeof(uint32_t));
    uint32_t *ris_ref       = (uint32_t *) malloc(n_runtime * sizeof(uint32_t));
       
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a_great_b == NULL || a_great_b_ref == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria (a_great_b)\n");
        return EXIT_FAILURE;
    }
    
    

    
    // TEST
    for (int testnum = 0; testnum < 5; testnum++){ 
        //printf("---------- Test %d - N=%d---------\n", testnum, N);

        // Genero i vettori di input ed il risultato atteso:
        generate_vecs(a, b, a_great_b_ref, ris_ref, n_runtime, testnum);
       
        vmsgtu_vv(a_great_b, a, b, n_runtime); 
        compare_vecs(a_great_b, a_great_b_ref, n_runtime); // Verifico che il risultato sia corretto 
        
        usa_carry(a, b, ris, n_runtime);
        compare_vecs(ris, ris_ref, n_runtime); // Verifico che il risultato sia corretto 
    }
    
    


    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    free(b);            
    free(a_great_b);
    free(a_great_b_ref);
    free(ris);
    free(ris_ref);
    
    
    return EXIT_SUCCESS;
}
