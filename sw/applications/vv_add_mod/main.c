#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>
#include "../../SEAL_embedded/lib/uintmodarith.h"   // per la funzione SEAL: add_mod()
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus
#include "csr.h"

#include "kernels.h"

static const uint32_t MOD_Q = 1053818881U; // Q = 1.053.818.881 (modulo primo)



void generate_vecs(uint32_t *a, uint32_t *b, uint32_t *add_mod_ref, int n, int testnum) {
    switch (testnum) {
        case 0: 
            for(int i = 0; i < n; i++) {
                a[i] = 0;
                b[i] = 0;
                add_mod_ref[i] = 0;             // 0 + 0 = 0                    -> shift_result: 0
            }
            break;
        case 1: 
            for(int i = 0; i < n; i++) {
                a[i] = MOD_Q-1;
                b[i] = 0;
                add_mod_ref[i] = MOD_Q-1;       // (MOD_Q-1) + 0 = MOD_Q-1      -> shift_result: MOD_Q-1 = 1053818880
            }
            break;
        case 2: 
            for(int i = 0; i < n; i++) {
                a[i] = MOD_Q-11;
                b[i] = 10;
                add_mod_ref[i] = MOD_Q-1;       // (MOD_Q-11) + 10 = MOD_Q-1    -> shift_result: MOD_Q-1 = 1053818880
            }
            break;
        
        case 3: 
            for(int i = 0; i < n; i++) {
                a[i] = MOD_Q;
                b[i] = 0;
                add_mod_ref[i] = 0;             // MOD_Q + 0 = MOD_Q            -> shift_result: 0
            }
            break;
        case 4: 
            for(int i = 0; i < n; i++) {
                a[i] = MOD_Q;
                b[i] = 1;
                add_mod_ref[i] = 1;             // MOD_Q + 1 = MOD_Q+1          -> shift_result: 1
            }
            break;
        case 5: 
            for(int i = 0; i < n; i++) {
                a[i] = 2*MOD_Q -2;
                b[i] = 1;
                add_mod_ref[i] = MOD_Q-1;    // (2*MOD_Q-2) + 1 = 2*MOD_Q-1  -> shift_result: MOD_Q-1 = 1053818880
            }
            break;
        case 6: 
            for(int i = 0; i < n; i++) {
                a[i] = MOD_Q -10;
                b[i] = MOD_Q -20;
                add_mod_ref[i] = MOD_Q -30;    // (MOD_Q-10) + (MOD_Q-20) = 2*MOD_Q-30     -> shift_result: MOD_Q-30 = 1053818851
            }
            break;
        default: break;
    }    
}


void compare_vecs(uint32_t *a, uint32_t *a_ref, int n) {
    for(int i = 0; i < n; i++) {
        if (a[i] != a_ref[i]) {
            //printf("Errore alla posizione %d: \n got=%"PRIu32" \n atteso=%" PRIu32 "\n", i, a[i], a_ref[i]);
            printf("%d: %"PRIu32" %"PRIu32"\n", i, a[i], a_ref[i]);
            return;
        }
    }
    //printf("Test superato!\n");
    printf("Y\n");
}






int main(int argc, char *argv[])
{
    Modulus q;
    q.value = MOD_Q;

    /*
    // ALLOCAZIONE DINAMICA DEI VETTORI (che quindi vanno nel heap):
    uint32_t *a            = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *b            = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *add_mod      = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *add_mod_ref  = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *add_mod_seal = (uint32_t *) malloc(N * sizeof(uint32_t));
    */

    // ALLOCAZIONE VRIABILI PER CYCLES:
    uint32_t cycles_cve2_before, cycles_cve2_after;
    uint32_t cycles_seal_before, cycles_seal_after;
    uint32_t cycles_cve2_4mul_before, cycles_cve2_4mul_after;
    uint32_t cycles_vicuna_before, cycles_vicuna_after;
    uint32_t cycles_vicuna_4mul_before, cycles_vicuna_4mul_after;

    /*
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a == NULL || b == NULL || add_mod == NULL || add_mod_ref == NULL || add_mod_seal == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    */
    


    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);         // ENABLE MCYCLE CSR
    CSR_WRITE(CSR_REG_MCYCLE, 0);                       // RESET CONTATORE


    /*
    // TEST
    volatile int n_runtime = N; // PER EVITARE CHE COMPILATORE FACCIA OTTIMIZZAZIONI
    for (int testnum = 0; testnum < 7; testnum++){ 
        //printf("---------- Test %d, VLMAX=%d, N=%d----------\n", testnum, VLMAX, N);

        // Genero i vettori di input ed il risultato atteso:
        generate_vecs(a, b, add_mod_ref, n_runtime, testnum);

        
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);          // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_add_mod(add_mod, a, b, MOD_Q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);           // LETTURA CSR
        compare_vecs(add_mod, add_mod_ref, n_runtime);

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_before);     // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_add_mod_4mul(add_mod, a, b, MOD_Q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_after);      // LETTURA CSR
        compare_vecs(add_mod, add_mod_ref, n_runtime);
        

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);          // LETTURA CSR
        vicuna_add_mod(add_mod, a, b, MOD_Q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);           // LETTURA CSR
        compare_vecs(add_mod, add_mod_ref, n_runtime);
        
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_before);     // LETTURA CSR
        vicuna_add_mod_4mul(add_mod, a, b, MOD_Q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_after);      // LETTURA CSR
        compare_vecs(add_mod, add_mod_ref, n_runtime);

        // Uso l'equivalente SEAL Embedded function (che riceve però scalari)
        // SERVE SOLO PER MCYCLE:
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        profile_SEAL_add_mod(a, b, add_mod_seal, &q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);           // LETTURA CSR
        compare_vecs(add_mod, add_mod_seal, n_runtime);
        


        //printf("TEST:%d - SEAL        CYCLES:%d\n", testnum, cycles_seal_after - cycles_seal_before);
        //printf("TEST:%d - CVE2        CYCLES:%d\n", testnum, cycles_cve2_after - cycles_cve2_before);
        //printf("TEST:%d - CVE2 (4mul) CYCLES:%d\n", testnum, cycles_cve2_4mul_after - cycles_cve2_4mul_before);
    }
    */
    

    
    // SYM VICUNA: cve32e40x
    volatile int n_sym[4] = {128, 1024, 2048, 4096};
    for(int i=0; i<4; i++){
        volatile int n_sym_runtime = n_sym[i];
        uint32_t *a            = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *b            = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *add_mod      = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *add_mod_ref  = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *add_mod_seal = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        generate_vecs(a, b, add_mod_ref, n_sym_runtime, 6);

        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        profile_SEAL_add_mod(a, b, add_mod_seal, &q, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);           // LETTURA CSR

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);          // LETTURA CSR
        vicuna_add_mod(add_mod, a, b, MOD_Q, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);           // LETTURA CSR
        compare_vecs(add_mod, add_mod_seal, n_sym_runtime);
        
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_before);     // LETTURA CSR
        vicuna_add_mod_4mul(add_mod, a, b, MOD_Q, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_after);      // LETTURA CSR
        compare_vecs(add_mod, add_mod_seal, n_sym_runtime);

        printf("%d %d %d\n", cycles_seal_after - cycles_seal_before, cycles_vicuna_after - cycles_vicuna_before, cycles_vicuna_4mul_after - cycles_vicuna_4mul_before);
        free(a);
        free(b);            
        free(add_mod);
        free(add_mod_ref);
        free(add_mod_seal);
    }
    

    /*
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    free(b);            
    free(add_mod);
    free(add_mod_ref);
    free(add_mod_seal);
    */
    

    return EXIT_SUCCESS;
}
