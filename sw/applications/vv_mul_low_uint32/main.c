#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>
#include "csr.h"

#include "kernels.h"


void generate_vecs(uint32_t *a, uint32_t *b, uint32_t *prod_low_ref, int n, int testnum) {
    switch (testnum) {
        case 0: 
            for(int i = 0; i < n; i++) {
                a[i] = 0;
                b[i] = 0;
                prod_low_ref[i] = 0;                  // 0x00000000 * 0x00000000 = 0x00000000-00000000
            }
            break;
        case 1: 
            for(int i = 0; i < n; i++) {
                a[i] = 1;
                b[i] = 0;
                prod_low_ref[i] = 0;                  // 0x00000001 * 0x00000000 = 0x00000000-00000000
            }
            break;
        case 2: 
            for(int i = 0; i < n; i++) {
                a[i] = 10;
                b[i] = 10;
                prod_low_ref[i] = 100;                // 0x0000000A * 0x0000000A = 0x00000000-00000064 = 100
            }
            break;
        
        case 3: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0x00000001;
                prod_low_ref[i] = 0xFFFFFFFF;         // 0xFFFFFFFF * 0x00000001 = 0x00000000-FFFFFFFF  
            }
            break;
        case 4: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0x00000002;
                prod_low_ref[i] = 0xFFFFFFFE;        // 0xFFFFFFFF * 0x00000002 = 0x00000001-FFFFFFFE
            }
            break;
        case 5: 
            for(int i = 0; i < n; i++) {
                a[i] = 0x0000FFFF;
                b[i] = 0xFFFF0000;
                prod_low_ref[i] = 0x00010000;        // 0x0000FFFF * 0xFFFF0000 = 0X0000FFFE-00010000
            }
            break;
        case 6: 
            for(int i = 0; i < n; i++) {
                a[i] = 0x5000FFFF;
                b[i] = 0xFFFFFFFF;
                prod_low_ref[i] = 0xAFFF0001;        // 0x5000FFFF * 0xFFFFFFFF = 0x5000FFFE-AFFF0001
            }
            break;
        case 7: 
            for(int i = 0; i < n; i++) {
                a[i] = 0xFFFFFFFF;
                b[i] = 0xFFFFFFFF;
                prod_low_ref[i] = 0x00000001;        // 0xFFFFFFFF * 0xFFFFFFFF = 0xFFFFFFFE-00000001
            }
            break;
        
        default: break;
        
    }    
}


void compare_vecs(uint32_t *a, uint32_t *a_ref, int n) {
    for(int i = 0; i < n; i++) {
        if (a[i] != a_ref[i]) {
            //printf("Errore alla posizione %d: \n got=%"PRIu32" \n atteso=%" PRIu32 "\n", i, a[i], a_ref[i]);
            printf("%d: %"PRIu32" %" PRIu32 "\n", i, a[i], a_ref[i]);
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
    uint32_t *a = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *b = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *prod_low = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *prod_low_ref = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *prod_seal = (uint32_t *) malloc(N * sizeof(uint32_t));
    */

    // ALLOCAZIONE VARIABILI PER CYCLES:
    uint32_t cycles_cve2_before, cycles_cve2_after;
    uint32_t cycles_cve2_asm_before, cycles_cve2_asm_after;
    uint32_t cycles_cve2_4mul_before, cycles_cve2_4mul_after;
    uint32_t cycles_seal_before, cycles_seal_after;


    /*
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a == NULL || b == NULL || prod_low == NULL || prod_low_ref == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    */
    


    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);         // ENABLE MCYCLE CSR
    CSR_WRITE(CSR_REG_MCYCLE, 0);                       // RESET CONTATORE

    /*
    // TEST
    volatile int n_runtime = N;
    for (int testnum = 7; testnum < 8; testnum++){ 
        //printf("---------- Test %d, VLMAX=%d, N=%d----------\n", testnum, VLMAX, N);

        // Genero i vettori di input ed il risultato atteso:
        generate_vecs(a, b, prod_low_ref, n_runtime, testnum);

        

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);          // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_mul_low_uint32(prod_low, a, b, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);           // LETTURA CSR
        //compare_vecs(prod_low, prod_low_ref, n_runtime);        // Verifico che il risultato sia corretto
        

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_asm_before);      // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_mul_low_uint32_asm_vset(prod_low, a, b, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_asm_after);       // LETTURA CSR
        compare_vecs(prod_low, prod_low_ref, n_runtime);        // Verifico che il risultato sia corretto


        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_before);     // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_mul_low_uint32_4mul(prod_low, a, b, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_after);      // LETTURA CSR
        compare_vecs(prod_low, prod_low_ref, n_runtime);        // Verifico che il risultato sia corretto

        
        // SERVE SOLO PER MCYCLE
        // Uso l'equivalente SEAL Embedded function (che riceve però scalari): operatore *
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        profile_SEAL_mul_operator(a, b, prod_seal, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);           // LETTURA CSR
        //compare_vecs(prod_low, prod_seal, n_runtime);           // Verifico che il risultato sia corretto

        //printf("TEST:%d - SEAL        CYCLES:%d\n", testnum, cycles_seal_after - cycles_seal_before);
        //printf("TEST:%d - CVE2        CYCLES:%d\n", testnum, cycles_cve2_after - cycles_cve2_before);
        //printf("TEST:%d - CVE2 (asm)  CYCLES:%d\n", testnum, cycles_cve2_asm_after - cycles_cve2_asm_before);
        //printf("TEST:%d - CVE2 (4mul) CYCLES:%d\n", testnum, cycles_cve2_4mul_after - cycles_cve2_4mul_before);
    }
    */


    // SYM: cve32e40x
    volatile int n_sym[4] = {128, 1024, 2048, 4096};
    for (int i = 0; i < 4; i++) {
        volatile int n_runsym = n_sym[i];
        uint32_t *a             = (uint32_t *) malloc(n_runsym * sizeof(uint32_t));   
        uint32_t *b             = (uint32_t *) malloc(n_runsym * sizeof(uint32_t));
        uint32_t *prod_low      = (uint32_t *) malloc(n_runsym * sizeof(uint32_t));
        uint32_t *prod_low_ref  = (uint32_t *) malloc(n_runsym * sizeof(uint32_t));
        uint32_t *prod_seal     = (uint32_t *) malloc(n_runsym * sizeof(uint32_t));
        generate_vecs(a, b, prod_low_ref, n_runsym, 7);

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);          // LETTURA CSR
        cve2_mul_low_uint32(prod_low, a, b, n_runsym);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);           // LETTURA CSR

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_asm_before);      // LETTURA CSR
        cve2_mul_low_uint32_asm_vset(prod_low, a, b, n_runsym);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_asm_after);       // LETTURA CSR
        //compare_vecs(prod_low, prod_low_ref, n_runsym);        // Verifico che il risultato sia corretto

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_before);     // LETTURA CSR
        cve2_mul_low_uint32_4mul(prod_low, a, b, n_runsym);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_after);      // LETTURA CSR
        //compare_vecs(prod_low, prod_low_ref, n_runsym);        // Verifico che il risultato sia corretto
        
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        profile_SEAL_mul_operator(a, b, prod_seal, n_runsym);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);           // LETTURA CSR
        
        printf("%d %d %d %d\n", cycles_seal_after - cycles_seal_before, cycles_cve2_after - cycles_cve2_before, cycles_cve2_asm_after - cycles_cve2_asm_before, cycles_cve2_4mul_after - cycles_cve2_4mul_before);
        free(a);
        free(b);            
        free(prod_low);
        free(prod_low_ref);
        free(prod_seal);
    }

    /*
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    free(b);            
    free(prod_low);
    free(prod_low_ref);
    free(prod_seal);
    */

    
    return EXIT_SUCCESS;
}
