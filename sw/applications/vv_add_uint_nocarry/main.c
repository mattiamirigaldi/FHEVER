#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>
#include "../../SEAL_embedded/lib/uintops.h"
#include "csr.h"

#include "kernels.h"





void generate_vecs(uint32_t *a, uint32_t *b, uint32_t *sum_ref, int n, int testnum) {
    switch (testnum) {
        case 0: 
            for(int i = 0; i < n; i++) {
                a[i] = 0;
                b[i] = 0;
                sum_ref[i] = 0;
            }
            break;
        case 1: 
            for(int i = 0; i < n; i++) {
                a[i] = 1;
                b[i] = 0;
                sum_ref[i] = 1;
            }
            break;
        case 2: 
            for(int i = 0; i < n; i++) {
                a[i] = 10;
                b[i] = 10;
                sum_ref[i] = 20;
            }
            break;
        
        case 3: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0x00000001;
                sum_ref[i] = 0x00000000;        // CASO 1: overflow
            }
            break;
        case 4: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0x00000002;
                sum_ref[i] = 0x00000001;        // CASO 2: overflow
            }
            break;
        case 5: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0xFFFFFFFF;
                sum_ref[i] = 0xFFFFFFFE;        // CASO 3: overflow
            }
            break;
        
        default: break;
        
    }    
}


void compare_vecs(uint32_t *a, uint32_t *a_ref, int n) {
    uint8_t error_flag = 0;
    for(int i = 0; i < n; i++) {
        if (a[i] != a_ref[i]) {
            error_flag = 1;
            //printf("Errore alla posizione %d: \n got=%"PRIu32" \n atteso=%" PRIu32 "\n", i, a[i], a_ref[i]); 
            printf("%d:%"PRIu32" %" PRIu32 "\n", i, a[i], a_ref[i]); 
            return;
        }
    }
    //printf("Test superato!\n");
    printf("Y\n");
}






int main(int argc, char *argv[])
{
    /*
    // ALLOCAZIONE DINAMICA DEI VETTORI (che quindi vanno nel heap):
    uint32_t *a        = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *b        = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *sum      = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *sum_ref  = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *sum_seal = (uint32_t *) malloc(N * sizeof(uint32_t));
    */

    // ALLOCAZIONE VRIABILI PER CYCLES:
    uint32_t cycles_cve2_before, cycles_cve2_after;
    uint32_t cycles_seal_before, cycles_seal_after;
    uint32_t cycles_cve2_4mul_before, cycles_cve2_4mul_after;


    

    /*
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a == NULL || b == NULL || sum == NULL || sum_ref == NULL || sum_seal == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    */
    
    


    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);         // ENABLE MCYCLE CSR
    CSR_WRITE(CSR_REG_MCYCLE, 0);                       // RESET CONTATORE


    /*
    // TEST
    volatile int n_runtime = N;                     // PER EVITARE CHE COMPILATORE FACCIA OTTIMIZZAZIONI
    //printf("Testing function: cve2_add_nocarry_uint32() \n");               // TOLTE PER SIMULAZIONE
    for (int testnum = 5; testnum < 6; testnum++){ 
        //printf("---------- Test %d, N=%d----------\n", testnum, N);       // TOLTE PER SIMULAZIONE:

        // Genero i vettori di input ed il risultato atteso:
        generate_vecs(a, b, sum_ref, n_runtime, testnum);


        
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);          // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_add_nocarry_uint32(sum, a, b, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);           // LETTURA CSR
        compare_vecs(sum, sum_ref, n_runtime);
        

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_before);     // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_add_nocarry_uint32_4mul(sum, a, b, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_after);      // LETTURA CSR
        compare_vecs(sum, sum_ref, n_runtime);
        

        // Uso l'equivalente SEAL Embedded function (che riceve però scalari)
        // SERVE SOLO PER MCYCLE:
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        profile_SEAL_add_uint_nocarry(a, b, sum_seal, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);           // LETTURA CSR
        compare_vecs(sum, sum_seal, n_runtime);


        
        // TOLTE PER SIMULAZIONE:
        //printf("TEST:%d - SEAL        CYCLES:%d\n", testnum, cycles_seal_after - cycles_seal_before);
        //printf("TEST:%d - CVE2 (1mul) CYCLES:%d\n", testnum, cycles_cve2_after - cycles_cve2_before);
        //printf("TEST:%d - CVE2 (4mul) CYCLES:%d\n", testnum, cycles_cve2_4mul_after - cycles_cve2_4mul_before);   
    }
    */
    
    

    
    // SYM VICUNA: cve32e40x
    volatile int n_sym[4] = {128, 1024, 2048, 4096};
    for(int i=0; i<4; i++){
        volatile int n_sym_runtime = n_sym[i];
        uint32_t *a        = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *b        = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *sum      = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *sum_ref  = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *sum_seal = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        generate_vecs(a, b, sum_ref, n_sym_runtime, 5);

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);          // LETTURA CSR
        cve2_add_nocarry_uint32(sum, a, b, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);           // LETTURA CSR
        //compare_vecs(sum, sum_ref, n_sym_runtime);

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_before);     // LETTURA CSR
        cve2_add_nocarry_uint32_4mul(sum, a, b, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_after);      // LETTURA CSR
        //compare_vecs(sum, sum_ref, n_sym_runtime);
        
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        profile_SEAL_add_uint_nocarry(a, b, sum_seal, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);           // LETTURA CSR

        printf("%d %d %d\n", cycles_seal_after - cycles_seal_before, cycles_cve2_after - cycles_cve2_before, cycles_cve2_4mul_after - cycles_cve2_4mul_before);
        free(a);
        free(b);            
        free(sum);
        free(sum_ref);
        free(sum_seal);
    } 
    
    


    /*
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    free(b);            
    free(sum);
    free(sum_ref);
    free(sum_seal);
    */

    return EXIT_SUCCESS;
}
